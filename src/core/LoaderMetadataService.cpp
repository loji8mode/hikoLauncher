#include "LoaderMetadataService.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrl>

namespace hiko {

QString LoaderVersionInfo::displayLabel() const {
    QStringList tags;
    if (recommended) tags << "Recommended";
    if (latest) tags << "Latest";
    if (loader == LoaderType::Fabric) {
        tags << (stable ? "Stable" : "Beta");
    } else if (!stable) {
        tags << "Beta";
    }
    if (tags.isEmpty()) return version;
    return QString("%1  (%2)").arg(version, tags.join(", "));
}

LoaderMetadataService::LoaderMetadataService(const DataPaths* paths, QObject* parent)
    : QObject(parent), m_paths(paths) {}

LoaderMetadataService::~LoaderMetadataService() {
    for (auto it = m_inFlightListReplies.begin(); it != m_inFlightListReplies.end(); ++it) {
        if (it.value()) {
            it.value()->abort();
            it.value()->deleteLater();
        }
    }
    m_inFlightListReplies.clear();
    cancelPendingOverlayRequest();
}

QString LoaderMetadataService::fabricLoaderListUrl(const QString& mcVersion) {
    return QString("https://meta.fabricmc.net/v2/versions/loader/%1")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(mcVersion.trimmed())));
}

QString LoaderMetadataService::fabricProfileJsonUrl(const QString& mcVersion, const QString& loaderVersion) {
    return QString("https://meta.fabricmc.net/v2/versions/loader/%1/%2/profile/json")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(mcVersion.trimmed())),
             QString::fromUtf8(QUrl::toPercentEncoding(loaderVersion.trimmed())));
}

QString LoaderMetadataService::cacheKey(LoaderType loader, const QString& mcVersion) {
    return QString::number(static_cast<int>(loader)) + ":" + mcVersion.trimmed();
}

QString LoaderMetadataService::loaderListCacheFile(LoaderType loader, const QString& mcVersion) const {
    if (!m_paths || !DataPaths::isValidVersionId(mcVersion)) return {};
    return m_paths->sharedLoaderCacheDir(loader) + "/loaders_" + mcVersion + ".json";
}

void LoaderMetadataService::saveRawAtomically(const QString& filePath, const QByteArray& bytes) const {
    if (filePath.isEmpty()) return;
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QSaveFile sf(filePath);
    if (sf.open(QIODevice::WriteOnly)) {
        sf.write(bytes);
        sf.commit();
    }
}

bool LoaderMetadataService::parseFabricLoaderListJson(const QByteArray& rawJson,
                                                      const QString& mcVersion,
                                                      QVector<LoaderVersionInfo>* out,
                                                      QString* errorOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        if (errorOut) *errorOut = "Invalid Fabric loader metadata JSON: " + pe.errorString();
        return false;
    }

    const QJsonArray arr = doc.array();
    QVector<LoaderVersionInfo> parsed;
    parsed.reserve(arr.size());
    bool markedFirstStable = false;

    for (const auto& item : arr) {
        if (!item.isObject()) continue;
        const QJsonObject obj = item.toObject();
        const QJsonObject loaderObj = obj.value("loader").toObject();
        const QJsonObject interObj = obj.value("intermediary").toObject();
        const QJsonObject launcherMeta = obj.value("launcherMeta").toObject();

        const QString ver = loaderObj.value("version").toString().trimmed();
        if (ver.isEmpty() || !DataPaths::isValidLoaderVersion(ver)) continue;

        LoaderVersionInfo info;
        info.loader = LoaderType::Fabric;
        info.mcVersion = mcVersion;
        info.version = ver;
        info.stable = loaderObj.value("stable").toBool(false);
        info.recommended = false; // Fabric Meta does not classify "recommended", only "stable"
        info.latest = parsed.isEmpty();
        if (!markedFirstStable && info.stable) {
            markedFirstStable = true;
        }
        info.minJavaMajor = launcherMeta.value("min_java_version").toInt(0);
        info.intermediaryVersion = interObj.value("version").toString(mcVersion).trimmed();
        info.sourceUrl = fabricProfileJsonUrl(mcVersion, ver);
        parsed.push_back(info);
    }

    if (out) *out = parsed;
    return true;
}

