#include "DownloadManager.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QUrl>
#include <QUuid>
#include <algorithm>

namespace hiko {

DownloadManager::DownloadManager(QObject* parent) : QObject(parent) {}

DownloadManager::~DownloadManager() {
    m_running = false;
    m_cancelled = true;
    m_pending.clear();
    const auto activeCopy = m_active;
    m_active.clear();
    m_inFlightDestinations.clear();
    for (auto* tr : activeCopy) {
        if (tr->reply) {
            tr->reply->disconnect(this);
            tr->reply->abort();
            tr->reply->deleteLater();
            tr->reply = nullptr;
        }
        if (tr->file) {
            if (tr->file->isOpen()) tr->file->close();
            delete tr->file;
            tr->file = nullptr;
        }
        if (!tr->tempPath.isEmpty()) QFile::remove(tr->tempPath);
        delete tr;
    }
}

void DownloadManager::setMaxConcurrent(int maxConcurrent) {
    m_maxConcurrent = std::clamp(maxConcurrent, 1, 12);
}

QString DownloadManager::computeFileSha1(const QString& filePath, QString* errorOut) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "Unable to open file for SHA-1 verification: " + filePath;
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!hash.addData(&f)) {
        if (errorOut) *errorOut = "Failed reading file while computing SHA-1: " + filePath;
        return {};
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

QString DownloadManager::computeFileSha512(const QString& filePath, QString* errorOut) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "Unable to open file for SHA-512 verification: " + filePath;
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha512);
    if (!hash.addData(&f)) {
        if (errorOut) *errorOut = "Failed reading file while computing SHA-512: " + filePath;
        return {};
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

bool DownloadManager::isFileValidOnDisk(const QString& filePath,
                                        const QString& expectedSha1,
                                        qint64 expectedSize,
                                        const QString& expectedSha512) {
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) return false;
    if (expectedSize >= 0 && fi.size() != expectedSize) return false;
    if (!expectedSha512.trimmed().isEmpty()) {
        const QString actual512 = computeFileSha512(filePath);
        if (actual512.isEmpty() || actual512.compare(expectedSha512.trimmed(), Qt::CaseInsensitive) != 0) {
            return false;
        }
    }
    if (!expectedSha1.trimmed().isEmpty()) {
        const QString actual = computeFileSha1(filePath);
        if (actual.isEmpty() || actual.compare(expectedSha1.trimmed(), Qt::CaseInsensitive) != 0) {
            return false;
        }
    } else if (expectedSha512.trimmed().isEmpty() && expectedSize < 0) {
        if (fi.size() <= 0) return false;
        if (filePath.endsWith(".jar", Qt::CaseInsensitive) || filePath.endsWith(".zip", Qt::CaseInsensitive)) {
            QFile f(filePath);
            if (!f.open(QIODevice::ReadOnly)) return false;
            const QByteArray magic = f.read(2);
            if (magic.size() != 2 || magic[0] != 'P' || magic[1] != 'K') return false;
        }
    }
    return true;
}

void DownloadManager::startBatch(const QVector<DownloadRequest>& requests, bool offlineMode) {
    if (m_running) {
        DownloadBatchResult busy;
        busy.ok = false;
        busy.errors << "Download manager is already executing a batch.";
        emit batchFinished(busy);
        return;
    }

    m_pending.clear();
    m_active.clear();
    m_inFlightDestinations.clear();
    m_errors.clear();
    m_completedNetworkBytes = 0;
    m_cancelled = false;
    m_running = true;
    m_progress = {};
    m_batchTimer.start();
    m_progressEmitTimer.start();

    // 1. Deduplicate by clean destination path and skip already-valid files on disk!
    QSet<QString> seenDest;
    for (const auto& req : requests) {
        const QString cleanDest = QDir::cleanPath(req.destPath.trimmed());
        if (cleanDest.isEmpty() || seenDest.contains(cleanDest)) continue;
        seenDest.insert(cleanDest);
        m_progress.totalFiles++;

        if (isFileValidOnDisk(cleanDest, req.expectedSha1, req.expectedSize, req.expectedSha512)) {
            m_progress.skippedValidFiles++;
            m_progress.completedFiles++;
            continue;
        }

        if (offlineMode) {
            m_progress.failedFiles++;
            m_errors << QString("Missing or invalid file while offline: %1").arg(req.label.isEmpty() ? cleanDest : req.label);
            continue;
        }

        DownloadRequest normalized = req;
        normalized.destPath = cleanDest;
        m_pending.enqueue(normalized);
        m_progress.queuedNetworkFiles++;
        if (req.expectedSize > 0) m_progress.totalBytes += req.expectedSize;
    }

    emitProgress(true);

    if (m_pending.isEmpty()) {
        finishIfDone();
        return;
    }

    pumpQueue();
}

