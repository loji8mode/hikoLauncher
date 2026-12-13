#include "LoaderMetadataService.h"
#include "DownloadManager.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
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

QString LoaderMetadataService::forgePromotionsUrl() {
    return QStringLiteral("https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json");
}

QString LoaderMetadataService::forgeMavenMetadataUrl() {
    return QStringLiteral("https://maven.minecraftforge.net/net/minecraftforge/forge/maven-metadata.xml");
}

QString LoaderMetadataService::forgeInstallerJarUrl(const QString& mcVersion, const QString& forgeVersion) {
    const QString fullVer = mcVersion.trimmed() + "-" + forgeVersion.trimmed();
    return QString("https://maven.minecraftforge.net/net/minecraftforge/forge/%1/forge-%1-installer.jar")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(fullVer)));
}

QString LoaderMetadataService::neoForgeMavenMetadataUrl() {
    return QStringLiteral("https://maven.neoforged.net/releases/net/neoforged/neoforge/maven-metadata.xml");
}

QString LoaderMetadataService::neoForgeInstallerJarUrl(const QString& neoForgeVersion) {
    const QString cleanVer = neoForgeVersion.trimmed();
    return QString("https://maven.neoforged.net/releases/net/neoforged/neoforge/%1/neoforge-%1-installer.jar")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(cleanVer)));
}

QString LoaderMetadataService::neoForgePrefixForMinecraft(const QString& mcVersion) {
    // Official NeoForge versioning:
    // - MC 1.X.Y (X >= 20, e.g. 1.21.1 -> "21.1.", 1.21 -> "21.0.", 1.20.4 -> "20.4.")
    // - MC 26.X.Y (2026+ releases, e.g. 26.3 -> "26.3.0.", 26.1.2 -> "26.1.2.")
    static const QRegularExpression rx(QStringLiteral("^(\\d+)\\.(\\d+)(?:\\.(\\d+))?$"));
    const auto m = rx.match(mcVersion.trimmed());
    if (!m.hasMatch()) return {};
    const int a = m.captured(1).toInt();
    const int b = m.captured(2).toInt();
    const int c = m.captured(3).isEmpty() ? 0 : m.captured(3).toInt();
    if (a == 1) {
        if (b < 20 || (b == 20 && c < 2)) return {}; // net.neoforged:neoforge starts at MC 1.20.2+
        return QString("%1.%2.").arg(b).arg(c);
    }
    if (a >= 26) {
        return QString("%1.%2.%3.").arg(a).arg(b).arg(c);
    }
    return {};
}

QString LoaderMetadataService::cacheKey(LoaderType loader, const QString& mcVersion) {
    return QString::number(static_cast<int>(loader)) + ":" + mcVersion.trimmed();
}

QString LoaderMetadataService::loaderListCacheFile(LoaderType loader, const QString& mcVersion) const {
    if (!m_paths || !DataPaths::isValidVersionId(mcVersion)) return {};
    return m_paths->sharedLoaderCacheDir(loader) + "/loaders_" + mcVersion + ".json";
}

QString LoaderMetadataService::forgePromotionsCacheFile() const {
    if (!m_paths) return {};
    return m_paths->sharedLoaderCacheDir(LoaderType::Forge) + "/promotions_slim.json";
}

QString LoaderMetadataService::forgeMavenCacheFile() const {
    if (!m_paths) return {};
    return m_paths->sharedLoaderCacheDir(LoaderType::Forge) + "/maven-metadata.xml";
}

QString LoaderMetadataService::neoForgeMavenCacheFile() const {
    if (!m_paths) return {};
    return m_paths->sharedLoaderCacheDir(LoaderType::NeoForge) + "/maven-metadata.xml";
}

QString LoaderMetadataService::installerJarCacheFile(LoaderType loader,
                                                     const QString& mcVersion,
                                                     const QString& loaderVersion) const {
    if (!m_paths || !DataPaths::isValidVersionId(mcVersion) || !DataPaths::isValidLoaderVersion(loaderVersion)) return {};
    if (loader == LoaderType::Forge) {
        return m_paths->sharedLoaderInstallersDir(loader) + QString("/forge-%1-%2-installer.jar").arg(mcVersion, loaderVersion);
    }
    if (loader == LoaderType::NeoForge) {
        return m_paths->sharedLoaderInstallersDir(loader) + QString("/neoforge-%1-installer.jar").arg(loaderVersion);
    }
    return {};
}