bool LoaderMetadataService::loadLoaderListFromDisk(LoaderType loader,
                                                   const QString& mcVersion,
                                                   QVector<LoaderVersionInfo>* out,
                                                   QString* lastModifiedUtc) const {
    const QString path = loaderListCacheFile(loader, mcVersion);
    if (path.isEmpty() || !QFileInfo::exists(path)) return false;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray bytes = f.readAll();
    f.close();

    if (lastModifiedUtc) {
        *lastModifiedUtc = QFileInfo(path).lastModified().toUTC().toString(Qt::ISODate);
    }
    if (loader == LoaderType::Fabric) {
        return parseFabricLoaderListJson(bytes, mcVersion, out, nullptr);
    }
    return false;
}

LoaderVersionQueryResult LoaderMetadataService::cachedVersions(LoaderType loader, const QString& mcVersion) const {
    const QString key = cacheKey(loader, mcVersion);
    if (m_memoryCache.contains(key)) {
        return m_memoryCache.value(key);
    }

    LoaderVersionQueryResult res;
    res.loader = loader;
    res.mcVersion = mcVersion;

    if (loader == LoaderType::Vanilla) {
        res.state = LoaderQueryState::Ready;
        res.statusMessage = "Vanilla (no mod loader)";
        return res;
    }

    QVector<LoaderVersionInfo> diskVersions;
    QString diskTs;
    if (loadLoaderListFromDisk(loader, mcVersion, &diskVersions, &diskTs)) {
        res.versions = diskVersions;
        res.lastUpdatedUtc = diskTs;
        if (diskVersions.isEmpty()) {
            res.state = LoaderQueryState::Unsupported;
            res.statusMessage = QString("No %1 versions support Minecraft %2 (cached).").arg(loaderName(loader), mcVersion);
        } else {
            res.state = LoaderQueryState::OfflineCached;
            res.statusMessage = QString("Cached %1 versions (%2 available)").arg(loaderName(loader)).arg(diskVersions.size());
        }
        return res;
    }

    res.state = LoaderQueryState::Idle;
    return res;
}