void DownloadManager::pumpQueue() {
    if (m_cancelled) return;
    while (!m_pending.isEmpty() && m_active.size() < m_maxConcurrent) {
        const DownloadRequest req = m_pending.dequeue();
        if (m_inFlightDestinations.contains(req.destPath)) {
            continue;
        }
        startTransfer(req, 0);
    }
    finishIfDone();
}

void DownloadManager::startTransfer(const DownloadRequest& req, int attempt) {
    QFileInfo destInfo(req.destPath);
    if (!QDir().mkpath(destInfo.absolutePath())) {
        m_progress.failedFiles++;
        m_errors << QString("Cannot create directory for %1").arg(req.destPath);
        emitProgress(true);
        pumpQueue();
        return;
    }

    const QString token = QUuid::createUuid().toString(QUuid::Id128).left(10);
    const QString tempPath = req.destPath + ".hiko-tmp-" + token;

    auto* outFile = new QFile(tempPath, this);
    if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete outFile;
        m_progress.failedFiles++;
        m_errors << QString("Unable to open temporary download file: %1").arg(tempPath);
        emitProgress(true);
        pumpQueue();
        return;
    }

    auto* transfer = new ActiveTransfer();
    transfer->req = req;
    transfer->attempt = attempt;
    transfer->tempPath = tempPath;
    transfer->file = outFile;

    QNetworkRequest netReq((QUrl(req.url)));
    netReq.setTransferTimeout(30000);
    netReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    netReq.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux; Qt6)");
    for (const auto& hdr : req.customHeaders) {
        if (!hdr.first.isEmpty()) netReq.setRawHeader(hdr.first, hdr.second);
    }

    transfer->reply = m_nam.get(netReq);
    m_active.push_back(transfer);
    m_inFlightDestinations.insert(req.destPath);
    m_progress.currentLabel = req.label.isEmpty() ? destInfo.fileName() : req.label;

    connect(transfer->reply, &QNetworkReply::readyRead, this, [this, transfer]() {
        if (!transfer->reply || !transfer->file || !transfer->file->isOpen()) return;
        const QByteArray chunk = transfer->reply->readAll();
        if (!chunk.isEmpty()) {
            constexpr qint64 kMaxDefaultDownloadBytes = 512LL * 1024 * 1024;
            const qint64 cap = (transfer->req.expectedSize > 0) ? (transfer->req.expectedSize + 1024) : kMaxDefaultDownloadBytes;
            if (transfer->bytesReceived + chunk.size() > cap) {
                transfer->reply->abort();
                return;
            }
            if (transfer->file->write(chunk) != chunk.size()) {
                transfer->reply->abort();
                return;
            }
            transfer->bytesReceived += chunk.size();
            emitProgress(false);
        }
    });

    connect(transfer->reply, &QNetworkReply::finished, this, [this, transfer]() {
        handleTransferFinished(transfer);
    });
}

