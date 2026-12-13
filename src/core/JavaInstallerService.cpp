#include "JavaInstallerService.h"
#include "ProcessSignalGuard.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QUrl>
#include <QUuid>

namespace hiko {

JavaInstallerService::JavaInstallerService(const DataPaths* paths,
                                           JavaRuntimeService* runtimeService,
                                           QObject* parent)
    : QObject(parent), m_paths(paths), m_runtimeService(runtimeService) {}

JavaInstallerService::~JavaInstallerService() {
    cancel();
}

QString JavaInstallerService::detectAdoptiumArch() {
    const QString arch = QSysInfo::currentCpuArchitecture().toLower();
    if (arch == "x86_64" || arch == "amd64") return "x64";
    if (arch == "arm64" || arch == "aarch64") return "aarch64";
    if (arch == "arm" || arch == "armv7l") return "arm";
    if (arch == "i386" || arch == "i686") return "x32";
    if (arch == "riscv64") return "riscv64";
    return arch;
}

bool JavaInstallerService::parseAdoptiumOffer(const QByteArray& rawJson,
                                              int requestedMajor,
                                              JavaInstallOffer* out,
                                              QString* errorOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        if (errorOut) *errorOut = "Invalid Adoptium API response JSON: " + pe.errorString();
        return false;
    }

    const QJsonArray arr = doc.array();
    if (arr.isEmpty()) {
        if (errorOut) *errorOut = QString("No official Eclipse Temurin Linux JRE found for Java %1 on this architecture.").arg(requestedMajor);
        return false;
    }

    const QJsonObject first = arr.first().toObject();
    const QJsonObject binary = first.value("binary").toObject();
    const QJsonObject pkg = binary.value("package").toObject();
    const QJsonObject ver = first.value("version").toObject();

    JavaInstallOffer offer;
    offer.majorVersion = requestedMajor;
    offer.semver = ver.value("semver").toString().trimmed();
    if (offer.semver.isEmpty()) offer.semver = ver.value("openjdk_version").toString().trimmed();
    offer.releaseName = first.value("release_name").toString().trimmed();
    offer.architecture = binary.value("architecture").toString().trimmed();
    offer.archiveName = pkg.value("name").toString().trimmed();
    offer.downloadUrl = pkg.value("link").toString().trimmed();
    offer.sha256 = pkg.value("checksum").toString().trimmed().toLower();
    offer.sizeBytes = static_cast<qint64>(pkg.value("size").toDouble(0));

    if (offer.downloadUrl.isEmpty() || !offer.downloadUrl.startsWith("https://")) {
        if (errorOut) *errorOut = "Adoptium response did not provide a valid HTTPS download URL.";
        return false;
    }
    if (offer.sha256.size() != 64) {
        if (errorOut) *errorOut = "Adoptium response did not include a valid SHA-256 checksum.";
        return false;
    }
    if (!offer.archiveName.endsWith(".tar.gz", Qt::CaseInsensitive)) {
        if (errorOut) *errorOut = "Unsupported archive format from Adoptium: " + offer.archiveName;
        return false;
    }

    offer.valid = true;
    if (out) *out = offer;
    return true;
}