QString LoaderMetadataService::installProfileCacheFile(LoaderType loader,
                                                       const QString& mcVersion,
                                                       const QString& loaderVersion) const {
    if (!m_paths) return {};
    const QString genDir = m_paths->sharedLoaderGeneratedDir(loader, mcVersion, loaderVersion);
    return genDir.isEmpty() ? QString() : (genDir + "/install_profile.json");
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

bool LoaderMetadataService::parseForgeMetadata(const QByteArray& mavenMetadataXml,
                                               const QByteArray& promotionsSlimJson,
                                               const QString& mcVersion,
                                               QVector<LoaderVersionInfo>* out,
                                               QString* errorOut) {
    const QString cleanMc = mcVersion.trimmed();
    if (cleanMc.isEmpty() || !DataPaths::isValidVersionId(cleanMc)) {
        if (errorOut) *errorOut = "Invalid Minecraft version for Forge metadata.";
        return false;
    }

    // Parse official Forge promotions_slim.json (if present) for authoritative recommended/latest tags
    QString promoRecommended;
    QString promoLatest;
    if (!promotionsSlimJson.isEmpty()) {
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(promotionsSlimJson, &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject promos = doc.object().value("promos").toObject();
            promoRecommended = promos.value(cleanMc + "-recommended").toString().trimmed();
            promoLatest = promos.value(cleanMc + "-latest").toString().trimmed();
        }
    }

    // Parse maven-metadata.xml <version>1.20.1-47.4.28</version> entries
    const QString xmlText = QString::fromUtf8(mavenMetadataXml);
    static const QRegularExpression rxVer(QStringLiteral("<version>\\s*([^<\\s]+)\\s*</version>"));
    const QString prefix = cleanMc + "-";
    QStringList matchedForgeVersions;
    auto it = rxVer.globalMatch(xmlText);
    while (it.hasNext()) {
        const QString fullVer = it.next().captured(1).trimmed();
        if (!fullVer.startsWith(prefix)) continue;
        const QString forgeVer = fullVer.mid(prefix.size());
        // Ignore legacy double-suffixed coordinates like "1.8.9-11.15.1.1722-1.8.9"
        if (forgeVer.isEmpty() || forgeVer.contains('-') || !DataPaths::isValidLoaderVersion(forgeVer)) continue;
        if (!matchedForgeVersions.contains(forgeVer)) {
            matchedForgeVersions.push_back(forgeVer);
        }
    }

    // If maven XML didn't list versions but promotions did, include them honestly
    if (!promoRecommended.isEmpty() && !matchedForgeVersions.contains(promoRecommended)) {
        matchedForgeVersions.push_back(promoRecommended);
    }
    if (!promoLatest.isEmpty() && !matchedForgeVersions.contains(promoLatest)) {
        matchedForgeVersions.push_back(promoLatest);
    }

    if (xmlText.isEmpty() && matchedForgeVersions.isEmpty()) {
        if (errorOut) *errorOut = "Forge Maven metadata is empty or invalid.";
        return false;
    }

    // Maven metadata lists oldest -> newest; reverse so newest is at index 0
    QVector<LoaderVersionInfo> parsed;
    parsed.reserve(matchedForgeVersions.size());
    for (int i = matchedForgeVersions.size() - 1; i >= 0; --i) {
        const QString& fv = matchedForgeVersions[i];
        LoaderVersionInfo info;
        info.loader = LoaderType::Forge;
        info.mcVersion = cleanMc;
        info.version = fv;
        info.stable = !fv.contains("beta", Qt::CaseInsensitive) && !fv.contains("alpha", Qt::CaseInsensitive);
        info.recommended = (!promoRecommended.isEmpty() && fv == promoRecommended);
        info.latest = (!promoLatest.isEmpty() ? (fv == promoLatest) : (i == matchedForgeVersions.size() - 1));
        info.sourceUrl = forgeInstallerJarUrl(cleanMc, fv);
        parsed.push_back(info);
    }

    if (out) *out = parsed;
    return true;
}

bool LoaderMetadataService::parseNeoForgeMetadata(const QByteArray& mavenMetadataXml,
                                                  const QString& mcVersion,
                                                  QVector<LoaderVersionInfo>* out,
                                                  QString* errorOut) {
    const QString cleanMc = mcVersion.trimmed();
    if (cleanMc.isEmpty() || !DataPaths::isValidVersionId(cleanMc)) {
        if (errorOut) *errorOut = "Invalid Minecraft version for NeoForge metadata.";
        return false;
    }

    const QString xmlText = QString::fromUtf8(mavenMetadataXml);
    if (!xmlText.contains("<version>")) {
        if (errorOut) *errorOut = "NeoForge Maven metadata XML is empty or invalid.";
        return false;
    }

    const QString prefix = neoForgePrefixForMinecraft(cleanMc);
    if (prefix.isEmpty()) {
        if (out) out->clear();
        return true; // Valid parse, unsupported MC version (e.g. 1.20.1 or older)
    }

    static const QRegularExpression rxVer(QStringLiteral("<version>\\s*([^<\\s]+)\\s*</version>"));
    QStringList matched;
    auto it = rxVer.globalMatch(xmlText);
    while (it.hasNext()) {
        const QString ver = it.next().captured(1).trimmed();
        if (!ver.startsWith(prefix)) continue;
        if (!DataPaths::isValidLoaderVersion(ver)) continue;
        if (!matched.contains(ver)) matched.push_back(ver);
    }

    // Reverse Maven chronological order so newest compatible NeoForge version is index 0
    QVector<LoaderVersionInfo> parsed;
    parsed.reserve(matched.size());
    for (int i = matched.size() - 1; i >= 0; --i) {
        const QString& nv = matched[i];
        LoaderVersionInfo info;
        info.loader = LoaderType::NeoForge;
        info.mcVersion = cleanMc;
        info.version = nv;
        info.stable = !nv.contains("beta", Qt::CaseInsensitive) && !nv.contains("alpha", Qt::CaseInsensitive);
        info.recommended = false; // NeoForge does not classify "recommended"
        info.latest = (i == matched.size() - 1);
        info.sourceUrl = neoForgeInstallerJarUrl(nv);
        parsed.push_back(info);
    }

    if (out) *out = parsed;
    return true;
}

bool LoaderMetadataService::loadLoaderListFromDisk(LoaderType loader,
                                                   const QString& mcVersion,
                                                   QVector<LoaderVersionInfo>* out,
                                                   QString* lastModifiedUtc) const {
    if (loader == LoaderType::Fabric) {
        const QString path = loaderListCacheFile(loader, mcVersion);
        if (path.isEmpty() || !QFileInfo::exists(path)) return false;

        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return false;
        const QByteArray bytes = f.readAll();
        f.close();

        if (lastModifiedUtc) {
            *lastModifiedUtc = QFileInfo(path).lastModified().toUTC().toString(Qt::ISODate);
        }
        return parseFabricLoaderListJson(bytes, mcVersion, out, nullptr);
    }

    if (loader == LoaderType::Forge) {
        const QString mavenPath = forgeMavenCacheFile();
        const QString promoPath = forgePromotionsCacheFile();
        if (mavenPath.isEmpty() || !QFileInfo::exists(mavenPath)) return false;

        QFile mf(mavenPath);
        if (!mf.open(QIODevice::ReadOnly)) return false;
        const QByteArray mavenBytes = mf.readAll();
        mf.close();

        QByteArray promoBytes;
        QFile pf(promoPath);
        if (pf.open(QIODevice::ReadOnly)) {
            promoBytes = pf.readAll();
            pf.close();
        }
        if (lastModifiedUtc) {
            *lastModifiedUtc = QFileInfo(mavenPath).lastModified().toUTC().toString(Qt::ISODate);
        }
        return parseForgeMetadata(mavenBytes, promoBytes, mcVersion, out, nullptr);
    }

    if (loader == LoaderType::NeoForge) {
        const QString mavenPath = neoForgeMavenCacheFile();
        if (mavenPath.isEmpty() || !QFileInfo::exists(mavenPath)) return false;

        QFile mf(mavenPath);
        if (!mf.open(QIODevice::ReadOnly)) return false;
        const QByteArray mavenBytes = mf.readAll();
        mf.close();

        if (lastModifiedUtc) {
            *lastModifiedUtc = QFileInfo(mavenPath).lastModified().toUTC().toString(Qt::ISODate);
        }
        return parseNeoForgeMetadata(mavenBytes, mcVersion, out, nullptr);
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

    if (loader == LoaderType::Forge) {
        fetchForgeVersionsForMinecraft(cleanMc, offlineMode, forceRefresh);
        return;
    }
    if (loader == LoaderType::NeoForge) {
        fetchNeoForgeVersionsForMinecraft(cleanMc, offlineMode, forceRefresh);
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
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux)");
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
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    auto* getter = new RetryingHttpGet(&m_nam, this);
    m_inFlightOverlayGet = getter;
    connect(getter, &RetryingHttpGet::retryScheduled, this, [this](int, int, int, const QString& status) {
        emit logMessage(LogSeverity::Warning, "ModLoader", status);
    });
    connect(getter, &RetryingHttpGet::finished, this,
            [this, getter, mcVersion, loaderVersion, callback](bool ok, const QByteArray& payload, int, QNetworkReply::NetworkError netErr, const QString& errStr) {
        if (m_inFlightOverlayGet == getter) m_inFlightOverlayGet = nullptr;
        getter->deleteLater();

        if (netErr == QNetworkReply::OperationCanceledError) {
            if (callback) callback(false, {}, "Cancelled");
            return;
        }
        if (!ok) {
            const QString err = QString("Failed to download Fabric profile metadata (%1 for MC %2): %3")
                                    .arg(loaderVersion, mcVersion, errStr);
            if (callback) callback(false, {}, err);
            return;
        }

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

    NetworkRetryConfig retryCfg;
    retryCfg.transferTimeoutMs = 20000;
    getter->start(req, QString("Fabric %1 metadata").arg(loaderVersion), retryCfg);
}

void LoaderMetadataService::cancelPendingOverlayRequest() {
    if (m_inFlightOverlayGet) {
        RetryingHttpGet* g = m_inFlightOverlayGet;
        m_inFlightOverlayGet = nullptr;
        g->cancel();
        g->deleteLater();
    }
    if (m_inFlightOverlayReply) {
        QNetworkReply* r = m_inFlightOverlayReply;
        m_inFlightOverlayReply = nullptr;
        r->abort();
        r->deleteLater();
    }
}

void LoaderMetadataService::fetchForgeVersionsForMinecraft(const QString& mcVersion,
                                                           bool offlineMode,
                                                           bool forceRefresh) {
    const QString key = cacheKey(LoaderType::Forge, mcVersion);
    if (!forceRefresh && m_memoryCache.contains(key)) {
        const auto& cached = m_memoryCache.value(key);
        if (cached.state == LoaderQueryState::Ready || cached.state == LoaderQueryState::Unsupported) {
            emit versionsUpdated(LoaderType::Forge, mcVersion, cached);
            return;
        }
    }

    QVector<LoaderVersionInfo> diskVersions;
    QString diskTs;
    const bool hasDiskCache = loadLoaderListFromDisk(LoaderType::Forge, mcVersion, &diskVersions, &diskTs);

    if (offlineMode) {
        LoaderVersionQueryResult out;
        out.loader = LoaderType::Forge;
        out.mcVersion = mcVersion;
        if (hasDiskCache) {
            out.versions = diskVersions;
            out.lastUpdatedUtc = diskTs;
            out.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::OfflineCached;
            out.statusMessage = diskVersions.isEmpty()
                                    ? QString("Offline (cached): Forge does not list versions for Minecraft %1.").arg(mcVersion)
                                    : QString("Offline — using cached Forge versions (%1 available).").arg(diskVersions.size());
        } else {
            out.state = LoaderQueryState::Error;
            out.statusMessage = QString("Offline and no cached Forge metadata for Minecraft %1.").arg(mcVersion);
        }
        m_memoryCache.insert(key, out);
        emit versionsUpdated(LoaderType::Forge, mcVersion, out);
        return;
    }

    // If disk cache is already fresh (< 15 min) and not forcing refresh, serve straight from disk cleanly
    if (!forceRefresh && hasDiskCache && !forgeMavenCacheFile().isEmpty()) {
        const qint64 ageSecs = QFileInfo(forgeMavenCacheFile()).lastModified().secsTo(QDateTime::currentDateTime());
        if (ageSecs >= 0 && ageSecs < 900) {
            LoaderVersionQueryResult out;
            out.loader = LoaderType::Forge;
            out.mcVersion = mcVersion;
            out.versions = diskVersions;
            out.lastUpdatedUtc = diskTs;
            out.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::Ready;
            out.statusMessage = diskVersions.isEmpty()
                                    ? QString("Forge does not support Minecraft %1.").arg(mcVersion)
                                    : QString("%1 Forge versions available for Minecraft %2.").arg(diskVersions.size()).arg(mcVersion);
            m_memoryCache.insert(key, out);
            emit versionsUpdated(LoaderType::Forge, mcVersion, out);
            return;
        }
    }

    const QString inflightKey = "forge-global-fetch:" + mcVersion;
    if (m_inFlightListReplies.contains(inflightKey) && m_inFlightListReplies.value(inflightKey)) {
        return;
    }

    LoaderVersionQueryResult loading;
    loading.loader = LoaderType::Forge;
    loading.mcVersion = mcVersion;
    loading.state = LoaderQueryState::Loading;
    loading.versions = diskVersions;
    loading.statusMessage = QString("Loading official Forge metadata for Minecraft %1...").arg(mcVersion);
    emit versionsUpdated(LoaderType::Forge, mcVersion, loading);

    // Step 1: Fetch promotions_slim.json (for authoritative Recommended / Latest flags)
    QNetworkRequest promoReq{QUrl(forgePromotionsUrl())};
    promoReq.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux)");
    promoReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    promoReq.setTransferTimeout(15000);

    QNetworkReply* promoReply = m_nam.get(promoReq);
    m_inFlightListReplies.insert(inflightKey, promoReply);

    connect(promoReply, &QNetworkReply::finished, this, [this, promoReply, mcVersion, key, inflightKey, hasDiskCache, diskVersions, diskTs]() {
        QByteArray promoBytes;
        if (promoReply->error() == QNetworkReply::NoError) {
            promoBytes = promoReply->readAll();
            saveRawAtomically(forgePromotionsCacheFile(), promoBytes);
        } else {
            // Fall back to existing promotions cache if available
            QFile pf(forgePromotionsCacheFile());
            if (pf.open(QIODevice::ReadOnly)) promoBytes = pf.readAll();
        }
        promoReply->deleteLater();

        // Step 2: Fetch official maven-metadata.xml from maven.minecraftforge.net
        QNetworkRequest mavenReq{QUrl(forgeMavenMetadataUrl())};
        mavenReq.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux)");
        mavenReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        mavenReq.setTransferTimeout(20000);

        QNetworkReply* mavenReply = m_nam.get(mavenReq);
        m_inFlightListReplies.insert(inflightKey, mavenReply);

        connect(mavenReply, &QNetworkReply::finished, this, [this, mavenReply, promoBytes, mcVersion, key, inflightKey, hasDiskCache, diskVersions, diskTs]() {
            m_inFlightListReplies.remove(inflightKey);
            LoaderVersionQueryResult out;
            out.loader = LoaderType::Forge;
            out.mcVersion = mcVersion;

            if (mavenReply->error() != QNetworkReply::NoError) {
                const QString errStr = mavenReply->errorString();
                mavenReply->deleteLater();
                if (hasDiskCache) {
                    out.versions = diskVersions;
                    out.lastUpdatedUtc = diskTs;
                    out.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::OfflineCached;
                    out.statusMessage = QString("Network error (%1) — showing cached Forge versions.").arg(errStr);
                } else {
                    out.state = LoaderQueryState::Error;
                    out.statusMessage = "Failed to load Forge metadata: " + errStr;
                }
                emit logMessage(LogSeverity::Warning, "ModLoader", out.statusMessage);
                m_memoryCache.insert(key, out);
                emit versionsUpdated(LoaderType::Forge, mcVersion, out);
                return;
            }

            const QByteArray mavenBytes = mavenReply->readAll();
            mavenReply->deleteLater();

            QVector<LoaderVersionInfo> parsed;
            QString parseErr;
            if (!parseForgeMetadata(mavenBytes, promoBytes, mcVersion, &parsed, &parseErr)) {
                if (hasDiskCache) {
                    out.versions = diskVersions;
                    out.lastUpdatedUtc = diskTs;
                    out.state = LoaderQueryState::OfflineCached;
                    out.statusMessage = "Invalid Forge metadata response — preserved cached metadata.";
                } else {
                    out.state = LoaderQueryState::Error;
                    out.statusMessage = parseErr;
                }
                m_memoryCache.insert(key, out);
                emit versionsUpdated(LoaderType::Forge, mcVersion, out);
                return;
            }

            saveRawAtomically(forgeMavenCacheFile(), mavenBytes);
            out.versions = parsed;
            out.lastUpdatedUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            if (parsed.isEmpty()) {
                out.state = LoaderQueryState::Unsupported;
                out.statusMessage = QString("Forge does not support Minecraft %1.").arg(mcVersion);
            } else {
                out.state = LoaderQueryState::Ready;
                out.statusMessage = QString("%1 Forge versions available for Minecraft %2.").arg(parsed.size()).arg(mcVersion);
            }
            m_memoryCache.insert(key, out);
            emit logMessage(LogSeverity::Info, "ModLoader", out.statusMessage);
            emit versionsUpdated(LoaderType::Forge, mcVersion, out);
        });
    });
}

void LoaderMetadataService::fetchNeoForgeVersionsForMinecraft(const QString& mcVersion,
                                                              bool offlineMode,
                                                              bool forceRefresh) {
    const QString key = cacheKey(LoaderType::NeoForge, mcVersion);
    if (!forceRefresh && m_memoryCache.contains(key)) {
        const auto& cached = m_memoryCache.value(key);
        if (cached.state == LoaderQueryState::Ready || cached.state == LoaderQueryState::Unsupported) {
            emit versionsUpdated(LoaderType::NeoForge, mcVersion, cached);
            return;
        }
    }

    QVector<LoaderVersionInfo> diskVersions;
    QString diskTs;
    const bool hasDiskCache = loadLoaderListFromDisk(LoaderType::NeoForge, mcVersion, &diskVersions, &diskTs);

    if (offlineMode) {
        LoaderVersionQueryResult out;
        out.loader = LoaderType::NeoForge;
        out.mcVersion = mcVersion;
        if (hasDiskCache) {
            out.versions = diskVersions;
            out.lastUpdatedUtc = diskTs;
            out.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::OfflineCached;
            out.statusMessage = diskVersions.isEmpty()
                                    ? QString("Offline (cached): NeoForge does not support Minecraft %1.").arg(mcVersion)
                                    : QString("Offline — using cached NeoForge versions (%1 available).").arg(diskVersions.size());
        } else {
            out.state = LoaderQueryState::Error;
            out.statusMessage = QString("Offline and no cached NeoForge metadata for Minecraft %1.").arg(mcVersion);
        }
        m_memoryCache.insert(key, out);
        emit versionsUpdated(LoaderType::NeoForge, mcVersion, out);
        return;
    }

    if (!forceRefresh && hasDiskCache && !neoForgeMavenCacheFile().isEmpty()) {
        const qint64 ageSecs = QFileInfo(neoForgeMavenCacheFile()).lastModified().secsTo(QDateTime::currentDateTime());
        if (ageSecs >= 0 && ageSecs < 900) {
            LoaderVersionQueryResult out;
            out.loader = LoaderType::NeoForge;
            out.mcVersion = mcVersion;
            out.versions = diskVersions;
            out.lastUpdatedUtc = diskTs;
            out.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::Ready;
            out.statusMessage = diskVersions.isEmpty()
                                    ? QString("NeoForge does not support Minecraft %1.").arg(mcVersion)
                                    : QString("%1 NeoForge versions available for Minecraft %2.").arg(diskVersions.size()).arg(mcVersion);
            m_memoryCache.insert(key, out);
            emit versionsUpdated(LoaderType::NeoForge, mcVersion, out);
            return;
        }
    }

    const QString inflightKey = "neoforge-global-fetch:" + mcVersion;
    if (m_inFlightListReplies.contains(inflightKey) && m_inFlightListReplies.value(inflightKey)) {
        return;
    }

    LoaderVersionQueryResult loading;
    loading.loader = LoaderType::NeoForge;
    loading.mcVersion = mcVersion;
    loading.state = LoaderQueryState::Loading;
    loading.versions = diskVersions;
    loading.statusMessage = QString("Loading official NeoForge metadata for Minecraft %1...").arg(mcVersion);
    emit versionsUpdated(LoaderType::NeoForge, mcVersion, loading);

    QNetworkRequest mavenReq{QUrl(neoForgeMavenMetadataUrl())};
    mavenReq.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux)");
    mavenReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    mavenReq.setTransferTimeout(20000);

    QNetworkReply* mavenReply = m_nam.get(mavenReq);
    m_inFlightListReplies.insert(inflightKey, mavenReply);

    connect(mavenReply, &QNetworkReply::finished, this, [this, mavenReply, mcVersion, key, inflightKey, hasDiskCache, diskVersions, diskTs]() {
        m_inFlightListReplies.remove(inflightKey);
        LoaderVersionQueryResult out;
        out.loader = LoaderType::NeoForge;
        out.mcVersion = mcVersion;

        if (mavenReply->error() != QNetworkReply::NoError) {
            const QString errStr = mavenReply->errorString();
            mavenReply->deleteLater();
            if (hasDiskCache) {
                out.versions = diskVersions;
                out.lastUpdatedUtc = diskTs;
                out.state = diskVersions.isEmpty() ? LoaderQueryState::Unsupported : LoaderQueryState::OfflineCached;
                out.statusMessage = QString("Network error (%1) — showing cached NeoForge versions.").arg(errStr);
            } else {
                out.state = LoaderQueryState::Error;
                out.statusMessage = "Failed to load NeoForge metadata: " + errStr;
            }
            emit logMessage(LogSeverity::Warning, "ModLoader", out.statusMessage);
            m_memoryCache.insert(key, out);
            emit versionsUpdated(LoaderType::NeoForge, mcVersion, out);
            return;
        }

        const QByteArray mavenBytes = mavenReply->readAll();
        mavenReply->deleteLater();

        QVector<LoaderVersionInfo> parsed;
        QString parseErr;
        if (!parseNeoForgeMetadata(mavenBytes, mcVersion, &parsed, &parseErr)) {
            if (hasDiskCache) {
                out.versions = diskVersions;
                out.lastUpdatedUtc = diskTs;
                out.state = LoaderQueryState::OfflineCached;
                out.statusMessage = "Invalid NeoForge metadata response — preserved cached metadata.";
            } else {
                out.state = LoaderQueryState::Error;
                out.statusMessage = parseErr;
            }
            m_memoryCache.insert(key, out);
            emit versionsUpdated(LoaderType::NeoForge, mcVersion, out);
            return;
        }

        saveRawAtomically(neoForgeMavenCacheFile(), mavenBytes);
        out.versions = parsed;
        out.lastUpdatedUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        if (parsed.isEmpty()) {
            out.state = LoaderQueryState::Unsupported;
            out.statusMessage = QString("NeoForge does not support Minecraft %1.").arg(mcVersion);
        } else {
            out.state = LoaderQueryState::Ready;
            out.statusMessage = QString("%1 NeoForge versions available for Minecraft %2.").arg(parsed.size()).arg(mcVersion);
        }
        m_memoryCache.insert(key, out);
        emit logMessage(LogSeverity::Info, "ModLoader", out.statusMessage);
        emit versionsUpdated(LoaderType::NeoForge, mcVersion, out);
    });
}

bool LoaderMetadataService::loadCachedInstallerBundle(LoaderType loader,
                                                      const QString& mcVersion,
                                                      const QString& loaderVersion,
                                                      PreparedInstallerBundle* out,
                                                      QString* errorOut) const {
    const QString jarPath = installerJarCacheFile(loader, mcVersion, loaderVersion);
    const QString profPath = installProfileCacheFile(loader, mcVersion, loaderVersion);
    const QString verPath = m_paths ? m_paths->sharedLoaderProfileJsonPath(loader, mcVersion, loaderVersion) : QString();

    if (jarPath.isEmpty() || profPath.isEmpty() || verPath.isEmpty()) {
        if (errorOut) *errorOut = "Invalid loader cache paths.";
        return false;
    }
    if (!DownloadManager::isFileValidOnDisk(jarPath, {}, -1) ||
        !QFileInfo::exists(profPath) || !QFileInfo::exists(verPath)) {
        return false;
    }

    QFile pf(profPath);
    QFile vf(verPath);
    if (!pf.open(QIODevice::ReadOnly) || !vf.open(QIODevice::ReadOnly)) return false;

    ForgeInstallProfile ip;
    LoaderOverlayMetadata ov;
    if (!ForgeInstallerProcessor::parseInstallProfileJson(pf.readAll(), &ip, errorOut)) return false;
    if (!MinecraftMetadata::parseLoaderOverlayJson(vf.readAll(), loader, &ov, errorOut)) return false;
    ov.loaderVersion = loaderVersion;

    if (out) {
        out->loader = loader;
        out->installerJarPath = jarPath;
        out->installProfile = ip;
        out->overlay = ov;
    }
    return true;
}

void LoaderMetadataService::prepareInstallerBundle(
    LoaderType loader,
    const QString& mcVersion,
    const QString& loaderVersion,
    bool offlineMode,
    std::function<void(bool ok, const PreparedInstallerBundle& bundle, const QString& err)> callback) {
    PreparedInstallerBundle cached;
    if (loadCachedInstallerBundle(loader, mcVersion, loaderVersion, &cached, nullptr)) {
        if (callback) callback(true, cached, {});
        return;
    }

    if (offlineMode) {
        if (callback) {
            callback(false, {},
                     QString("Offline Mode is enabled and %1 %2 installer metadata for Minecraft %3 is not cached locally.")
                         .arg(loaderName(loader), loaderVersion, mcVersion));
        }
        return;
    }

    QString jarUrl;
    if (loader == LoaderType::Forge) {
        jarUrl = forgeInstallerJarUrl(mcVersion, loaderVersion);
    } else if (loader == LoaderType::NeoForge) {
        jarUrl = neoForgeInstallerJarUrl(loaderVersion);
    } else {
        if (callback) callback(false, {}, QString("Installer URL not configured for %1.").arg(loaderName(loader)));
        return;
    }

    const QString jarPath = installerJarCacheFile(loader, mcVersion, loaderVersion);
    const QString profPath = installProfileCacheFile(loader, mcVersion, loaderVersion);
    const QString verPath = m_paths ? m_paths->sharedLoaderProfileJsonPath(loader, mcVersion, loaderVersion) : QString();
    if (jarPath.isEmpty() || profPath.isEmpty() || verPath.isEmpty()) {
        if (callback) callback(false, {}, "Invalid Minecraft or loader version identifier.");
        return;
    }

    cancelPendingOverlayRequest();

    // Fetch official .sha1 sidecar first (best-effort; verified strictly when valid 40-char SHA-1 returned)
    QNetworkRequest shaReq(QUrl(jarUrl + ".sha1"));
    shaReq.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux)");
    shaReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    shaReq.setTransferTimeout(12000);

    m_inFlightOverlayReply = m_nam.get(shaReq);
    connect(m_inFlightOverlayReply, &QNetworkReply::finished, this,
            [this, loader, mcVersion, loaderVersion, jarUrl, jarPath, profPath, verPath, callback]() {
        QNetworkReply* shaReply = m_inFlightOverlayReply;
        m_inFlightOverlayReply = nullptr;
        if (!shaReply) return;

        if (shaReply->error() == QNetworkReply::OperationCanceledError) {
            shaReply->deleteLater();
            if (callback) callback(false, {}, "Cancelled");
            return;
        }
        QString expectedSha1;
        if (shaReply->error() == QNetworkReply::NoError) {
            const QString candidate = QString::fromUtf8(shaReply->readAll()).trimmed().split(' ').first().toLower();
            if (MinecraftMetadata::isValidSha1Hex(candidate)) expectedSha1 = candidate;
        }
        shaReply->deleteLater();

        // If installer JAR is already cached & passes SHA-1, skip network download and extract metadata!
        auto extractAndFinish = [this, loader, mcVersion, loaderVersion, jarPath, profPath, verPath, callback]() {
            QByteArray ipBytes, verBytes;
            QString err;
            if (!ForgeInstallerProcessor::readZipEntryBytes(jarPath, "install_profile.json", &ipBytes, &err)) {
                if (callback) callback(false, {}, err);
                return;
            }
            if (!ForgeInstallerProcessor::readZipEntryBytes(jarPath, "version.json", &verBytes, &err)) {
                if (callback) callback(false, {}, err);
                return;
            }
            ForgeInstallProfile ip;
            if (!ForgeInstallerProcessor::parseInstallProfileJson(ipBytes, &ip, &err)) {
                if (callback) callback(false, {}, err);
                return;
            }
            LoaderOverlayMetadata ov;
            if (!MinecraftMetadata::parseLoaderOverlayJson(verBytes, loader, &ov, &err)) {
                if (callback) callback(false, {}, err);
                return;
            }
            ov.loaderVersion = loaderVersion;

            saveRawAtomically(profPath, ipBytes);
            saveRawAtomically(verPath, verBytes);

            emit logMessage(LogSeverity::Info, "ModLoader",
                            QString("Prepared %1 %2 installer bundle for Minecraft %3 (%4 installer libs, %5 client processors, %6 runtime libs).")
                                .arg(loaderName(loader), loaderVersion, mcVersion)
                                .arg(ip.libraries.size())
                                .arg(ip.clientProcessors.size())
                                .arg(ov.libraries.size()));

            PreparedInstallerBundle bundle;
            bundle.loader = loader;
            bundle.installerJarPath = jarPath;
            bundle.installProfile = ip;
            bundle.overlay = ov;
            if (callback) callback(true, bundle, {});
        };

        if (DownloadManager::isFileValidOnDisk(jarPath, expectedSha1, -1)) {
            extractAndFinish();
            return;
        }

        // Download official installer JAR atomically
        QNetworkRequest jarReq((QUrl(jarUrl)));
        jarReq.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux)");
        jarReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        jarReq.setTransferTimeout(60000);

        m_inFlightOverlayReply = m_nam.get(jarReq);
        connect(m_inFlightOverlayReply, &QNetworkReply::finished, this,
                [this, loader, loaderVersion, expectedSha1, jarPath, extractAndFinish, callback]() {
            QNetworkReply* reply = m_inFlightOverlayReply;
            m_inFlightOverlayReply = nullptr;
            if (!reply) return;

            if (reply->error() == QNetworkReply::OperationCanceledError) {
                reply->deleteLater();
                if (callback) callback(false, {}, "Cancelled");
                return;
            }
            if (reply->error() != QNetworkReply::NoError) {
                const QString err = QString("Failed to download %1 %2 installer JAR: %3")
                                        .arg(loaderName(loader), loaderVersion, reply->errorString());
                reply->deleteLater();
                if (callback) callback(false, {}, err);
                return;
            }

            const QByteArray payload = reply->readAll();
            reply->deleteLater();

            if (payload.size() < 4 || payload[0] != 'P' || payload[1] != 'K') {
                if (callback) callback(false, {}, "Downloaded installer artifact is not a valid JAR/ZIP archive.");
                return;
            }
            if (!expectedSha1.isEmpty()) {
                const QString actualSha = QString::fromLatin1(
                    QCryptographicHash::hash(payload, QCryptographicHash::Sha1).toHex()).toLower();
                if (actualSha != expectedSha1) {
                    if (callback) {
                        callback(false, {},
                                 QString("SHA-1 mismatch for %1 installer JAR (expected %2, got %3).")
                                     .arg(loaderName(loader), expectedSha1.left(12), actualSha.left(12)));
                    }
                    return;
                }
            }

            saveRawAtomically(jarPath, payload);
            extractAndFinish();
        });
    });
}

} // namespace hiko