void DownloadManager::handleTransferFinished(ActiveTransfer* transfer) {
    m_active.removeOne(transfer);
    m_inFlightDestinations.remove(transfer->req.destPath);

    QNetworkReply* reply = transfer->reply;
    transfer->reply = nullptr;

    if (transfer->file) {
        if (transfer->file->isOpen()) {
            if (reply && !m_cancelled) {
                const QByteArray rem = reply->readAll();
                if (!rem.isEmpty()) {
                    transfer->file->write(rem);
                    transfer->bytesReceived += rem.size();
                }
            }
            transfer->file->flush();
            transfer->file->close();
        }
        transfer->file->deleteLater();
        transfer->file = nullptr;
    }

    const QNetworkReply::NetworkError netErr = reply ? reply->error() : QNetworkReply::UnknownNetworkError;
    const int httpStatus = reply ? reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() : 0;
    const QByteArray retryAfterHdr = reply ? reply->rawHeader("Retry-After") : QByteArray();
    const QString netErrStr = reply ? reply->errorString() : QString("Unknown transfer error");
    if (reply) reply->deleteLater();

    if (m_cancelled || netErr == QNetworkReply::OperationCanceledError) {
        QFile::remove(transfer->tempPath);
        delete transfer;
        finishIfDone();
        return;
    }

    bool ok = (netErr == QNetworkReply::NoError);
    bool integrityFailed = false;
    QString failReason = ok ? QString() : netErrStr;

    // Validate downloaded temp file size & SHA-1/SHA-512 BEFORE touching final destination
    if (ok && transfer->req.expectedSize >= 0) {
        const qint64 actualSize = QFileInfo(transfer->tempPath).size();
        if (actualSize != transfer->req.expectedSize) {
            ok = false;
            integrityFailed = true;
            failReason = QString("Size mismatch (expected %1 bytes, got %2 bytes)")
                             .arg(transfer->req.expectedSize).arg(actualSize);
        }
    }
    if (ok && !transfer->req.expectedSha512.trimmed().isEmpty()) {
        QString shaErr;
        const QString actualSha512 = computeFileSha512(transfer->tempPath, &shaErr);
        if (actualSha512.isEmpty() || actualSha512.compare(transfer->req.expectedSha512.trimmed(), Qt::CaseInsensitive) != 0) {
            ok = false;
            integrityFailed = true;
            failReason = actualSha512.isEmpty()
                             ? shaErr
                             : QString("SHA-512 mismatch (expected %1, got %2)")
                                   .arg(transfer->req.expectedSha512.left(12), actualSha512.left(12));
        }
    }
    if (ok && !transfer->req.expectedSha1.trimmed().isEmpty()) {
        QString shaErr;
        const QString actualSha = computeFileSha1(transfer->tempPath, &shaErr);
        if (actualSha.isEmpty() || actualSha.compare(transfer->req.expectedSha1.trimmed(), Qt::CaseInsensitive) != 0) {
            ok = false;
            integrityFailed = true;
            failReason = actualSha.isEmpty()
                             ? shaErr
                             : QString("SHA-1 mismatch (expected %1, got %2)")
                                   .arg(transfer->req.expectedSha1.left(12), actualSha.left(12));
        }
    }

    if (ok) {
        // Atomic publish: only replace destination after integrity verification succeeds!
        if (QFile::exists(transfer->req.destPath)) {
            QFile::remove(transfer->req.destPath);
        }
        if (!QFile::rename(transfer->tempPath, transfer->req.destPath)) {
            // Fallback copy+remove across filesystems if needed
            if (!QFile::copy(transfer->tempPath, transfer->req.destPath)) {
                ok = false;
                failReason = "Failed to publish validated file to " + transfer->req.destPath;
            }
            QFile::remove(transfer->tempPath);
        }
    } else {
        QFile::remove(transfer->tempPath);
    }

    if (!ok) {
        const RetryDecision decision = integrityFailed
                                           ? RetryDecision{true, -1, QStringLiteral("Corrupted/incomplete transfer")}
                                           : NetworkRetryPolicy::classify(netErr, httpStatus, retryAfterHdr, netErrStr);
        const int maxAtt = qMax(0, transfer->req.maxRetries);
        const QString label = transfer->req.label.isEmpty() ? QFileInfo(transfer->req.destPath).fileName() : transfer->req.label;
        if (decision.shouldRetry && transfer->attempt < maxAtt) {
            const DownloadRequest retryReq = transfer->req;
            const int nextAttempt = transfer->attempt + 1;
            const int delayMs = NetworkRetryPolicy::computeDelayMs(nextAttempt, m_retryConfig, decision.retryAfterMs);
            const QString retryMsg = NetworkRetryPolicy::formatRetryStatus(
                label, QUrl(retryReq.url), nextAttempt, maxAtt, delayMs, decision.shortReason);
            delete transfer;

            m_progress.currentLabel = retryMsg;
            emit logMessage(LogSeverity::Warning, "Downloader", retryMsg);
            emitProgress(true);

            auto* timer = new QTimer(this);
            timer->setSingleShot(true);
            m_retryTimers.push_back(timer);
            connect(timer, &QTimer::timeout, this, [this, timer, retryReq, nextAttempt]() {
                m_retryTimers.removeOne(timer);
                timer->deleteLater();
                if (m_cancelled || !m_running) {
                    finishIfDone();
                    return;
                }
                startTransfer(retryReq, nextAttempt);
            });
            timer->start(delayMs);
            return;
        }
        m_progress.failedFiles++;
        const QString cleanUrl = NetworkRetryPolicy::sanitizeUrlForLog(QUrl(transfer->req.url));
        m_errors << QString("%1: %2").arg(label, failReason);
        emit logMessage(LogSeverity::Warning, "Downloader",
                        QString("Download failed (%1, %2): %3").arg(label, cleanUrl, failReason));
        delete transfer;
        emitProgress(true);
        pumpQueue();
        return;
    }

    m_completedNetworkBytes += transfer->bytesReceived;
    m_progress.completedFiles++;
    delete transfer;
    emitProgress(false);
    pumpQueue();
}