void LoaderMetadataService::fetchVersionsForMinecraft(LoaderType loader,
                                                      const QString& mcVersion,
                                                      bool offlineMode,
                                                      bool forceRefresh) {
    const QString cleanMc = mcVersion.trimmed();
    LoaderVersionQueryResult res;
    res.loader = loader;
    res.mcVersion = cleanMc;

    if (loader == LoaderType::Vanilla || cleanMc.isEmpty()) {
        res.state = LoaderQueryState::Ready;
        emit versionsUpdated(loader, cleanMc, res);
        return;
    }
    if (!DataPaths::isValidVersionId(cleanMc)) {
        res.state = LoaderQueryState::Error;
        res.statusMessage = "Invalid Minecraft version identifier.";
        emit versionsUpdated(loader, cleanMc, res);
        return;
    }

    // Sub-milestone guard until 2.3B (Forge) and 2.3C (NeoForge) are added
    if (loader == LoaderType::Forge || loader == LoaderType::NeoForge) {
        res.state = LoaderQueryState::Error;
        res.statusMessage = QString("%1 metadata integration is coming in the next sub-milestone.")
                                .arg(loaderName(loader));
        emit versionsUpdated(loader, cleanMc, res);
        return;
    }

    const QString key = cacheKey(loader, cleanMc);

    // Return memory cache immediately if fresh and not forcing refresh
    if (!forceRefresh && m_memoryCache.contains(key)) {
        const auto& cached = m_memoryCache.value(key);
        if (cached.state == LoaderQueryState::Ready || cached.state == LoaderQueryState::Unsupported) {
            emit versionsUpdated(loader, cleanMc, cached);
            return;
        }
    }

    // Try disk cache first for offline mode or instant warm fallback
    QVector<LoaderVersionInfo> diskVersions;
    QString diskTs;
    const bool hasDiskCache = loadLoaderListFromDisk(loader, cleanMc, &diskVersions, &diskTs);

    if (offlineMode) {
        if (hasDiskCache) {
            res.versions = diskVersions;
            res.lastUpdatedUtc = diskTs;
            res.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::OfflineCached;
            res.statusMessage = diskVersions.isEmpty()
                                    ? QString("Offline (cached): %1 does not support Minecraft %2.").arg(loaderName(loader), cleanMc)
                                    : QString("Offline — using cached %1 versions (%2 available).").arg(loaderName(loader)).arg(diskVersions.size());
        } else {
            res.state = LoaderQueryState::Error;
            res.statusMessage = QString("Offline and no cached %1 metadata for Minecraft %2.").arg(loaderName(loader), cleanMc);
        }
        m_memoryCache.insert(key, res);
        emit versionsUpdated(loader, cleanMc, res);
        return;
    }

    if (m_inFlightListReplies.contains(key) && m_inFlightListReplies.value(key)) {
        return; // Already fetching
    }

    res.state = LoaderQueryState::Loading;
    res.versions = diskVersions; // Keep valid cached entries visible while refreshing
    res.statusMessage = QString("Loading %1 versions for Minecraft %2...").arg(loaderName(loader), cleanMc);
    emit versionsUpdated(loader, cleanMc, res);

    QNetworkRequest req(QUrl(fabricLoaderListUrl(cleanMc)));
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.2.3 (Linux)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);

    QNetworkReply* reply = m_nam.get(req);
    m_inFlightListReplies.insert(key, reply);

    connect(reply, &QNetworkReply::finished, this, [this, reply, loader, cleanMc, key, hasDiskCache, diskVersions, diskTs]() {
        m_inFlightListReplies.remove(key);
        LoaderVersionQueryResult out;
        out.loader = loader;
        out.mcVersion = cleanMc;

        if (reply->error() != QNetworkReply::NoError) {
            const QString errStr = reply->errorString();
            reply->deleteLater();
            if (hasDiskCache) {
                out.versions = diskVersions;
                out.lastUpdatedUtc = diskTs;
                out.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::OfflineCached;
                out.statusMessage = QString("Network error (%1) — showing cached %2 versions.").arg(errStr, loaderName(loader));
            } else {
                out.state = LoaderQueryState::Error;
                out.statusMessage = QString("Failed to load %1 metadata: %2").arg(loaderName(loader), errStr);
            }
            emit logMessage(LogSeverity::Warning, "ModLoader", out.statusMessage);
            m_memoryCache.insert(key, out);
            emit versionsUpdated(loader, cleanMc, out);
            return;
        }

        const QByteArray payload = reply->readAll();
        reply->deleteLater();

        QVector<LoaderVersionInfo> parsed;
        QString parseErr;
        if (!parseFabricLoaderListJson(payload, cleanMc, &parsed, &parseErr)) {
            if (hasDiskCache) {
                out.versions = diskVersions;
                out.lastUpdatedUtc = diskTs;
                out.state = LoaderQueryState::OfflineCached;
                out.statusMessage = QString("Invalid upstream response (%1) — preserved cached %2 metadata.").arg(parseErr, loaderName(loader));
            } else {
                out.state = LoaderQueryState::Error;
                out.statusMessage = parseErr;
            }
            emit logMessage(LogSeverity::Warning, "ModLoader", out.statusMessage);
            m_memoryCache.insert(key, out);
            emit versionsUpdated(loader, cleanMc, out);
            return;
        }

        saveRawAtomically(loaderListCacheFile(loader, cleanMc), payload);
        out.versions = parsed;
        out.lastUpdatedUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        if (parsed.isEmpty()) {
            out.state = LoaderQueryState::Unsupported;
            out.statusMessage = QString("Fabric does not support Minecraft %1.").arg(cleanMc);
        } else {
            out.state = LoaderQueryState::Ready;
            out.statusMessage = QString("%1 Fabric loader versions available for Minecraft %2.").arg(parsed.size()).arg(cleanMc);
        }
        m_memoryCache.insert(key, out);
        emit logMessage(LogSeverity::Info, "ModLoader", out.statusMessage);
        emit versionsUpdated(loader, cleanMc, out);
    });
}

bool LoaderMetadataService::isProfileOverlayCached(LoaderType loader,
                                                   const QString& mcVersion,
                                                   const QString& loaderVersion) const {
    if (!m_paths) return false;
    const QString path = m_paths->sharedLoaderProfileJsonPath(loader, mcVersion, loaderVersion);
    return !path.isEmpty() && QFileInfo::exists(path);
}

