#include "RemoteMediaCache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QUrl>
#include <algorithm>
#include <cstring>

namespace hiko {

namespace {

bool detectImageExtension(const QByteArray& bytes, QString* extOut) {
    if (bytes.size() < 12) return false;
    const auto* d = reinterpret_cast<const uchar*>(bytes.constData());
    if (d[0] == 0x89 && d[1] == 0x50 && d[2] == 0x4E && d[3] == 0x47 &&
        d[4] == 0x0D && d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A) {
        if (extOut) *extOut = "png";
        return true;
    }
    if (d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) {
        if (extOut) *extOut = "jpg";
        return true;
    }
    if (std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WEBP", 4) == 0) {
        if (extOut) *extOut = "webp";
        return true;
    }
    if (std::memcmp(d, "GIF8", 4) == 0) {
        if (extOut) *extOut = "gif";
        return true;
    }
    if (d[0] == 'B' && d[1] == 'M') {
        if (extOut) *extOut = "bmp";
        return true;
    }
    return false;
}

} // namespace

RemoteMediaCache::RemoteMediaCache(const DataPaths* paths, QObject* parent)
    : QObject(parent), m_paths(paths) {}

RemoteMediaCache::~RemoteMediaCache() {
    m_destroying = true;
    m_queue.clear();
    const auto replies = m_activeReplies;
    m_activeReplies.clear();
    for (auto* r : replies) {
        if (r) {
            r->disconnect(this);
            r->abort();
            r->deleteLater();
        }
    }
}

QString RemoteMediaCache::expectedBasePath(const QString& url) const {
    if (!m_paths || url.trimmed().isEmpty()) return {};
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(url.trimmed().toUtf8(), QCryptographicHash::Sha1).toHex());
    return m_paths->remoteMediaCacheDir() + "/" + hash;
}

QString RemoteMediaCache::cachedPathForUrl(const QString& url) const {
    const QString base = expectedBasePath(url);
    if (base.isEmpty()) return {};
    static const char* kExts[] = {"png", "jpg", "webp", "gif", "bmp"};
    for (const char* ext : kExts) {
        const QString p = base + "." + QLatin1String(ext);
        if (QFileInfo::exists(p) && QFileInfo(p).size() > 0) return p;
    }
    return {};
}

void RemoteMediaCache::fetchImage(const QString& url, bool offlineMode) {
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty()) return;

    const QString existing = cachedPathForUrl(trimmed);
    if (!existing.isEmpty()) {
        emit mediaReady(trimmed, existing);
        return;
    }
    if (offlineMode) return;

    const QUrl u(trimmed);
    if (!u.isValid() || u.scheme().compare("https", Qt::CaseInsensitive) != 0) {
        return; // Strictly HTTPS only for remote media
    }
    if (m_queuedOrActive.contains(trimmed)) return;

    m_queuedOrActive.insert(trimmed);
    m_queue.enqueue(trimmed);
    pumpQueue();
}

void RemoteMediaCache::pumpQueue() {
    if (m_destroying) return;
    while (!m_queue.isEmpty() && m_activeReplies.size() < kMaxConcurrent) {
        const QString url = m_queue.dequeue();
        startDownload(url);
    }
}

void RemoteMediaCache::startDownload(const QString& url) {
    QNetworkRequest req((QUrl(url)));
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.3.1 (Linux; Qt6)");

    QNetworkReply* reply = m_nam.get(req);
    m_activeReplies.insert(reply);

    auto dataBuf = std::make_shared<QByteArray>();
    auto tooLarge = std::make_shared<bool>(false);

    connect(reply, &QNetworkReply::readyRead, this, [reply, dataBuf, tooLarge]() {
        const QByteArray chunk = reply->readAll();
        if (dataBuf->size() + chunk.size() > kMaxSingleImageBytes) {
            *tooLarge = true;
            reply->abort();
            return;
        }
        dataBuf->append(chunk);
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, url, dataBuf, tooLarge]() {
        m_activeReplies.remove(reply);
        m_queuedOrActive.remove(url);

        if (m_destroying) {
            reply->deleteLater();
            return;
        }

        const auto netErr = reply->error();
        if (netErr == QNetworkReply::NoError && !*tooLarge) {
            const QByteArray rem = reply->readAll();
            if (dataBuf->size() + rem.size() <= kMaxSingleImageBytes) {
                dataBuf->append(rem);
            } else {
                *tooLarge = true;
            }
        }
        reply->deleteLater();

        if (*tooLarge) {
            emit mediaFailed(url, "Image exceeds 4 MiB safety limit.");
            pumpQueue();
            return;
        }
        if (netErr != QNetworkReply::NoError) {
            emit mediaFailed(url, "Network error downloading media.");
            pumpQueue();
            return;
        }

        QString ext;
        if (!detectImageExtension(*dataBuf, &ext)) {
            emit mediaFailed(url, "Remote resource is not a supported image format.");
            pumpQueue();
            return;
        }

        if (!m_paths || !QDir().mkpath(m_paths->remoteMediaCacheDir())) {
            emit mediaFailed(url, "Unable to create media cache directory.");
            pumpQueue();
            return;
        }

        const QString target = expectedBasePath(url) + "." + ext;
        const QString tmp = target + ".tmp";
        QFile f(tmp);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(*dataBuf) != dataBuf->size()) {
            f.close();
            QFile::remove(tmp);
            emit mediaFailed(url, "Failed to write cached image.");
            pumpQueue();
            return;
        }
        f.close();
        if (QFile::exists(target)) QFile::remove(target);
        if (!QFile::rename(tmp, target)) {
            QFile::remove(tmp);
            emit mediaFailed(url, "Failed to commit cached image.");
            pumpQueue();
            return;
        }

        enforceCacheBound();
        emit mediaReady(url, target);
        pumpQueue();
    });
}

void RemoteMediaCache::enforceCacheBound() {
    if (!m_paths) return;
    QDir dir(m_paths->remoteMediaCacheDir());
    if (!dir.exists()) return;
    auto files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    qint64 total = 0;
    for (const auto& fi : files) total += fi.size();
    if (total <= kDefaultMaxCacheBytes) return;

    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
    });
    const qint64 target = (kDefaultMaxCacheBytes * 4) / 5;
    for (const auto& fi : files) {
        if (total <= target) break;
        total -= fi.size();
        QFile::remove(fi.absoluteFilePath());
    }
}

void RemoteMediaCache::clearCache() {
    if (!m_paths) return;
    QDir dir(m_paths->remoteMediaCacheDir());
    if (!dir.exists()) return;
    const auto files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const auto& fi : files) {
        if (!fi.isSymLink()) QFile::remove(fi.absoluteFilePath());
    }
}

qint64 RemoteMediaCache::totalCacheBytes() const {
    if (!m_paths) return 0;
    QDir dir(m_paths->remoteMediaCacheDir());
    if (!dir.exists()) return 0;
    qint64 total = 0;
    const auto files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const auto& fi : files) total += fi.size();
    return total;
}

} // namespace hiko