void DownloadManager::cancel() {
    if (!m_running && m_active.isEmpty() && m_pending.isEmpty() && m_retryTimers.isEmpty()) return;
    m_cancelled = true;
    m_pending.clear();

    const auto timersCopy = m_retryTimers;
    m_retryTimers.clear();
    for (QTimer* tm : timersCopy) {
        if (tm) {
            tm->stop();
            tm->deleteLater();
        }
    }

    const auto activeCopy = m_active;
    for (auto* tr : activeCopy) {
        if (tr->reply) {
            tr->reply->abort();
        } else {
            if (tr->file) {
                tr->file->close();
                tr->file->deleteLater();
                tr->file = nullptr;
            }
            QFile::remove(tr->tempPath);
            m_active.removeOne(tr);
            m_inFlightDestinations.remove(tr->req.destPath);
            delete tr;
        }
    }
    finishIfDone();
}

void DownloadManager::emitProgress(bool force) {
    if (!force && m_progressEmitTimer.elapsed() < 100) return;
    m_progressEmitTimer.restart();

    qint64 inFlightBytes = 0;
    for (const auto* tr : m_active) inFlightBytes += tr->bytesReceived;
    m_progress.downloadedBytes = m_completedNetworkBytes + inFlightBytes;

    const double elapsedSec = std::max(0.05, m_batchTimer.elapsed() / 1000.0);
    m_progress.bytesPerSecond = static_cast<double>(m_progress.downloadedBytes) / elapsedSec;
    if (m_progress.totalBytes > m_progress.downloadedBytes && m_progress.bytesPerSecond > 1024.0) {
        m_progress.etaSeconds = static_cast<int>((m_progress.totalBytes - m_progress.downloadedBytes) / m_progress.bytesPerSecond);
    } else {
        m_progress.etaSeconds = -1;
    }

    emit progressUpdated(m_progress);
}

void DownloadManager::finishIfDone() {
    if (!m_running) return;
    if (!m_pending.isEmpty() || !m_active.isEmpty() || !m_retryTimers.isEmpty()) return;

    m_running = false;
    emitProgress(true);

    DownloadBatchResult res;
    res.cancelled = m_cancelled;
    res.skippedValidCount = m_progress.skippedValidFiles;
    res.downloadedCount = m_progress.completedFiles - m_progress.skippedValidFiles;
    res.failedCount = m_progress.failedFiles;
    res.totalDownloadedBytes = m_completedNetworkBytes;
    res.errors = m_errors;
    res.ok = !m_cancelled && (m_progress.failedFiles == 0);

    emit batchFinished(res);
}

} // namespace hiko