bool LoaderMetadataService::loadCachedLoaderOverlay(LoaderType loader,
                                                    const QString& mcVersion,
                                                    const QString& loaderVersion,
                                                    LoaderOverlayMetadata* out,
                                                    QString* errorOut) const {
    if (!m_paths) {
        if (errorOut) *errorOut = "DataPaths unavailable.";
        return false;
    }
    const QString path = m_paths->sharedLoaderProfileJsonPath(loader, mcVersion, loaderVersion);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        if (errorOut) *errorOut = QString("Cached %1 profile metadata not found for %2 (%3).")
                                      .arg(loaderName(loader), mcVersion, loaderVersion);
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "Failed to open cached loader profile metadata: " + path;
        return false;
    }
    const QByteArray bytes = f.readAll();
    f.close();
    if (!MinecraftMetadata::parseLoaderOverlayJson(bytes, loader, out, errorOut)) {
        return false;
    }
    if (out) out->loaderVersion = loaderVersion;
    return true;
}

void LoaderMetadataService::fetchFabricProfileOverlay(
    const QString& mcVersion,
    const QString& loaderVersion,
    bool offlineMode,
    std::function<void(bool ok, const LoaderOverlayMetadata& ov, const QString& err)> callback) {
    LoaderOverlayMetadata cachedOv;
    if (loadCachedLoaderOverlay(LoaderType::Fabric, mcVersion, loaderVersion, &cachedOv, nullptr)) {
        if (callback) callback(true, cachedOv, {});
        return;
    }

    if (offlineMode) {
        if (callback) {
            callback(false, {},
                     QString("Offline Mode is enabled and Fabric %1 metadata for Minecraft %2 is not cached locally.")
                         .arg(loaderVersion, mcVersion));
        }
        return;
    }

    if (!DataPaths::isValidVersionId(mcVersion) || !DataPaths::isValidLoaderVersion(loaderVersion)) {
        if (callback) callback(false, {}, "Invalid Minecraft or Fabric loader version identifier.");
        return;
    }

    cancelPendingOverlayRequest();

    QNetworkRequest req(QUrl(fabricProfileJsonUrl(mcVersion, loaderVersion)));
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.2.3 (Linux)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(20000);

    m_inFlightOverlayReply = m_nam.get(req);
    connect(m_inFlightOverlayReply, &QNetworkReply::finished, this, [this, mcVersion, loaderVersion, callback]() {
        QNetworkReply* reply = m_inFlightOverlayReply;
        m_inFlightOverlayReply = nullptr;
        if (!reply) return;

        if (reply->error() == QNetworkReply::OperationCanceledError) {
            reply->deleteLater();
            if (callback) callback(false, {}, "Cancelled");
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            const QString err = QString("Failed to download Fabric profile metadata (%1 for MC %2): %3")
                                    .arg(loaderVersion, mcVersion, reply->errorString());
            reply->deleteLater();
            if (callback) callback(false, {}, err);
            return;
        }

        const QByteArray payload = reply->readAll();
        reply->deleteLater();

        LoaderOverlayMetadata ov;
        QString parseErr;
        if (!MinecraftMetadata::parseLoaderOverlayJson(payload, LoaderType::Fabric, &ov, &parseErr)) {
            if (callback) callback(false, {}, parseErr);
            return;
        }
        ov.loaderVersion = loaderVersion;

        // Cache atomically for offline relaunch and shared reuse
        if (m_paths) {
            saveRawAtomically(m_paths->sharedLoaderProfileJsonPath(LoaderType::Fabric, mcVersion, loaderVersion), payload);
        }
        emit logMessage(LogSeverity::Info, "ModLoader",
                        QString("Cached Fabric Loader %1 profile metadata for Minecraft %2 (%3 libraries).")
                            .arg(loaderVersion, mcVersion)
                            .arg(ov.libraries.size()));
        if (callback) callback(true, ov, {});
    });
}

void LoaderMetadataService::cancelPendingOverlayRequest() {
    if (m_inFlightOverlayReply) {
        QNetworkReply* r = m_inFlightOverlayReply;
        m_inFlightOverlayReply = nullptr;
        r->abort();
        r->deleteLater();
    }
}

} // namespace hiko