QString JavaInstallerService::computeFileSha256(const QString& filePath, QString* errorOut) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "Unable to open downloaded archive for checksum verification.";
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f)) {
        if (errorOut) *errorOut = "Failed reading archive while computing SHA-256.";
        return {};
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

static bool hasUnsafePathSegments(const QString& relPath) {
    if (relPath.isEmpty()) return true;
    if (relPath.startsWith('/') || relPath.startsWith('\\')) return true;
    const QStringList parts = relPath.split('/', Qt::SkipEmptyParts);
    int depth = 0;
    for (const QString& part : parts) {
        if (part == "..") {
            --depth;
            if (depth < 0) return true;
        } else if (part != ".") {
            ++depth;
        }
    }
    return false;
}

bool JavaInstallerService::validateTarListingEntry(const QString& listingLine, QString* reasonOut) {
    const QString line = listingLine.trimmed();
    if (line.isEmpty()) return true;

    // `tar -tzvf` format:
    // drwxr-xr-x user/group     0 2026-01-01 00:00 path/to/entry
    // lrwxrwxrwx user/group     0 2026-01-01 00:00 path/to/link -> target
    // hrw-r--r-- user/group     0 2026-01-01 00:00 path/to/hardlink link to target
    const QChar typeChar = line[0];
    static const QRegularExpression rx(QStringLiteral("^\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+(.+)$"));
    const QRegularExpressionMatch m = rx.match(line);
    if (!m.hasMatch()) return true;

    QString entryPart = m.captured(1).trimmed();
    QString entryPath = entryPart;
    QString linkTarget;
    bool isSymlink = (typeChar == 'l');
    bool isHardlink = (typeChar == 'h');

    if (isSymlink) {
        const int arrow = entryPart.indexOf(" -> ");
        if (arrow < 0) {
            if (reasonOut) *reasonOut = "Malformed symlink entry in archive: " + entryPart;
            return false;
        }
        entryPath = entryPart.left(arrow);
        linkTarget = entryPart.mid(arrow + 4);
    } else if (isHardlink) {
        const int linkIdx = entryPart.indexOf(" link to ");
        if (linkIdx >= 0) {
            entryPath = entryPart.left(linkIdx);
            linkTarget = entryPart.mid(linkIdx + 9);
        }
    }

    if (entryPath.startsWith('/') || entryPath.contains("..")) {
        if (reasonOut) *reasonOut = "Unsafe archive entry path (absolute or traversal): " + entryPath;
        return false;
    }

    if (isSymlink) {
        if (linkTarget.startsWith('/')) {
            if (reasonOut) *reasonOut = QString("Unsafe absolute symlink in archive: %1 -> %2").arg(entryPath, linkTarget);
            return false;
        }
        // Resolve symlink relative to its parent directory inside the archive
        const QString parentDir = QFileInfo(entryPath).path();
        const QString combined = (parentDir == "." || parentDir.isEmpty()) ? linkTarget : (parentDir + "/" + linkTarget);
        if (hasUnsafePathSegments(combined)) {
            if (reasonOut) *reasonOut = QString("Unsafe symlink escaping archive root: %1 -> %2").arg(entryPath, linkTarget);
            return false;
        }
    } else if (isHardlink) {
        if (linkTarget.startsWith('/') || hasUnsafePathSegments(linkTarget)) {
            if (reasonOut) *reasonOut = QString("Unsafe hardlink in archive: %1 -> %2").arg(entryPath, linkTarget);
            return false;
        }
    }

    return true;
}

bool JavaInstallerService::extractTarGzSafely(const QString& archivePath,
                                              const QString& targetStagingDir,
                                              QString* errorOut) {
    const QFileInfo archiveInfo(archivePath);
    if (!archiveInfo.exists() || !archiveInfo.isFile()) {
        if (errorOut) *errorOut = "Java archive file does not exist: " + archivePath;
        return false;
    }
    if (archiveInfo.size() < 20) {
        if (errorOut) *errorOut = QString("Downloaded Java archive is empty or truncated (%1 bytes).").arg(archiveInfo.size());
        return false;
    }

    // Verify gzip compression header (RFC 1952 magic bytes 0x1F 0x8B) before invoking tar
    {
        QFile f(archivePath);
        if (!f.open(QIODevice::ReadOnly)) {
            if (errorOut) *errorOut = "Unable to open Java archive for format verification: " + archivePath;
            return false;
        }
        const QByteArray magic = f.read(4);
        if (magic.size() < 2 || static_cast<unsigned char>(magic[0]) != 0x1F || static_cast<unsigned char>(magic[1]) != 0x8B) {
            if (errorOut) {
                *errorOut = "Unsupported compression or invalid archive format: expected a gzip-compressed .tar.gz archive.";
            }
            return false;
        }
    }

    const QString tarExe = QStandardPaths::findExecutable("tar");
    if (tarExe.isEmpty()) {
        if (errorOut) *errorOut = "Required 'tar' executable was not found on PATH.";
        return false;
    }

    // Check available disk space before extraction (require at least 4x compressed size or 16 MiB minimum)
    if (!QDir().mkpath(targetStagingDir)) {
        if (errorOut) *errorOut = "Unable to create staging directory: " + targetStagingDir;
        return false;
    }
    {
        const QStorageInfo storage(targetStagingDir);
        if (storage.isValid() && storage.bytesAvailable() >= 0) {
            const qint64 minRequired = qMax<qint64>(archiveInfo.size() * 4, 16LL * 1024 * 1024);
            if (storage.bytesAvailable() < minRequired) {
                if (errorOut) {
                    *errorOut = QString("Insufficient storage to extract Java runtime (%1 MB available, at least %2 MB recommended).")
                                    .arg(storage.bytesAvailable() / (1024.0 * 1024.0), 0, 'f', 1)
                                    .arg(minRequired / (1024.0 * 1024.0), 0, 'f', 1);
                }
                return false;
            }
        }
    }

    // 1. Inspect every archive entry BEFORE extracting anything to disk
    {
        QProcess listProc;
        listProc.setProgram(tarExe);
        listProc.setArguments({"-tzvf", archivePath});
        listProc.start();
        if (!listProc.waitForStarted(5000)) {
            if (errorOut) {
                *errorOut = "Failed to inspect Java archive contents: " +
                            ProcessSignalGuard::describeProcessFailure("tar (-tzvf)", listProc, false, false, 5000);
            }
            return false;
        }
        const bool finished = listProc.waitForFinished(30000);
        if (!finished) {
            listProc.kill();
            listProc.waitForFinished(1000);
            if (errorOut) {
                *errorOut = "Failed to inspect Java archive contents: " +
                            ProcessSignalGuard::describeProcessFailure("tar (-tzvf)", listProc, true, false, 30000);
            }
            return false;
        }
        const QString errTxt = QString::fromUtf8(listProc.readAllStandardError()).trimmed();
        if (listProc.exitStatus() != QProcess::NormalExit || listProc.exitCode() != 0) {
            if (errorOut) {
                *errorOut = "Failed to inspect Java archive contents: " +
                            ProcessSignalGuard::describeProcessFailure("tar (-tzvf)", listProc, true, true, 30000, errTxt);
            }
            return false;
        }
        const QString listing = QString::fromUtf8(listProc.readAllStandardOutput());
        const QStringList lines = listing.split('\n', Qt::SkipEmptyParts);
        if (lines.isEmpty()) {
            if (errorOut) *errorOut = "Downloaded Java archive is empty.";
            return false;
        }
        for (const QString& line : lines) {
            QString reason;
            if (!validateTarListingEntry(line, &reason)) {
                if (errorOut) *errorOut = "Blocked unsafe archive extraction: " + reason;
                return false;
            }
        }
    }

    // 2. Extract safely into clean staging directory
    QProcess extProc;
    extProc.setProgram(tarExe);
    extProc.setArguments({"-xzf", archivePath, "-C", targetStagingDir, "--no-same-owner", "--no-same-permissions"});
    extProc.start();
    if (!extProc.waitForStarted(5000)) {
        if (errorOut) {
            *errorOut = "Archive extraction failed: " +
                        ProcessSignalGuard::describeProcessFailure("tar (-xzf)", extProc, false, false, 5000);
        }
        return false;
    }
    const bool extFinished = extProc.waitForFinished(120000);
    if (!extFinished) {
        extProc.kill();
        extProc.waitForFinished(1000);
        if (errorOut) {
            *errorOut = "Archive extraction failed: " +
                        ProcessSignalGuard::describeProcessFailure("tar (-xzf)", extProc, true, false, 120000);
        }
        return false;
    }
    const QString extStderr = QString::fromUtf8(extProc.readAllStandardError()).trimmed();
    if (extProc.exitStatus() != QProcess::NormalExit || extProc.exitCode() != 0) {
        if (errorOut) {
            if (extStderr.contains("No space left on device", Qt::CaseInsensitive)) {
                *errorOut = "Insufficient storage while extracting Java archive: " + extStderr;
            } else {
                *errorOut = "Archive extraction failed: " +
                            ProcessSignalGuard::describeProcessFailure("tar (-xzf)", extProc, true, true, 120000, extStderr);
            }
        }
        return false;
    }
    return true;
}

void JavaInstallerService::queryAvailableRuntime(int majorVersion, bool offlineMode) {
    if (offlineMode) {
        emit offerFailed("Offline Mode is enabled. Disable Offline Mode in Settings → Network to query Eclipse Adoptium runtimes.");
        return;
    }
    if (m_busy) {
        emit offerFailed("A Java query or installation is already in progress.");
        return;
    }

    const QString arch = detectAdoptiumArch();
    const QString urlStr = QString("https://api.adoptium.net/v3/assets/latest/%1/hotspot?architecture=%2&image_type=jre&os=linux&vendor=eclipse")
                               .arg(majorVersion)
                               .arg(arch);

    m_busy = true;
    m_cancelled = false;
    emit stageChanged(QString("Querying official Eclipse Adoptium metadata for Java %1 (%2)...").arg(majorVersion).arg(arch));

    QNetworkRequest req((QUrl(urlStr)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0");

    if (m_metaGet) {
        m_metaGet->cancel();
        m_metaGet->deleteLater();
    }
    auto* getter = new RetryingHttpGet(&m_nam, this);
    m_metaGet = getter;
    connect(getter, &RetryingHttpGet::retryScheduled, this, [this](int, int, int, const QString& status) {
        if (m_cancelled) return;
        emit stageChanged(status);
        emit logMessage(LogSeverity::Warning, "JavaInstall", status);
    });
    connect(getter, &RetryingHttpGet::finished, this,
            [this, getter, majorVersion](bool ok, const QByteArray& body, int, QNetworkReply::NetworkError netErr, const QString& errStr) {
        if (m_metaGet == getter) m_metaGet = nullptr;
        getter->deleteLater();
        m_busy = false;

        if (m_cancelled || netErr == QNetworkReply::OperationCanceledError) {
            emit installCancelled();
            return;
        }
        if (!ok) {
            const QString err = "Failed to query Eclipse Adoptium API: " + errStr;
            emit logMessage(LogSeverity::Warning, "JavaInstall", err);
            emit offerFailed(err);
            return;
        }

        JavaInstallOffer offer;
        QString parseErr;
        if (!parseAdoptiumOffer(body, majorVersion, &offer, &parseErr)) {
            emit logMessage(LogSeverity::Warning, "JavaInstall", parseErr);
            emit offerFailed(parseErr);
            return;
        }
        emit offerReady(offer);
    });

    NetworkRetryConfig retryCfg;
    retryCfg.transferTimeoutMs = 15000;
    getter->start(req, QString("Eclipse Adoptium Java %1 metadata").arg(majorVersion), retryCfg);
}

void JavaInstallerService::startInstall(const JavaInstallOffer& offer) {
    if (!offer.valid) {
        emit installFailed("Invalid Java installation offer.");
        return;
    }
    if (m_busy) {
        emit installFailed("Another Java installation is already running.");
        return;
    }
    if (!m_paths || !m_runtimeService) {
        emit installFailed("Launcher paths or Java service unavailable.");
        return;
    }

    QDir().mkpath(m_paths->cacheDir());
    QDir().mkpath(m_paths->sharedJavaDir());

    // Pre-flight storage check before downloading large Java archive
    if (offer.sizeBytes > 0) {
        const QStorageInfo cacheStorage(m_paths->cacheDir());
        const qint64 neededBytes = qMax<qint64>(offer.sizeBytes * 5, 200LL * 1024 * 1024);
        if (cacheStorage.isValid() && cacheStorage.bytesAvailable() >= 0 && cacheStorage.bytesAvailable() < neededBytes) {
            emit installFailed(QString("Insufficient storage to download and extract Java %1 (%2 MB available, ~%3 MB recommended).")
                                   .arg(offer.majorVersion)
                                   .arg(cacheStorage.bytesAvailable() / (1024.0 * 1024.0), 0, 'f', 1)
                                   .arg(neededBytes / (1024.0 * 1024.0), 0, 'f', 1));
            return;
        }
    }

    const QString token = QUuid::createUuid().toString(QUuid::Id128).left(12);
    m_tempArchivePath = m_paths->cacheDir() + "/tmp-java-" + token + ".tar.gz";
    m_tempStagingDir = m_paths->sharedJavaDir() + "/.staging-" + token;

    auto* outFile = new QFile(m_tempArchivePath, this);
    if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete outFile;
        emit installFailed("Unable to create temporary download file: " + m_tempArchivePath);
        return;
    }

    m_busy = true;
    m_cancelled = false;
    emit stageChanged(QString("Downloading Eclipse Temurin %1 (%2 MB)...")
                          .arg(offer.semver)
                          .arg(offer.sizeBytes / (1024.0 * 1024.0), 0, 'f', 1));
    emit logMessage(LogSeverity::Info, "JavaInstall",
                    QString("Starting verified Eclipse Temurin Java %1 download (%2, %3 bytes).")
                        .arg(offer.semver, offer.archiveName).arg(offer.sizeBytes));

    QNetworkRequest req((QUrl(offer.downloadUrl)));
    req.setTransferTimeout(60000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0");

    m_activeReply = m_nam.get(req);
    connect(m_activeReply, &QNetworkReply::readyRead, this, [this, outFile]() {
        if (m_activeReply && outFile->isOpen()) {
            outFile->write(m_activeReply->readAll());
        }
    });
    connect(m_activeReply, &QNetworkReply::downloadProgress, this, &JavaInstallerService::downloadProgress);

    connect(m_activeReply, &QNetworkReply::finished, this, [this, outFile, offer]() {
        QNetworkReply* reply = m_activeReply;
        m_activeReply = nullptr;

        if (outFile->isOpen()) {
            if (reply) outFile->write(reply->readAll());
            outFile->flush();
            outFile->close();
        }
        outFile->deleteLater();

        if (m_cancelled || !reply || reply->error() == QNetworkReply::OperationCanceledError) {
            if (reply) reply->deleteLater();
            cleanupTempFiles();
            m_busy = false;
            emit logMessage(LogSeverity::Info, "JavaInstall", "Java runtime installation cancelled; temporary files removed.");
            emit installCancelled();
            return;
        }

        if (reply->error() != QNetworkReply::NoError) {
            const QString err = "Java download failed: " + reply->errorString();
            reply->deleteLater();
            cleanupTempFiles();
            m_busy = false;
            emit logMessage(LogSeverity::Error, "JavaInstall", err);
            emit installFailed(err);
            return;
        }
        reply->deleteLater();

        // 0. Verify downloaded size matches Adoptium metadata when known
        const qint64 actualSize = QFileInfo(m_tempArchivePath).size();
        if (offer.sizeBytes > 0 && actualSize != offer.sizeBytes) {
            const QString err = QString("Downloaded Java archive size mismatch (expected %1 bytes, got %2 bytes).")
                                    .arg(offer.sizeBytes).arg(actualSize);
            cleanupTempFiles();
            m_busy = false;
            emit logMessage(LogSeverity::Error, "JavaInstall", err);
            emit installFailed(err);
            return;
        }

        // 1. Verify SHA-256 against official Adoptium checksum
        emit stageChanged("Verifying SHA-256 integrity checksum...");
        QString shaErr;
        const QString actualSha = computeFileSha256(m_tempArchivePath, &shaErr);
        if (actualSha.isEmpty() || actualSha != offer.sha256) {
            const QString err = actualSha.isEmpty()
                                    ? shaErr
                                    : QString("SHA-256 checksum mismatch! Expected %1, got %2.")
                                          .arg(offer.sha256.left(16), actualSha.left(16));
            cleanupTempFiles();
            m_busy = false;
            emit logMessage(LogSeverity::Error, "JavaInstall", err);
            emit installFailed(err);
            return;
        }

        // 2. Safe validated extraction
        emit stageChanged("Validating archive paths and extracting safely into shared/java/...");
        QString extErr;
        if (!extractTarGzSafely(m_tempArchivePath, m_tempStagingDir, &extErr)) {
            cleanupTempFiles();
            m_busy = false;
            emit logMessage(LogSeverity::Error, "JavaInstall", extErr);
            emit installFailed(extErr);
            return;
        }

        // 3. Move to final clean folder name under shared/java/
        QString safeVer = offer.semver;
        safeVer.replace(QRegularExpression("[^A-Za-z0-9._-]"), "_");
        QString finalDirName = QString("temurin-%1-%2").arg(offer.majorVersion).arg(safeVer);
        QString finalDir = m_paths->sharedJavaDir() + "/" + finalDirName;
        if (QDir(finalDir).exists()) {
            finalDir += "-" + QUuid::createUuid().toString(QUuid::Id128).left(6);
        }

        // Unwrap single top-level directory from tarball if present (standard Adoptium layout)
        QDir staging(m_tempStagingDir);
        const auto topEntries = staging.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
        QString moveSource = m_tempStagingDir;
        if (topEntries.size() == 1 && topEntries.first().isDir()) {
            moveSource = topEntries.first().absoluteFilePath();
        }

        if (!QDir().rename(moveSource, finalDir)) {
            cleanupTempFiles();
            m_busy = false;
            const QString err = "Failed to finalize managed Java runtime directory: " + finalDir;
            emit logMessage(LogSeverity::Error, "JavaInstall", err);
            emit installFailed(err);
            return;
        }

        cleanupTempFiles();

        // 4. Locate & probe bin/java
        emit stageChanged("Validating installed Java executable...");
        const QString javaExe = finalDir + "/bin/java";
        QString regErr;
        if (!m_runtimeService->registerManagedRuntime(javaExe, &regErr)) {
            DataPaths::safeRemoveDirectoryInside(m_paths->sharedJavaDir(), finalDir);
            m_busy = false;
            emit logMessage(LogSeverity::Error, "JavaInstall", regErr);
            emit installFailed(regErr);
            return;
        }

        m_busy = false;
        emit logMessage(LogSeverity::Info, "JavaInstall",
                        QString("Successfully installed and validated Eclipse Temurin Java %1 (SHA-256 verified) at %2.")
                            .arg(offer.semver, javaExe));
        emit installSucceeded(javaExe, offer.semver);
    });
}

void JavaInstallerService::cancel() {
    m_cancelled = true;
    if (m_metaGet) {
        RetryingHttpGet* g = m_metaGet;
        m_metaGet = nullptr;
        g->cancel();
        g->deleteLater();
    }
    if (m_activeReply) {
        QNetworkReply* r = m_activeReply;
        m_activeReply = nullptr;
        r->abort();
        r->deleteLater();
    }
    cleanupTempFiles();
    m_busy = false;
}

void JavaInstallerService::cleanupTempFiles() {
    if (!m_tempArchivePath.isEmpty()) {
        QFile::remove(m_tempArchivePath);
        m_tempArchivePath.clear();
    }
    if (!m_tempStagingDir.isEmpty() && m_paths) {
        if (QDir(m_tempStagingDir).exists()) {
            DataPaths::safeRemoveDirectoryInside(m_paths->sharedJavaDir(), m_tempStagingDir);
        }
        m_tempStagingDir.clear();
    }
}

} // namespace hiko
