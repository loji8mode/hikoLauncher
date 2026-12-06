#include "InstalledContentService.h"
#include "ContentArchiveReader.h"
#include "ContentMetadataParser.h"
#include "MinecraftLauncherService.h"
#include "ProfileRepository.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QRunnable>
#include <QSqlError>
#include <QSqlQuery>
#include <QThreadPool>

#include <algorithm>

namespace hiko {

namespace {

QString nowIsoUtc() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

QString cacheKey(int contentType, const QString& relativePath) {
    return QString::number(contentType) + "|" + relativePath;
}

bool computeFileShaHashes(const QString& filePath, QString* sha1Out, QString* sha512Out) {
    QFile f(filePath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash h1(QCryptographicHash::Sha1);
    QCryptographicHash h512(QCryptographicHash::Sha512);
    char buf[65536];
    while (!f.atEnd()) {
        const qint64 n = f.read(buf, sizeof(buf));
        if (n < 0) return false;
        if (n > 0) {
            h1.addData(QByteArrayView(buf, n));
            h512.addData(QByteArrayView(buf, n));
        }
    }
    if (sha1Out) *sha1Out = QString::fromLatin1(h1.result().toHex());
    if (sha512Out) *sha512Out = QString::fromLatin1(h512.result().toHex());
    return true;
}

constexpr int kMetadataCacheParserVersion = 3; // v3 adds rich Fabric/Forge/NeoForge LocalModEnvironmentMetadata

QByteArray serializeItemMetadata(const InstalledContentItem& item) {
    QJsonObject o;
    o["parserVersion"] = kMetadataCacheParserVersion;
    o["modId"] = item.modId;
    o["additionalModIds"] = QJsonArray::fromStringList(item.additionalModIds);
    QJsonObject provVers;
    for (auto it = item.providedModVersions.constBegin(); it != item.providedModVersions.constEnd(); ++it) {
        provVers.insert(it.key(), it.value());
    }
    o["providedModVersions"] = provVers;
    o["displayName"] = item.displayName;
    o["version"] = item.version;
    o["authors"] = QJsonArray::fromStringList(item.authors);
    o["description"] = item.description;
    o["homepageUrl"] = item.homepageUrl;
    o["license"] = item.license;
    o["detectedLoader"] = item.detectedLoader;
    o["isLibraryOnly"] = item.isLibraryOnly;
    o["hasMetadata"] = item.hasMetadata;
    o["metadataSource"] = item.metadataSource;
    o["side"] = static_cast<int>(item.side);
    o["declaredMcVersionRange"] = item.declaredMcVersionRange;
    o["declaredLoaderRange"] = item.declaredLoaderRange;
    o["packFormat"] = item.packFormat;
    o["supportedFormatMin"] = item.supportedFormatMin;
    o["supportedFormatMax"] = item.supportedFormatMax;
    o["packFormatSummary"] = item.packFormatSummary;
    o["iconEntryPath"] = item.iconEntryPath;
    o["iconColor"] = item.iconColor;

    QJsonArray depsArr;
    for (const auto& d : item.dependencies) {
        QJsonObject dobj;
        dobj["modId"] = d.modId;
        dobj["versionRange"] = d.versionRange;
        dobj["required"] = d.required;
        dobj["side"] = static_cast<int>(d.side);
        dobj["isPlatformConstraint"] = d.isPlatformConstraint;
        depsArr.push_back(dobj);
    }
    o["dependencies"] = depsArr;

    QJsonObject envObj;
    envObj["hasExplicitFabricEnvironment"] = item.envMeta.hasExplicitFabricEnvironment;
    envObj["fabricEnvironmentRaw"] = item.envMeta.fabricEnvironmentRaw;
    envObj["hasMainEntrypoint"] = item.envMeta.hasMainEntrypoint;
    envObj["hasServerEntrypoint"] = item.envMeta.hasServerEntrypoint;
    envObj["hasClientEntrypoint"] = item.envMeta.hasClientEntrypoint;
    envObj["hasClientOnlyMixinConfig"] = item.envMeta.hasClientOnlyMixinConfig;
    envObj["hasCommonOrServerMixinConfig"] = item.envMeta.hasCommonOrServerMixinConfig;
    envObj["mixinEnvironments"] = QJsonArray::fromStringList(item.envMeta.mixinEnvironments);
    envObj["hasTomlClientSideOnlyFlag"] = item.envMeta.hasTomlClientSideOnlyFlag;
    envObj["tomlDisplayTest"] = item.envMeta.tomlDisplayTest;
    envObj["hasClientSideRequiredDeps"] = item.envMeta.hasClientSideRequiredDeps;
    envObj["hasServerSideRequiredDeps"] = item.envMeta.hasServerSideRequiredDeps;
    envObj["embeddedModIds"] = QJsonArray::fromStringList(item.envMeta.embeddedModIds);
    envObj["providedAliasIds"] = QJsonArray::fromStringList(item.envMeta.providedAliasIds);
    QJsonObject brkObj;
    for (auto it = item.envMeta.breaksConstraints.constBegin(); it != item.envMeta.breaksConstraints.constEnd(); ++it) {
        brkObj.insert(it.key(), it.value());
    }
    envObj["breaksConstraints"] = brkObj;
    QJsonObject cnfObj;
    for (auto it = item.envMeta.conflictsConstraints.constBegin(); it != item.envMeta.conflictsConstraints.constEnd(); ++it) {
        cnfObj.insert(it.key(), it.value());
    }
    envObj["conflictsConstraints"] = cnfObj;
    o["envMeta"] = envObj;
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

bool deserializeItemMetadata(const QString& jsonStr, InstalledContentItem& item) {
    const auto doc = QJsonDocument::fromJson(jsonStr.toUtf8());
    if (!doc.isObject()) return false;
    const auto o = doc.object();
    // Invalidate pre-v0.3.3 cached mod metadata so nested Jar-in-Jar IDs and provided versions are parsed cleanly
    if (item.type == LocalContentType::Mod && o.value("parserVersion").toInt(1) < kMetadataCacheParserVersion) {
        return false;
    }
    item.modId = o.value("modId").toString();
    item.additionalModIds.clear();
    for (const auto& v : o.value("additionalModIds").toArray()) item.additionalModIds << v.toString();
    item.providedModVersions.clear();
    const auto pvObj = o.value("providedModVersions").toObject();
    for (auto it = pvObj.constBegin(); it != pvObj.constEnd(); ++it) {
        item.providedModVersions.insert(it.key(), it.value().toString());
    }
    item.displayName = o.value("displayName").toString();
    item.version = o.value("version").toString();
    item.authors.clear();
    for (const auto& v : o.value("authors").toArray()) item.authors << v.toString();
    item.description = o.value("description").toString();
    item.homepageUrl = o.value("homepageUrl").toString();
    item.license = o.value("license").toString();
    item.detectedLoader = o.value("detectedLoader").toString();
    item.isLibraryOnly = o.value("isLibraryOnly").toBool();
    item.hasMetadata = o.value("hasMetadata").toBool();
    item.metadataSource = o.value("metadataSource").toString();
    item.side = static_cast<ModSide>(o.value("side").toInt(static_cast<int>(ModSide::Unknown)));
    item.declaredMcVersionRange = o.value("declaredMcVersionRange").toString();
    item.declaredLoaderRange = o.value("declaredLoaderRange").toString();
    item.packFormat = o.value("packFormat").toInt(-1);
    item.supportedFormatMin = o.value("supportedFormatMin").toInt(-1);
    item.supportedFormatMax = o.value("supportedFormatMax").toInt(-1);
    item.packFormatSummary = o.value("packFormatSummary").toString();
    item.iconEntryPath = o.value("iconEntryPath").toString();
    item.iconColor = o.value("iconColor").toString();
    item.dependencies.clear();
    for (const auto& v : o.value("dependencies").toArray()) {
        const auto dobj = v.toObject();
        DeclaredDependency d;
        d.modId = dobj.value("modId").toString();
        d.versionRange = dobj.value("versionRange").toString();
        d.required = dobj.value("required").toBool(true);
        d.side = static_cast<ModSide>(dobj.value("side").toInt(static_cast<int>(ModSide::Both)));
        d.isPlatformConstraint = dobj.value("isPlatformConstraint").toBool(false);
        item.dependencies.push_back(d);
    }
    item.envMeta = {};
    if (o.contains("envMeta") && o.value("envMeta").isObject()) {
        const auto eo = o.value("envMeta").toObject();
        item.envMeta.hasExplicitFabricEnvironment = eo.value("hasExplicitFabricEnvironment").toBool(false);
        item.envMeta.fabricEnvironmentRaw = eo.value("fabricEnvironmentRaw").toString();
        item.envMeta.hasMainEntrypoint = eo.value("hasMainEntrypoint").toBool(false);
        item.envMeta.hasServerEntrypoint = eo.value("hasServerEntrypoint").toBool(false);
        item.envMeta.hasClientEntrypoint = eo.value("hasClientEntrypoint").toBool(false);
        item.envMeta.hasClientOnlyMixinConfig = eo.value("hasClientOnlyMixinConfig").toBool(false);
        item.envMeta.hasCommonOrServerMixinConfig = eo.value("hasCommonOrServerMixinConfig").toBool(false);
        for (const auto& v : eo.value("mixinEnvironments").toArray()) item.envMeta.mixinEnvironments << v.toString();
        item.envMeta.hasTomlClientSideOnlyFlag = eo.value("hasTomlClientSideOnlyFlag").toBool(false);
        item.envMeta.tomlDisplayTest = eo.value("tomlDisplayTest").toString();
        item.envMeta.hasClientSideRequiredDeps = eo.value("hasClientSideRequiredDeps").toBool(false);
        item.envMeta.hasServerSideRequiredDeps = eo.value("hasServerSideRequiredDeps").toBool(false);
        for (const auto& v : eo.value("embeddedModIds").toArray()) item.envMeta.embeddedModIds << v.toString();
        for (const auto& v : eo.value("providedAliasIds").toArray()) item.envMeta.providedAliasIds << v.toString();
        const auto bo = eo.value("breaksConstraints").toObject();
        for (auto it = bo.constBegin(); it != bo.constEnd(); ++it) {
            item.envMeta.breaksConstraints.insert(it.key(), it.value().toString());
        }
        const auto co = eo.value("conflictsConstraints").toObject();
        for (auto it = co.constBegin(); it != co.constEnd(); ++it) {
            item.envMeta.conflictsConstraints.insert(it.key(), it.value().toString());
        }
    }
    return true;
}

bool atomicCopyFile(const QString& srcPath, const QString& dstPath, QString* errorOut) {
    const QFileInfo srcInfo(srcPath);
    if (!srcInfo.exists() || !srcInfo.isFile() || srcInfo.isSymLink()) {
        if (errorOut) *errorOut = "Source file is missing, invalid, or a symbolic link.";
        return false;
    }
    const QString tmp = dstPath + ".hiko-tmp";
    if (QFile::exists(tmp)) QFile::remove(tmp);
    if (!QFile::copy(srcPath, tmp)) {
        if (errorOut) *errorOut = "Failed to copy file: " + srcInfo.fileName();
        return false;
    }
    if (QFile::exists(dstPath) && !QFile::remove(dstPath)) {
        QFile::remove(tmp);
        if (errorOut) *errorOut = "Failed to replace existing file: " + QFileInfo(dstPath).fileName();
        return false;
    }
    if (!QFile::rename(tmp, dstPath)) {
        QFile::remove(tmp);
        if (errorOut) *errorOut = "Failed to finalize copied file: " + QFileInfo(dstPath).fileName();
        return false;
    }
    return true;
}

QString gameTypeToString(int gt, bool hardcore) {
    if (hardcore) return "Hardcore";
    switch (gt) {
        case 0: return "Survival";
        case 1: return "Creative";
        case 2: return "Adventure";
        case 3: return "Spectator";
        default: return "Unknown";
    }
}

qint64 directorySizeBounded(const QString& dirPath, int maxEntries = 25000) {
    int visited = 0;
    std::function<qint64(const QString&)> walk = [&](const QString& p) -> qint64 {
        QDir d(p);
        if (!d.exists()) return 0;
        qint64 total = 0;
        const auto entries = d.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const auto& fi : entries) {
            if (++visited > maxEntries) break;
            if (fi.isSymLink()) continue;
            if (fi.isDir()) total += walk(fi.absoluteFilePath());
            else if (fi.isFile()) total += fi.size();
        }
        return total;
    };
    return walk(dirPath);
}

QString pickNonCollidingFolderName(const QString& parentDir, const QString& desiredBase) {
    QString base = desiredBase.trimmed();
    if (base.isEmpty() || !DataPaths::isSafeSingleFileName(base)) {
        base = "World";
    }
    if (!QFileInfo::exists(parentDir + "/" + base)) return base;
    for (int i = 2; i < 1000; ++i) {
        const QString cand = QString("%1 (%2)").arg(base).arg(i);
        if (!QFileInfo::exists(parentDir + "/" + cand)) return cand;
    }
    return base + "-" + QString::number(QDateTime::currentMSecsSinceEpoch());
}

CompatState toLegacyCompatState(LocalCompatStatus st) {
    switch (st) {
        case LocalCompatStatus::Compatible: return CompatState::Compatible;
        case LocalCompatStatus::MissingDependency:
        case LocalCompatStatus::DisabledDependency: return CompatState::MissingDependency;
        case LocalCompatStatus::Incompatible:
        case LocalCompatStatus::DuplicateModId: return CompatState::PotentialIncompatibility;
        case LocalCompatStatus::UnknownCompatibility: return CompatState::UnknownCompatibility;
    }
    return CompatState::UnknownCompatibility;
}

class ContentScanRunnable : public QRunnable {
public:
    using Callback = std::function<void(ProfileContentSnapshot)>;
    ContentScanRunnable(GameProfile profile,
                        QString iconCacheDir,
                        QHash<QString, QPair<qint64, qint64>> sizeMtimeDummy,
                        std::function<ProfileContentSnapshot()> workFn,
                        Callback doneFn)
        : m_workFn(std::move(workFn)), m_doneFn(std::move(doneFn)) {
        Q_UNUSED(profile);
        Q_UNUSED(iconCacheDir);
        Q_UNUSED(sizeMtimeDummy);
        setAutoDelete(true);
    }

    void run() override {
        auto snap = m_workFn();
        if (m_doneFn) m_doneFn(std::move(snap));
    }

private:
    std::function<ProfileContentSnapshot()> m_workFn;
    Callback m_doneFn;
};

} // namespace

InstalledContentService::InstalledContentService(Database* db,
                                                 const DataPaths* paths,
                                                 ProfileRepository* profileRepo,
                                                 MinecraftLauncherService* launcherService,
                                                 QObject* parent)
    : QObject(parent),
      m_db(db),
      m_paths(paths),
      m_profileRepo(profileRepo),
      m_launcherService(launcherService),
      m_alive(std::make_shared<std::atomic_bool>(true)) {
    m_debounceTimer.setSingleShot(true);
    m_debounceTimer.setInterval(250);

    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString& dirPath) {
        const QString clean = QDir::cleanPath(dirPath);
        const QString pid = m_watchedDirToProfile.value(clean);
        if (!pid.isEmpty()) {
            scheduleDebouncedRescan(pid);
        }
    });

    connect(&m_debounceTimer, &QTimer::timeout, this, [this]() {
        const auto pending = m_pendingRescanProfiles;
        m_pendingRescanProfiles.clear();
        for (const QString& pid : pending) {
            refreshProfileAsync(pid);
        }
    });
}

InstalledContentService::~InstalledContentService() {
    m_alive->store(false);
    m_debounceTimer.stop();
}

ProfileContentSnapshot InstalledContentService::snapshot(const QString& profileId) const {
    return m_snapshots.value(profileId);
}

bool InstalledContentService::hasSnapshot(const QString& profileId) const {
    return m_snapshots.contains(profileId) && m_snapshots.value(profileId).loaded;
}

void InstalledContentService::watchProfile(const QString& profileId) {
    if (profileId.isEmpty()) return;
    const bool inserted = !m_watchedProfiles.contains(profileId);
    m_watchedProfiles.insert(profileId);
    if (inserted) {
        rebuildDirectoryWatches();
    }
    if (!hasSnapshot(profileId)) {
        refreshProfileAsync(profileId);
    }
}

void InstalledContentService::unwatchProfile(const QString& profileId) {
    if (m_watchedProfiles.remove(profileId)) {
        rebuildDirectoryWatches();
    }
}

void InstalledContentService::syncWatchedProfiles(const QStringList& profileIds) {
    QSet<QString> next;
    for (const QString& id : profileIds) {
        if (!id.isEmpty()) next.insert(id);
    }
    if (next != m_watchedProfiles) {
        m_watchedProfiles = next;
        rebuildDirectoryWatches();
    }
    for (const QString& id : m_watchedProfiles) {
        if (!hasSnapshot(id)) refreshProfileAsync(id);
    }
}

void InstalledContentService::rebuildDirectoryWatches() {
    const QStringList existing = m_watcher.directories();
    if (!existing.isEmpty()) {
        m_watcher.removePaths(existing);
    }
    m_watchedDirToProfile.clear();

    for (const QString& pid : m_watchedProfiles) {
        const QString gameDir = resolveProfileGameDir(pid);
        if (gameDir.isEmpty()) continue;

        auto addWatch = [&](const QString& path) {
            const QString clean = QDir::cleanPath(path);
            if (QFileInfo::exists(clean) && QFileInfo(clean).isDir() && !QFileInfo(clean).isSymLink()) {
                m_watchedDirToProfile.insert(clean, pid);
                m_watcher.addPath(clean);
            }
        };

        addWatch(gameDir);
        addWatch(gameDir + "/mods");
        addWatch(gameDir + "/resourcepacks");
        addWatch(gameDir + "/shaderpacks");
        addWatch(gameDir + "/texturepacks");
        addWatch(gameDir + "/saves");

        // Also watch existing worlds' datapacks directories
        QDir savesDir(gameDir + "/saves");
        if (savesDir.exists()) {
            const auto worlds = savesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const auto& wfi : worlds) {
                if (wfi.isSymLink()) continue;
                addWatch(wfi.absoluteFilePath());
                addWatch(wfi.absoluteFilePath() + "/datapacks");
            }
        }
    }
}

void InstalledContentService::scheduleDebouncedRescan(const QString& profileId) {
    if (profileId.isEmpty()) return;
    m_pendingRescanProfiles.insert(profileId);
    m_debounceTimer.start();
}

QString InstalledContentService::resolveProfileGameDir(const QString& profileId) const {
    if (m_profileRepo) {
        if (const auto* p = m_profileRepo->findById(profileId)) {
            if (!p->gameDir.isEmpty()) return p->gameDir;
        }
    }
    if (m_paths && DataPaths::isValidProfileId(profileId)) {
        return m_paths->profileGameDir(profileId);
    }
    return {};
}

QString InstalledContentService::contentDirectoryPath(const QString& profileId,
                                                      LocalContentType type,
                                                      const QString& worldFolder) const {
    const QString gameDir = resolveProfileGameDir(profileId);
    if (gameDir.isEmpty()) return {};
    if (type == LocalContentType::DataPack) {
        if (worldFolder.isEmpty() || !DataPaths::isSafeSingleFileName(worldFolder)) return {};
        return gameDir + "/saves/" + worldFolder + "/datapacks";
    }
    return gameDir + "/" + localContentSubdir(type);
}

bool InstalledContentService::isProfileLockedForModification(const QString& profileId, QString* reasonOut) const {
    if (!m_testLockedProfileId.isEmpty() && m_testLockedProfileId == profileId) {
        if (reasonOut) {
            *reasonOut = "This profile is currently running Minecraft. Close the game before modifying installed mods, packs, or worlds.";
        }
        return true;
    }
    if (m_launcherService && m_launcherService->isRunningGame() &&
        m_launcherService->activeProfileId() == profileId) {
        if (reasonOut) {
            *reasonOut = "This profile is currently running Minecraft. Close the game before modifying installed mods, packs, or worlds.";
        }
        return true;
    }
    return false;
}

QHash<QString, InstalledContentService::CacheRecord> InstalledContentService::loadCacheForProfile(const QString& profileId) const {
    QHash<QString, CacheRecord> map;
    if (!m_db || !m_db->isOpen() || profileId.isEmpty()) return map;

    QSqlQuery q(m_db->connection());
    q.prepare("SELECT content_type, relative_path, file_size, mtime_ms, sha1, sha512, "
              "metadata_json, icon_cache_path, provider_id, project_id, version_id, source_url "
              "FROM content_metadata_cache WHERE profile_id = ?");
    q.addBindValue(profileId);
    if (!q.exec()) return map;

    while (q.next()) {
        CacheRecord r;
        r.contentType = q.value(0).toInt();
        r.relativePath = q.value(1).toString();
        r.fileSize = q.value(2).toLongLong();
        r.mtimeMs = q.value(3).toLongLong();
        r.sha1 = q.value(4).toString();
        r.sha512 = q.value(5).toString();
        r.metadataJson = q.value(6).toString();
        r.iconCachePath = q.value(7).toString();
        r.providerId = q.value(8).toString();
        r.projectId = q.value(9).toString();
        r.versionId = q.value(10).toString();
        r.sourceUrl = q.value(11).toString();
        map.insert(cacheKey(r.contentType, r.relativePath), r);
    }
    return map;
}

void InstalledContentService::saveCacheForProfile(const QString& profileId, const ProfileContentSnapshot& snap) {
    if (!m_db || !m_db->isOpen() || profileId.isEmpty()) return;

    QVector<const InstalledContentItem*> allItems;
    for (const auto& m : snap.mods) allItems.push_back(&m);
    for (const auto& rp : snap.resourcePacks) allItems.push_back(&rp);
    for (const auto& sp : snap.shaderPacks) allItems.push_back(&sp);
    for (const auto& tp : snap.texturePacks) allItems.push_back(&tp);
    for (const auto& w : snap.worlds) {
        for (const auto& dp : w.dataPacks) allItems.push_back(&dp);
    }

    if (!m_db->beginTransaction()) return;

    QSqlQuery del(m_db->connection());
    del.prepare("DELETE FROM content_metadata_cache WHERE profile_id = ?");
    del.addBindValue(profileId);
    if (!del.exec()) {
        m_db->rollbackTransaction();
        return;
    }

    const QString ts = nowIsoUtc();
    QSqlQuery ins(m_db->connection());
    ins.prepare("INSERT INTO content_metadata_cache ("
                "profile_id, content_type, relative_path, file_size, mtime_ms, sha1, sha512, "
                "metadata_json, icon_cache_path, provider_id, project_id, version_id, source_url, updated_at"
                ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");

    auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
    for (const auto* it : allItems) {
        ins.addBindValue(nonNull(profileId));
        ins.addBindValue(static_cast<int>(it->type));
        ins.addBindValue(nonNull(it->relativePath));
        ins.addBindValue(it->fileSizeBytes);
        ins.addBindValue(it->mtimeMs);
        ins.addBindValue(nonNull(it->sha1));
        ins.addBindValue(nonNull(it->sha512));
        ins.addBindValue(QString::fromUtf8(serializeItemMetadata(*it)));
        ins.addBindValue(nonNull(it->iconCachePath));
        ins.addBindValue(nonNull(it->providerId));
        ins.addBindValue(nonNull(it->projectId));
        ins.addBindValue(nonNull(it->versionId));
        ins.addBindValue(nonNull(it->sourceUrl));
        ins.addBindValue(ts);
        if (!ins.exec()) {
            m_db->rollbackTransaction();
            return;
        }
    }

    if (!m_db->commitTransaction()) {
        m_db->rollbackTransaction();
    }
}

void InstalledContentService::updateCachePathRename(const QString& profileId,
                                                    LocalContentType type,
                                                    const QString& oldRelPath,
                                                    const QString& newRelPath) {
    if (!m_db || !m_db->isOpen()) return;
    QSqlQuery q(m_db->connection());
    q.prepare("UPDATE content_metadata_cache SET relative_path = ?, updated_at = ? "
              "WHERE profile_id = ? AND content_type = ? AND relative_path = ?");
    q.addBindValue(newRelPath);
    q.addBindValue(nowIsoUtc());
    q.addBindValue(profileId);
    q.addBindValue(static_cast<int>(type));
    q.addBindValue(oldRelPath);
    q.exec();
}

ProfileContentSnapshot InstalledContentService::scanProfileOnWorker(const GameProfile& profile,
                                                                    const QString& iconCacheDir,
                                                                    const QHash<QString, CacheRecord>& cacheMap,
                                                                    bool computeHashes) {
    QElapsedTimer timer;
    timer.start();

    ProfileContentSnapshot snap;
    snap.profileId = profile.id;
    snap.scannedAtMs = QDateTime::currentMSecsSinceEpoch();
    snap.loaded = true;

    const QString gameDir = profile.gameDir;
    if (gameDir.isEmpty() || !QDir(gameDir).exists()) {
        snap.scanDurationMs = timer.elapsed();
        return snap;
    }

    auto tryReuseCache = [&](LocalContentType type,
                             const QFileInfo& fi,
                             const QString& relPath,
                             const QString& worldFolder,
                             InstalledContentItem& outItem) -> bool {
        if (fi.isDir()) return false; // Always re-inspect directory contents/pack.mcmeta directly
        const auto it = cacheMap.constFind(cacheKey(static_cast<int>(type), relPath));
        if (it == cacheMap.constEnd()) return false;
        const CacheRecord& rec = it.value();
        if (rec.fileSize != fi.size() || rec.mtimeMs != fi.lastModified().toMSecsSinceEpoch()) return false;
        if (!rec.iconCachePath.isEmpty() && !QFileInfo::exists(rec.iconCachePath)) return false;

        outItem = InstalledContentItem{};
        outItem.profileId = profile.id;
        outItem.type = type;
        outItem.worldFolder = worldFolder;
        outItem.fileName = fi.fileName();
        outItem.relativePath = relPath;
        outItem.id = relPath;
        outItem.absolutePath = fi.absoluteFilePath();
        outItem.isDirectory = false;
        outItem.enabled = !outItem.fileName.endsWith(".disabled", Qt::CaseInsensitive);
        outItem.supportsEnableToggle = (type == LocalContentType::Mod) &&
                                       (outItem.fileName.endsWith(".jar", Qt::CaseInsensitive) ||
                                        outItem.fileName.endsWith(".jar.disabled", Qt::CaseInsensitive));
        outItem.fileSizeBytes = rec.fileSize;
        outItem.mtimeMs = rec.mtimeMs;
        outItem.sizeText = ContentMetadataParser::formatByteSize(rec.fileSize);
        outItem.lastModifiedText = fi.lastModified().toString("yyyy-MM-dd HH:mm");
        outItem.iconCachePath = rec.iconCachePath;
        outItem.sha1 = rec.sha1;
        outItem.sha512 = rec.sha512;
        outItem.providerId = rec.providerId;
        outItem.projectId = rec.projectId;
        outItem.versionId = rec.versionId;
        outItem.sourceUrl = rec.sourceUrl;
        outItem.sourceLabel = rec.providerId.isEmpty() ? QStringLiteral("Local file") : rec.providerId;
        if (!deserializeItemMetadata(rec.metadataJson, outItem)) return false;
        if (computeHashes && (outItem.sha1.isEmpty() || outItem.sha512.isEmpty())) {
            computeFileShaHashes(fi.absoluteFilePath(), &outItem.sha1, &outItem.sha512);
        }
        return true;
    };

    // 1. Mods (mods/)
    {
        QDir dir(gameDir + "/mods");
        if (dir.exists()) {
            const auto entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            snap.mods.reserve(entries.size());
            for (const auto& fi : entries) {
                if (fi.isSymLink()) continue;
                const QString fname = fi.fileName();
                if (!fname.endsWith(".jar", Qt::CaseInsensitive) &&
                    !fname.endsWith(".jar.disabled", Qt::CaseInsensitive)) {
                    continue;
                }
                const QString rel = "mods/" + fname;
                InstalledContentItem item;
                if (!tryReuseCache(LocalContentType::Mod, fi, rel, QString(), item)) {
                    item = ContentMetadataParser::parseModFile(profile.id, gameDir, fi.absoluteFilePath(), iconCacheDir);
                    if (computeHashes) {
                        computeFileShaHashes(fi.absoluteFilePath(), &item.sha1, &item.sha512);
                    }
                }
                snap.mods.push_back(std::move(item));
            }
        }
        ContentMetadataParser::analyzeModsCompatibility(profile, snap.mods);
    }

    // 2. Resource Packs (resourcepacks/)
    {
        QDir dir(gameDir + "/resourcepacks");
        if (dir.exists()) {
            const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (const auto& fi : entries) {
                if (fi.isSymLink()) continue;
                if (fi.isFile() && !fi.fileName().endsWith(".zip", Qt::CaseInsensitive)) continue;
                const QString rel = "resourcepacks/" + fi.fileName();
                InstalledContentItem item;
                if (!tryReuseCache(LocalContentType::ResourcePack, fi, rel, QString(), item)) {
                    item = ContentMetadataParser::parsePackItem(profile.id, gameDir, LocalContentType::ResourcePack,
                                                                fi.absoluteFilePath(), QString(), iconCacheDir);
                    if (computeHashes && fi.isFile()) {
                        computeFileShaHashes(fi.absoluteFilePath(), &item.sha1, &item.sha512);
                    }
                }
                ContentMetadataParser::analyzePackCompatibility(profile, item);
                snap.resourcePacks.push_back(std::move(item));
            }
        }
    }

    // 3. Shader Packs (shaderpacks/)
    {
        QDir dir(gameDir + "/shaderpacks");
        if (dir.exists()) {
            const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (const auto& fi : entries) {
                if (fi.isSymLink()) continue;
                if (fi.isFile() && !fi.fileName().endsWith(".zip", Qt::CaseInsensitive)) continue;
                const QString rel = "shaderpacks/" + fi.fileName();
                InstalledContentItem item;
                if (!tryReuseCache(LocalContentType::ShaderPack, fi, rel, QString(), item)) {
                    item = ContentMetadataParser::parseShaderPackItem(profile.id, gameDir, fi.absoluteFilePath());
                    if (computeHashes && fi.isFile()) {
                        computeFileShaHashes(fi.absoluteFilePath(), &item.sha1, &item.sha512);
                    }
                }
                ContentMetadataParser::analyzePackCompatibility(profile, item);
                snap.shaderPacks.push_back(std::move(item));
            }
        }
    }

    // 4. Legacy Texture Packs (texturepacks/)
    {
        QDir dir(gameDir + "/texturepacks");
        if (dir.exists()) {
            const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (const auto& fi : entries) {
                if (fi.isSymLink()) continue;
                if (fi.isFile() && !fi.fileName().endsWith(".zip", Qt::CaseInsensitive)) continue;
                const QString rel = "texturepacks/" + fi.fileName();
                InstalledContentItem item;
                if (!tryReuseCache(LocalContentType::TexturePack, fi, rel, QString(), item)) {
                    item = ContentMetadataParser::parsePackItem(profile.id, gameDir, LocalContentType::TexturePack,
                                                                fi.absoluteFilePath(), QString(), iconCacheDir);
                }
                ContentMetadataParser::analyzePackCompatibility(profile, item);
                snap.texturePacks.push_back(std::move(item));
            }
        }
    }

    // 5. Worlds (saves/) and World-Specific Data Packs (<world>/datapacks/)
    {
        QDir savesDir(gameDir + "/saves");
        if (savesDir.exists()) {
            const auto entries = savesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (const auto& wfi : entries) {
                if (wfi.isSymLink()) continue;
                InstalledWorldItem w;
                w.profileId = profile.id;
                w.folderName = wfi.fileName();
                w.relativePath = "saves/" + w.folderName;
                w.id = w.relativePath;
                w.absolutePath = wfi.absoluteFilePath();
                w.displayName = w.folderName;

                const QString levelDatPath = w.absolutePath + "/level.dat";
                const auto ldat = ContentArchiveReader::parseLevelDatFile(levelDatPath);
                w.hasValidLevelDat = ldat.valid;
                if (ldat.valid) {
                    if (!ldat.levelName.trimmed().isEmpty()) {
                        w.displayName = ContentMetadataParser::stripMinecraftFormattingCodes(ldat.levelName);
                    }
                    w.mcVersionName = ldat.versionName;
                    w.dataVersion = ldat.dataVersion;
                    w.hardcore = ldat.hardcore;
                    w.gameMode = gameTypeToString(ldat.gameType, ldat.hardcore);
                    if (ldat.hasSeed) w.seedText = QString::number(ldat.seed);
                    w.lastPlayedMs = ldat.lastPlayedMs;
                    w.lastPlayedText = (ldat.lastPlayedMs > 0)
                        ? QDateTime::fromMSecsSinceEpoch(ldat.lastPlayedMs).toString("yyyy-MM-dd HH:mm")
                        : wfi.lastModified().toString("yyyy-MM-dd HH:mm");
                    w.nbtEnabledDataPacks = ldat.enabledDataPacks;
                    w.nbtDisabledDataPacks = ldat.disabledDataPacks;
                } else {
                    w.gameMode = "Unknown";
                    w.lastPlayedMs = wfi.lastModified().toMSecsSinceEpoch();
                    w.lastPlayedText = wfi.lastModified().toString("yyyy-MM-dd HH:mm");
                }

                const QString iconFile = w.absolutePath + "/icon.png";
                if (QFileInfo::exists(iconFile) && !QFileInfo(iconFile).isSymLink()) {
                    w.iconPath = iconFile;
                }

                w.sizeBytes = directorySizeBounded(w.absolutePath);
                w.sizeText = ContentMetadataParser::formatByteSize(w.sizeBytes);

                if (!w.hasValidLevelDat) {
                    w.compatibilityNote = "Missing or unreadable level.dat";
                } else if (w.mcVersionName.isEmpty()) {
                    w.compatibilityNote = QString("DataVersion %1 (MC version unknown)").arg(w.dataVersion);
                } else if (w.mcVersionName == profile.mcVersion) {
                    w.compatibilityNote = QString("Matches profile (%1)").arg(profile.mcVersion);
                } else {
                    w.versionMismatchWarning = true;
                    const int cmp = ContentMetadataParser::compareVersions(w.mcVersionName, profile.mcVersion);
                    if (cmp > 0) {
                        w.compatibilityNote = QString("Created on newer MC %1 (downgrade risk on %2)")
                                                  .arg(w.mcVersionName, profile.mcVersion);
                    } else {
                        w.compatibilityNote = QString("Created on MC %1 (Minecraft may upgrade on %2)")
                                                  .arg(w.mcVersionName, profile.mcVersion);
                    }
                }

                // Scan world-specific datapacks (<world>/datapacks/)
                QDir dpDir(w.absolutePath + "/datapacks");
                if (dpDir.exists()) {
                    const auto dpEntries = dpDir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
                    for (const auto& dfi : dpEntries) {
                        if (dfi.isSymLink()) continue;
                        if (dfi.isFile() && !dfi.fileName().endsWith(".zip", Qt::CaseInsensitive)) continue;
                        const QString rel = "saves/" + w.folderName + "/datapacks/" + dfi.fileName();
                        InstalledContentItem dp;
                        if (!tryReuseCache(LocalContentType::DataPack, dfi, rel, w.folderName, dp)) {
                            dp = ContentMetadataParser::parsePackItem(profile.id, gameDir, LocalContentType::DataPack,
                                                                      dfi.absoluteFilePath(), w.folderName, iconCacheDir);
                            if (computeHashes && dfi.isFile()) {
                                computeFileShaHashes(dfi.absoluteFilePath(), &dp.sha1, &dp.sha512);
                            }
                        }
                        ContentMetadataParser::analyzePackCompatibility(profile, dp);
                        w.dataPacks.push_back(std::move(dp));
                    }
                }

                snap.worlds.push_back(std::move(w));
            }
            // Sort worlds by lastPlayedMs descending (most recently played first)
            std::sort(snap.worlds.begin(), snap.worlds.end(),
                      [](const InstalledWorldItem& a, const InstalledWorldItem& b) {
                          if (a.lastPlayedMs != b.lastPlayedMs) return a.lastPlayedMs > b.lastPlayedMs;
                          return a.displayName.compare(b.displayName, Qt::CaseInsensitive) < 0;
                      });
        }
    }

    snap.scanDurationMs = timer.elapsed();
    return snap;
}

void InstalledContentService::syncProfileSummaryFields(const QString& profileId, const ProfileContentSnapshot& snap) {
    if (!m_profileRepo) return;
    auto* p = m_profileRepo->findById(profileId);
    if (!p) return;

    p->mods.clear();
    p->mods.reserve(snap.mods.size());
    for (const auto& m : snap.mods) {
        ModItem lm;
        lm.id = m.id;
        lm.name = m.displayName;
        lm.fileName = m.fileName;
        lm.version = m.version.isEmpty() ? "Unknown" : m.version;
        lm.latestVersion = lm.version;
        lm.author = m.authors.isEmpty() ? "Unknown" : m.authors.join(", ");
        lm.description = m.description;
        lm.source = m.sourceLabel;
        lm.enabled = m.enabled;
        lm.side = m.side;
        lm.compat = toLegacyCompatState(m.compatStatus);
        for (const auto& d : m.dependencies) {
            if (!d.isPlatformConstraint && d.required) lm.dependencies << d.modId;
        }
        if (!m.missingDepIds.isEmpty()) lm.missingDepName = m.missingDepIds.join(", ");
        else if (!m.disabledDepIds.isEmpty()) lm.missingDepName = m.disabledDepIds.join(", ") + " (disabled)";
        lm.sizeText = m.sizeText;
        lm.iconColor = m.iconColor;
        p->mods.push_back(std::move(lm));
    }

    auto convertPacks = [](const QVector<InstalledContentItem>& src, const QString& typeStr, QVector<PackItem>& dst) {
        dst.clear();
        dst.reserve(src.size());
        for (const auto& it : src) {
            PackItem pk;
            pk.id = it.id;
            pk.name = it.displayName;
            pk.version = it.version;
            pk.latestVersion = it.version;
            pk.author = it.authors.isEmpty() ? "Local" : it.authors.join(", ");
            pk.type = typeStr;
            pk.source = it.sourceLabel;
            pk.enabled = it.enabled;
            pk.compat = toLegacyCompatState(it.compatStatus);
            pk.sizeText = it.sizeText;
            pk.compatNote = it.compatSummary;
            dst.push_back(std::move(pk));
        }
    };

    convertPacks(snap.resourcePacks, "ResourcePack", p->resourcePacks);
    convertPacks(snap.shaderPacks, "ShaderPack", p->shaderPacks);
    convertPacks(snap.texturePacks, "TexturePack", p->texturePacks);

    p->dataPacks.clear();
    p->worlds.clear();
    p->worlds.reserve(snap.worlds.size());
    for (const auto& w : snap.worlds) {
        WorldItem lw;
        lw.id = w.id;
        lw.name = w.displayName;
        lw.folderName = w.folderName;
        lw.mcVersion = w.mcVersionName.isEmpty() ? "Unknown" : w.mcVersionName;
        lw.lastModified = w.lastPlayedText;
        lw.sizeText = w.sizeText;
        lw.gameMode = w.gameMode;
        lw.compatibilityNote = w.compatibilityNote;
        lw.seedPreview = w.seedText;
        p->worlds.push_back(std::move(lw));

        for (const auto& dp : w.dataPacks) {
            PackItem pk;
            pk.id = dp.id;
            pk.name = QString("%1 [%2]").arg(dp.displayName, w.displayName);
            pk.version = dp.version;
            pk.latestVersion = dp.version;
            pk.author = "Local";
            pk.type = "DataPack";
            pk.source = dp.sourceLabel;
            pk.enabled = dp.enabled;
            pk.compat = toLegacyCompatState(dp.compatStatus);
            pk.sizeText = dp.sizeText;
            pk.compatNote = dp.compatSummary;
            p->dataPacks.push_back(std::move(pk));
        }
    }
}

void InstalledContentService::refreshProfileAsync(const QString& profileId) {
    if (profileId.isEmpty() || !m_profileRepo) return;
    const auto* profPtr = m_profileRepo->findById(profileId);
    if (!profPtr) return;

    const GameProfile profileCopy = *profPtr;
    const QString iconCacheDir = m_paths ? m_paths->contentIconsCacheDir() : QString();
    const auto cacheMap = loadCacheForProfile(profileId);
    const quint64 gen = ++m_scanGenerations[profileId];
    auto alive = m_alive;

    emit profileScanStarted(profileId);

    auto* runnable = new ContentScanRunnable(
        profileCopy, iconCacheDir, {},
        [profileCopy, iconCacheDir, cacheMap]() {
            return scanProfileOnWorker(profileCopy, iconCacheDir, cacheMap, false);
        },
        [this, alive, profileId, gen](ProfileContentSnapshot snap) {
            if (!alive->load()) return;
            QMetaObject::invokeMethod(this, [this, alive, profileId, gen, snap = std::move(snap)]() mutable {
                if (!alive->load()) return;
                if (m_scanGenerations.value(profileId) != gen) return; // Superseded by newer scan
                m_snapshots.insert(profileId, snap);
                saveCacheForProfile(profileId, snap);
                syncProfileSummaryFields(profileId, snap);
                if (m_watchedProfiles.contains(profileId)) {
                    rebuildDirectoryWatches();
                }
                emit profileContentChanged(profileId);
            }, Qt::QueuedConnection);
        });
    QThreadPool::globalInstance()->start(runnable);
}

ProfileContentSnapshot InstalledContentService::refreshProfileSync(const QString& profileId, bool computeHashes) {
    if (profileId.isEmpty() || !m_profileRepo) return {};
    const auto* profPtr = m_profileRepo->findById(profileId);
    if (!profPtr) return {};

    const GameProfile profileCopy = *profPtr;
    const QString iconCacheDir = m_paths ? m_paths->contentIconsCacheDir() : QString();
    const auto cacheMap = loadCacheForProfile(profileId);
    ++m_scanGenerations[profileId];

    ProfileContentSnapshot snap = scanProfileOnWorker(profileCopy, iconCacheDir, cacheMap, computeHashes);
    m_snapshots.insert(profileId, snap);
    saveCacheForProfile(profileId, snap);
    syncProfileSummaryFields(profileId, snap);
    if (m_watchedProfiles.contains(profileId)) {
        rebuildDirectoryWatches();
    }
    emit profileContentChanged(profileId);
    return snap;
}

void InstalledContentService::computeHashesAsync(const QString& profileId) {
    if (!hasSnapshot(profileId)) return;
    const auto snap = m_snapshots.value(profileId);
    struct HashTarget { LocalContentType type; QString rel; QString abs; };
    QVector<HashTarget> targets;
    auto collect = [&](const QVector<InstalledContentItem>& list) {
        for (const auto& it : list) {
            if (!it.isDirectory && (it.sha1.isEmpty() || it.sha512.isEmpty())) {
                targets.push_back({it.type, it.relativePath, it.absolutePath});
            }
        }
    };
    collect(snap.mods);
    collect(snap.resourcePacks);
    collect(snap.shaderPacks);
    collect(snap.texturePacks);
    for (const auto& w : snap.worlds) collect(w.dataPacks);
    if (targets.isEmpty()) return;

    auto alive = m_alive;
    auto* task = QRunnable::create([this, alive, profileId, targets]() {
        struct HashRes { LocalContentType type; QString rel; QString sha1; QString sha512; };
        QVector<HashRes> results;
        results.reserve(targets.size());
        for (const auto& t : targets) {
            if (!alive->load()) return;
            QString s1, s512;
            if (computeFileShaHashes(t.abs, &s1, &s512)) {
                results.push_back({t.type, t.rel, s1, s512});
            }
        }
        if (!alive->load() || results.isEmpty()) return;
        QMetaObject::invokeMethod(this, [this, alive, profileId, results = std::move(results)]() {
            if (!alive->load() || !m_snapshots.contains(profileId)) return;
            auto& cur = m_snapshots[profileId];
            auto apply = [&](QVector<InstalledContentItem>& list, const HashRes& r) {
                for (auto& it : list) {
                    if (it.relativePath == r.rel) {
                        it.sha1 = r.sha1;
                        it.sha512 = r.sha512;
                        return;
                    }
                }
            };
            for (const auto& r : results) {
                if (r.type == LocalContentType::Mod) apply(cur.mods, r);
                else if (r.type == LocalContentType::ResourcePack) apply(cur.resourcePacks, r);
                else if (r.type == LocalContentType::ShaderPack) apply(cur.shaderPacks, r);
                else if (r.type == LocalContentType::TexturePack) apply(cur.texturePacks, r);
                else if (r.type == LocalContentType::DataPack) {
                    for (auto& w : cur.worlds) apply(w.dataPacks, r);
                }
            }
            saveCacheForProfile(profileId, cur);
        }, Qt::QueuedConnection);
    });
    task->setAutoDelete(true);
    QThreadPool::globalInstance()->start(task);
}

bool InstalledContentService::ensureItemHashes(const QString& profileId,
                                               LocalContentType type,
                                               const QString& relativePath,
                                               QString* sha1Out,
                                               QString* sha512Out) {
    if (!m_snapshots.contains(profileId)) return false;
    auto& snap = m_snapshots[profileId];
    InstalledContentItem* target = nullptr;
    auto findIn = [&](QVector<InstalledContentItem>& list) {
        for (auto& it : list) if (it.relativePath == relativePath) { target = &it; return; }
    };
    if (type == LocalContentType::Mod) findIn(snap.mods);
    else if (type == LocalContentType::ResourcePack) findIn(snap.resourcePacks);
    else if (type == LocalContentType::ShaderPack) findIn(snap.shaderPacks);
    else if (type == LocalContentType::TexturePack) findIn(snap.texturePacks);
    else if (type == LocalContentType::DataPack) {
        for (auto& w : snap.worlds) { findIn(w.dataPacks); if (target) break; }
    }
    if (!target || target->isDirectory) return false;
    if (target->sha1.isEmpty() || target->sha512.isEmpty()) {
        if (!computeFileShaHashes(target->absolutePath, &target->sha1, &target->sha512)) return false;
        saveCacheForProfile(profileId, snap);
    }
    if (sha1Out) *sha1Out = target->sha1;
    if (sha512Out) *sha512Out = target->sha512;
    return true;
}

// ================= Mod Enable / Disable =================

bool InstalledContentService::setModEnabled(const QString& profileId,
                                            const QString& relativePath,
                                            bool enable,
                                            QString* newRelativePathOut,
                                            QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return false;
    const QString modsDir = contentDirectoryPath(profileId, LocalContentType::Mod);
    if (modsDir.isEmpty()) {
        if (errorOut) *errorOut = "Invalid profile mods directory.";
        return false;
    }

    const QString gameDir = resolveProfileGameDir(profileId);
    const QString absPath = QDir::cleanPath(gameDir + "/" + relativePath);
    if (!DataPaths::isPathStrictlyInside(modsDir, absPath)) {
        if (errorOut) *errorOut = "Refused mod operation outside profile mods directory.";
        return false;
    }

    const QFileInfo fi(absPath);
    if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
        if (errorOut) *errorOut = "Mod file does not exist or is a symbolic link.";
        return false;
    }

    const QString oldName = fi.fileName();
    const bool currentlyEnabled = !oldName.endsWith(".disabled", Qt::CaseInsensitive);
    if (currentlyEnabled == enable) {
        if (newRelativePathOut) *newRelativePathOut = relativePath;
        return true;
    }

    QString newName;
    if (enable) {
        if (!oldName.endsWith(".jar.disabled", Qt::CaseInsensitive)) {
            if (errorOut) *errorOut = "File does not have a .jar.disabled suffix.";
            return false;
        }
        newName = oldName.chopped(9); // Strip ".disabled"
    } else {
        if (!oldName.endsWith(".jar", Qt::CaseInsensitive)) {
            if (errorOut) *errorOut = "Only .jar mod files can be disabled.";
            return false;
        }
        newName = oldName + ".disabled";
    }

    const QString newAbsPath = modsDir + "/" + newName;
    if (QFileInfo::exists(newAbsPath)) {
        if (errorOut) {
            *errorOut = QString("Cannot %1 '%2': '%3' already exists in mods/. Remove or rename the conflicting file first.")
                            .arg(enable ? "enable" : "disable", oldName, newName);
        }
        return false;
    }

    if (!QFile::rename(absPath, newAbsPath)) {
        if (errorOut) *errorOut = QString("Failed to rename '%1' to '%2'.").arg(oldName, newName);
        return false;
    }

    const QString newRel = "mods/" + newName;
    updateCachePathRename(profileId, LocalContentType::Mod, relativePath, newRel);
    if (newRelativePathOut) *newRelativePathOut = newRel;

    emit logMessage(LogSeverity::Info, "Content",
                    QString("%1 mod '%2' in profile [%3].").arg(enable ? "Enabled" : "Disabled", oldName, profileId.left(8)));
    refreshProfileSync(profileId, false);
    return true;
}

int InstalledContentService::setModsEnabledBulk(const QString& profileId,
                                                const QStringList& relativePaths,
                                                bool enable,
                                                QStringList* errorsOut) {
    QString lockErr;
    if (isProfileLockedForModification(profileId, &lockErr)) {
        if (errorsOut) errorsOut->push_back(lockErr);
        return 0;
    }
    const QString modsDir = contentDirectoryPath(profileId, LocalContentType::Mod);
    const QString gameDir = resolveProfileGameDir(profileId);
    if (modsDir.isEmpty() || gameDir.isEmpty()) return 0;

    int changed = 0;
    for (const QString& rel : relativePaths) {
        const QString absPath = QDir::cleanPath(gameDir + "/" + rel);
        if (!DataPaths::isPathStrictlyInside(modsDir, absPath)) continue;
        const QFileInfo fi(absPath);
        if (!fi.exists() || !fi.isFile() || fi.isSymLink()) continue;
        const QString oldName = fi.fileName();
        const bool curEnabled = !oldName.endsWith(".disabled", Qt::CaseInsensitive);
        if (curEnabled == enable) continue;

        QString newName;
        if (enable && oldName.endsWith(".jar.disabled", Qt::CaseInsensitive)) newName = oldName.chopped(9);
        else if (!enable && oldName.endsWith(".jar", Qt::CaseInsensitive)) newName = oldName + ".disabled";
        else continue;

        const QString newAbs = modsDir + "/" + newName;
        if (QFileInfo::exists(newAbs)) {
            if (errorsOut) {
                errorsOut->push_back(QString("Collision: '%1' already exists.").arg(newName));
            }
            continue;
        }
        if (QFile::rename(absPath, newAbs)) {
            updateCachePathRename(profileId, LocalContentType::Mod, rel, "mods/" + newName);
            ++changed;
        } else if (errorsOut) {
            errorsOut->push_back(QString("Failed to rename '%1'.").arg(oldName));
        }
    }

    if (changed > 0) {
        emit logMessage(LogSeverity::Info, "Content",
                        QString("%1 %2 mod(s) in profile [%3].").arg(enable ? "Enabled" : "Disabled").arg(changed).arg(profileId.left(8)));
        refreshProfileSync(profileId, false);
    }
    return changed;
}

// ================= Local Import & Removal =================

int InstalledContentService::importFiles(const QString& profileId,
                                         LocalContentType type,
                                         const QStringList& sourcePaths,
                                         bool replaceExisting,
                                         QStringList* conflictingNamesOut,
                                         QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return 0;
    if (type == LocalContentType::World || type == LocalContentType::DataPack) {
        if (errorOut) *errorOut = "Use dedicated world or data pack import methods.";
        return 0;
    }

    const QString destDir = contentDirectoryPath(profileId, type);
    if (destDir.isEmpty()) {
        if (errorOut) *errorOut = "Invalid destination directory.";
        return 0;
    }
    if (!QDir().mkpath(destDir)) {
        if (errorOut) *errorOut = "Failed to create content directory: " + destDir;
        return 0;
    }

    int imported = 0;
    QStringList errs;
    for (const QString& src : sourcePaths) {
        const QFileInfo fi(src);
        if (!fi.exists()) {
            errs << QString("File not found: %1").arg(src);
            continue;
        }
        if (fi.isSymLink()) {
            errs << QString("Refused symbolic link: %1").arg(fi.fileName());
            continue;
        }
        const QString fname = fi.fileName();
        if (!DataPaths::isSafeSingleFileName(fname)) {
            errs << QString("Unsafe filename rejected: %1").arg(fname);
            continue;
        }

        if (type == LocalContentType::Mod) {
            if (!fi.isFile() || (!fname.endsWith(".jar", Qt::CaseInsensitive) &&
                                 !fname.endsWith(".jar.disabled", Qt::CaseInsensitive))) {
                errs << QString("Not a .jar mod file: %1").arg(fname);
                continue;
            }
        } else {
            if (fi.isFile() && !fname.endsWith(".zip", Qt::CaseInsensitive)) {
                errs << QString("Expected a .zip archive or folder: %1").arg(fname);
                continue;
            }
        }

        const QString dstPath = destDir + "/" + fname;
        // Skip copying onto itself
        if (QFileInfo::exists(dstPath) && fi.canonicalFilePath() == QFileInfo(dstPath).canonicalFilePath()) {
            continue;
        }

        if (QFileInfo::exists(dstPath)) {
            if (!replaceExisting) {
                if (conflictingNamesOut) conflictingNamesOut->push_back(fname);
                continue;
            }
            QString rmErr;
            if (QFileInfo(dstPath).isDir()) {
                if (!DataPaths::safeRemoveDirectoryInside(destDir, dstPath, &rmErr)) {
                    errs << rmErr;
                    continue;
                }
            } else if (!QFile::remove(dstPath)) {
                errs << QString("Unable to replace existing file: %1").arg(fname);
                continue;
            }
        }

        QString cpErr;
        if (fi.isDir()) {
            if (!DataPaths::safeCopyDirectoryNoSymlinks(fi.absoluteFilePath(), dstPath, &cpErr)) {
                errs << cpErr;
                continue;
            }
        } else {
            if (!atomicCopyFile(fi.absoluteFilePath(), dstPath, &cpErr)) {
                errs << cpErr;
                continue;
            }
        }
        ++imported;
    }

    if (!errs.isEmpty() && errorOut) *errorOut = errs.join("\n");
    if (imported > 0) {
        emit logMessage(LogSeverity::Info, "Content",
                        QString("Imported %1 %2 item(s) into profile [%3].")
                            .arg(imported).arg(localContentTypeName(type), profileId.left(8)));
        refreshProfileSync(profileId, false);
    }
    return imported;
}

int InstalledContentService::removeItems(const QString& profileId,
                                         LocalContentType type,
                                         const QStringList& relativePaths,
                                         QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return 0;
    const QString parentDir = contentDirectoryPath(profileId, type);
    const QString gameDir = resolveProfileGameDir(profileId);
    if (parentDir.isEmpty() || gameDir.isEmpty()) {
        if (errorOut) *errorOut = "Invalid profile directory.";
        return 0;
    }

    int removed = 0;
    QStringList errs;
    for (const QString& rel : relativePaths) {
        const QString absPath = QDir::cleanPath(gameDir + "/" + rel);
        if (!DataPaths::isPathStrictlyInside(parentDir, absPath)) {
            errs << QString("Refused removal outside managed directory: %1").arg(rel);
            continue;
        }
        const QFileInfo fi(absPath);
        if (fi.isSymLink()) {
            errs << QString("Refused removal of symbolic link: %1").arg(fi.fileName());
            continue;
        }
        if (!fi.exists()) continue;

        if (fi.isDir()) {
            QString rmErr;
            if (!DataPaths::safeRemoveDirectoryInside(parentDir, absPath, &rmErr)) {
                errs << rmErr;
                continue;
            }
        } else {
            if (!QFile::remove(fi.canonicalFilePath())) {
                errs << QString("Failed to delete file: %1").arg(fi.fileName());
                continue;
            }
        }
        ++removed;
    }

    if (!errs.isEmpty() && errorOut) *errorOut = errs.join("\n");
    if (removed > 0) {
        emit logMessage(LogSeverity::Info, "Content",
                        QString("Removed %1 %2 item(s) from profile [%3].")
                            .arg(removed).arg(localContentTypeName(type), profileId.left(8)));
        refreshProfileSync(profileId, false);
    }
    return removed;
}

// ================= Cross-Profile Copying =================

ContentCopyPreview InstalledContentService::previewCopyToProfile(const QString& sourceProfileId,
                                                                 const QString& targetProfileId,
                                                                 LocalContentType type,
                                                                 const QStringList& relativePaths,
                                                                 const QString& sourceWorldFolder,
                                                                 const QString& targetWorldFolder) const {
    ContentCopyPreview prev;
    prev.sourceProfileId = sourceProfileId;
    prev.targetProfileId = targetProfileId;
    prev.type = type;
    prev.itemRelativePaths = relativePaths;
    prev.targetProfileRunning = isProfileLockedForModification(targetProfileId);

    const auto* srcProf = m_profileRepo ? m_profileRepo->findById(sourceProfileId) : nullptr;
    const auto* dstProf = m_profileRepo ? m_profileRepo->findById(targetProfileId) : nullptr;
    if (!srcProf || !dstProf) return prev;

    const QString dstDir = contentDirectoryPath(targetProfileId, type, targetWorldFolder);
    const QString srcGame = resolveProfileGameDir(sourceProfileId);

    for (const QString& rel : relativePaths) {
        const QString fname = QFileInfo(srcGame + "/" + rel).fileName();
        if (!dstDir.isEmpty() && QFileInfo::exists(dstDir + "/" + fname)) {
            prev.conflictingFileNames << fname;
        }
    }

    if (type == LocalContentType::Mod) {
        if (dstProf->loader == LoaderType::Vanilla) {
            prev.compatibilityWarnings << QString("Target profile '%1' uses Vanilla %2 and will not load mods.")
                                              .arg(dstProf->name, dstProf->mcVersion);
        } else if (srcProf->loader != dstProf->loader) {
            prev.compatibilityWarnings << QString("Loader mismatch: source is %1, target '%2' is %3.")
                                              .arg(loaderName(srcProf->loader), dstProf->name, loaderName(dstProf->loader));
        }
        if (srcProf->mcVersion != dstProf->mcVersion) {
            prev.compatibilityWarnings << QString("Minecraft version differs: source is %1, target '%2' is %3.")
                                              .arg(srcProf->mcVersion, dstProf->name, dstProf->mcVersion);
        }
    } else if (type == LocalContentType::World) {
        if (srcProf->mcVersion != dstProf->mcVersion) {
            prev.compatibilityWarnings << QString("Minecraft version differs (%1 -> %2). Loading a world on a different version may upgrade or break chunks.")
                                              .arg(srcProf->mcVersion, dstProf->mcVersion);
        }
    } else if (type == LocalContentType::ResourcePack || type == LocalContentType::DataPack) {
        if (srcProf->mcVersion != dstProf->mcVersion) {
            prev.compatibilityWarnings << QString("Pack format may differ between Minecraft %1 and %2.")
                                              .arg(srcProf->mcVersion, dstProf->mcVersion);
        }
    }
    Q_UNUSED(sourceWorldFolder);
    return prev;
}

ContentCopyResult InstalledContentService::copyItemsToProfile(const QString& sourceProfileId,
                                                              const QString& targetProfileId,
                                                              LocalContentType type,
                                                              const QStringList& relativePaths,
                                                              bool replaceConflicts,
                                                              const QString& sourceWorldFolder,
                                                              const QString& targetWorldFolder) {
    ContentCopyResult res;
    if (sourceProfileId == targetProfileId &&
        (type != LocalContentType::DataPack || sourceWorldFolder == targetWorldFolder)) {
        res.errorMessage = "Source and destination are identical.";
        return res;
    }
    if (isProfileLockedForModification(targetProfileId, &res.errorMessage)) {
        return res;
    }

    const QString srcGame = resolveProfileGameDir(sourceProfileId);
    const QString srcParent = contentDirectoryPath(sourceProfileId, type, sourceWorldFolder);
    const QString dstParent = contentDirectoryPath(targetProfileId, type, targetWorldFolder);
    if (srcGame.isEmpty() || srcParent.isEmpty() || dstParent.isEmpty()) {
        res.errorMessage = "Invalid source or destination directory.";
        return res;
    }
    if (!QDir().mkpath(dstParent)) {
        res.errorMessage = "Failed to create destination directory: " + dstParent;
        return res;
    }

    QStringList errs;
    for (const QString& rel : relativePaths) {
        const QString srcAbs = QDir::cleanPath(srcGame + "/" + rel);
        if (!DataPaths::isPathStrictlyInside(srcParent, srcAbs)) {
            errs << "Refused copying item outside source directory: " + rel;
            continue;
        }
        const QFileInfo sfi(srcAbs);
        if (!sfi.exists() || sfi.isSymLink()) {
            errs << "Skipped missing or symbolic-link item: " + sfi.fileName();
            continue;
        }
        const QString fname = sfi.fileName();
        const QString dstAbs = dstParent + "/" + fname;

        bool wasReplace = false;
        if (QFileInfo::exists(dstAbs)) {
            if (!replaceConflicts) {
                ++res.skippedCount;
                res.skippedNames << fname;
                continue;
            }
            wasReplace = true;
            QString rmErr;
            if (QFileInfo(dstAbs).isDir()) {
                if (!DataPaths::safeRemoveDirectoryInside(dstParent, dstAbs, &rmErr)) {
                    errs << rmErr;
                    continue;
                }
            } else if (!QFile::remove(dstAbs)) {
                errs << "Failed to replace existing target file: " + fname;
                continue;
            }
        }

        QString cpErr;
        if (sfi.isDir()) {
            if (!DataPaths::safeCopyDirectoryNoSymlinks(sfi.absoluteFilePath(), dstAbs, &cpErr)) {
                errs << cpErr;
                continue;
            }
        } else {
            if (!atomicCopyFile(sfi.absoluteFilePath(), dstAbs, &cpErr)) {
                errs << cpErr;
                continue;
            }
        }
        ++res.copiedCount;
        if (wasReplace) ++res.replacedCount;
        res.copiedNames << fname;
    }

    res.ok = errs.isEmpty();
    res.errorMessage = errs.join("\n");
    if (res.copiedCount > 0) {
        emit logMessage(LogSeverity::Info, "Content",
                        QString("Copied %1 %2 item(s) independently from [%3] to [%4].")
                            .arg(res.copiedCount).arg(localContentTypeName(type), sourceProfileId.left(8), targetProfileId.left(8)));
        refreshProfileSync(targetProfileId, false);
    }
    return res;
}

// ================= Worlds (saves/) =================

bool InstalledContentService::importWorldFromFolder(const QString& profileId,
                                                    const QString& sourceFolderPath,
                                                    QString* createdFolderNameOut,
                                                    QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return false;
    const QFileInfo srcInfo(sourceFolderPath);
    if (!srcInfo.exists() || !srcInfo.isDir() || srcInfo.isSymLink()) {
        if (errorOut) *errorOut = "Selected world folder does not exist or is a symbolic link.";
        return false;
    }

    QString actualWorldDir = srcInfo.absoluteFilePath();
    if (!QFileInfo::exists(actualWorldDir + "/level.dat")) {
        // Check if user selected a wrapper folder containing a single world folder with level.dat
        QDir d(actualWorldDir);
        const auto subs = d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (subs.size() == 1 && !subs.first().isSymLink() &&
            QFileInfo::exists(subs.first().absoluteFilePath() + "/level.dat")) {
            actualWorldDir = subs.first().absoluteFilePath();
        } else {
            if (errorOut) *errorOut = "Selected folder does not contain a valid Minecraft world (missing level.dat).";
            return false;
        }
    }

    const QString savesDir = contentDirectoryPath(profileId, LocalContentType::World);
    if (savesDir.isEmpty() || !QDir().mkpath(savesDir)) {
        if (errorOut) *errorOut = "Unable to prepare profile saves directory.";
        return false;
    }

    const QString destName = pickNonCollidingFolderName(savesDir, QFileInfo(actualWorldDir).fileName());
    const QString destPath = savesDir + "/" + destName;
    if (!DataPaths::safeCopyDirectoryNoSymlinks(actualWorldDir, destPath, errorOut)) {
        DataPaths::safeRemoveDirectoryInside(savesDir, destPath);
        return false;
    }

    if (createdFolderNameOut) *createdFolderNameOut = destName;
    emit logMessage(LogSeverity::Info, "Worlds",
                    QString("Imported world folder '%1' into profile [%2].").arg(destName, profileId.left(8)));
    refreshProfileSync(profileId, false);
    return true;
}

bool InstalledContentService::importWorldFromZip(const QString& profileId,
                                                 const QString& zipPath,
                                                 QString* createdFolderNameOut,
                                                 QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return false;
    const QFileInfo zipInfo(zipPath);
    if (!zipInfo.exists() || !zipInfo.isFile() || zipInfo.isSymLink()) {
        if (errorOut) *errorOut = "Selected world ZIP file does not exist or is invalid.";
        return false;
    }

    QString listErr;
    const QStringList entries = ContentArchiveReader::listZipEntries(zipPath, 16384, &listErr);
    if (entries.isEmpty()) {
        if (errorOut) *errorOut = listErr.isEmpty() ? "ZIP archive is empty or invalid." : listErr;
        return false;
    }

    // Locate level.dat inside the ZIP (at root or inside a top-level folder)
    QString stripPrefix;
    QString suggestedName = zipInfo.completeBaseName();
    bool foundLevelDat = false;

    for (const QString& raw : entries) {
        QString norm;
        if (!ContentArchiveReader::isSafeZipEntryPath(raw, &norm)) {
            if (errorOut) *errorOut = "Refused world ZIP with unsafe path entry: " + raw;
            return false;
        }
        if (norm == "level.dat") {
            stripPrefix.clear();
            foundLevelDat = true;
            break;
        }
        if (norm.endsWith("/level.dat") && norm.count('/') == 1) {
            stripPrefix = norm.left(norm.indexOf('/') + 1);
            suggestedName = stripPrefix.chopped(1);
            foundLevelDat = true;
            break;
        }
    }

    if (!foundLevelDat) {
        if (errorOut) *errorOut = "ZIP archive does not contain a Minecraft world (no level.dat found at root or top-level folder).";
        return false;
    }

    const QString savesDir = contentDirectoryPath(profileId, LocalContentType::World);
    if (savesDir.isEmpty() || !QDir().mkpath(savesDir)) {
        if (errorOut) *errorOut = "Unable to prepare profile saves directory.";
        return false;
    }

    const QString destName = pickNonCollidingFolderName(savesDir, suggestedName);
    const QString destPath = savesDir + "/" + destName;

    if (!ContentArchiveReader::extractZipSafely(zipPath, destPath, stripPrefix,
                                                ContentArchiveReader::kDefaultMaxExtractFiles,
                                                ContentArchiveReader::kDefaultMaxExtractBytes,
                                                errorOut)) {
        DataPaths::safeRemoveDirectoryInside(savesDir, destPath);
        return false;
    }

    if (createdFolderNameOut) *createdFolderNameOut = destName;
    emit logMessage(LogSeverity::Info, "Worlds",
                    QString("Imported world ZIP '%1' as '%2' into profile [%3].")
                        .arg(zipInfo.fileName(), destName, profileId.left(8)));
    refreshProfileSync(profileId, false);
    return true;
}

bool InstalledContentService::exportWorldToZip(const QString& profileId,
                                               const QString& worldFolderName,
                                               const QString& destZipPath,
                                               QString* errorOut) {
    if (!DataPaths::isSafeSingleFileName(worldFolderName)) {
        if (errorOut) *errorOut = "Invalid world folder name.";
        return false;
    }
    const QString savesDir = contentDirectoryPath(profileId, LocalContentType::World);
    const QString worldDir = savesDir + "/" + worldFolderName;
    if (!DataPaths::isPathStrictlyInside(savesDir, worldDir) || !QDir(worldDir).exists()) {
        if (errorOut) *errorOut = "World directory not found.";
        return false;
    }

    if (!ContentArchiveReader::createZipFromDirectory(worldDir, destZipPath, worldFolderName, errorOut)) {
        return false;
    }
    emit logMessage(LogSeverity::Info, "Worlds",
                    QString("Exported world '%1' to '%2'.").arg(worldFolderName, destZipPath));
    return true;
}

bool InstalledContentService::duplicateWorld(const QString& profileId,
                                             const QString& worldFolderName,
                                             const QString& requestedNewFolderName,
                                             QString* createdFolderNameOut,
                                             QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return false;
    if (!DataPaths::isSafeSingleFileName(worldFolderName)) {
        if (errorOut) *errorOut = "Invalid world folder name.";
        return false;
    }
    const QString savesDir = contentDirectoryPath(profileId, LocalContentType::World);
    const QString srcDir = savesDir + "/" + worldFolderName;
    if (!DataPaths::isPathStrictlyInside(savesDir, srcDir) || !QDir(srcDir).exists()) {
        if (errorOut) *errorOut = "Source world folder not found.";
        return false;
    }

    const QString baseName = requestedNewFolderName.trimmed().isEmpty()
        ? (worldFolderName + " (Copy)")
        : requestedNewFolderName.trimmed();
    if (!DataPaths::isSafeSingleFileName(baseName)) {
        if (errorOut) *errorOut = "Invalid destination world folder name.";
        return false;
    }

    const QString destName = pickNonCollidingFolderName(savesDir, baseName);
    const QString dstDir = savesDir + "/" + destName;
    if (!DataPaths::safeCopyDirectoryNoSymlinks(srcDir, dstDir, errorOut)) {
        DataPaths::safeRemoveDirectoryInside(savesDir, dstDir);
        return false;
    }

    if (createdFolderNameOut) *createdFolderNameOut = destName;
    emit logMessage(LogSeverity::Info, "Worlds",
                    QString("Duplicated world '%1' -> '%2' in profile [%3].")
                        .arg(worldFolderName, destName, profileId.left(8)));
    refreshProfileSync(profileId, false);
    return true;
}

bool InstalledContentService::renameWorldFolder(const QString& profileId,
                                                const QString& oldFolderName,
                                                const QString& newFolderName,
                                                QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return false;
    const QString cleanNew = newFolderName.trimmed();
    if (!DataPaths::isSafeSingleFileName(oldFolderName) || !DataPaths::isSafeSingleFileName(cleanNew)) {
        if (errorOut) *errorOut = "Folder name contains invalid characters or path separators.";
        return false;
    }
    if (oldFolderName == cleanNew) return true;

    const QString savesDir = contentDirectoryPath(profileId, LocalContentType::World);
    const QString oldPath = savesDir + "/" + oldFolderName;
    const QString newPath = savesDir + "/" + cleanNew;
    if (!DataPaths::isPathStrictlyInside(savesDir, oldPath) || !QDir(oldPath).exists()) {
        if (errorOut) *errorOut = "World folder does not exist.";
        return false;
    }
    if (!DataPaths::isPathStrictlyInside(savesDir, newPath)) {
        if (errorOut) *errorOut = "Target folder name escapes saves directory.";
        return false;
    }
    if (QFileInfo::exists(newPath)) {
        if (errorOut) *errorOut = QString("A world folder named '%1' already exists.").arg(cleanNew);
        return false;
    }

    if (!QDir().rename(oldPath, newPath)) {
        if (errorOut) *errorOut = QString("Failed to rename world folder '%1' to '%2'.").arg(oldFolderName, cleanNew);
        return false;
    }

    emit logMessage(LogSeverity::Info, "Worlds",
                    QString("Renamed world folder '%1' -> '%2' (level.dat NBT display name preserved).")
                        .arg(oldFolderName, cleanNew));
    refreshProfileSync(profileId, false);
    return true;
}

bool InstalledContentService::copyWorldToProfile(const QString& sourceProfileId,
                                                 const QString& targetProfileId,
                                                 const QString& worldFolderName,
                                                 bool replaceExisting,
                                                 QString* compatWarningOut,
                                                 QString* errorOut) {
    if (sourceProfileId == targetProfileId) {
        if (errorOut) *errorOut = "Use Duplicate to clone a world within the same profile.";
        return false;
    }
    if (isProfileLockedForModification(targetProfileId, errorOut)) return false;
    if (!DataPaths::isSafeSingleFileName(worldFolderName)) {
        if (errorOut) *errorOut = "Invalid world folder name.";
        return false;
    }

    const QString srcSaves = contentDirectoryPath(sourceProfileId, LocalContentType::World);
    const QString dstSaves = contentDirectoryPath(targetProfileId, LocalContentType::World);
    const QString srcWorld = srcSaves + "/" + worldFolderName;
    if (!DataPaths::isPathStrictlyInside(srcSaves, srcWorld) || !QDir(srcWorld).exists()) {
        if (errorOut) *errorOut = "Source world folder not found.";
        return false;
    }
    if (!QDir().mkpath(dstSaves)) {
        if (errorOut) *errorOut = "Failed to create destination saves directory.";
        return false;
    }

    const auto* srcProf = m_profileRepo ? m_profileRepo->findById(sourceProfileId) : nullptr;
    const auto* dstProf = m_profileRepo ? m_profileRepo->findById(targetProfileId) : nullptr;
    if (srcProf && dstProf && srcProf->mcVersion != dstProf->mcVersion && compatWarningOut) {
        *compatWarningOut = QString("Copied world from Minecraft %1 to %2. Opening it in a different version may trigger world upgrade or incompatibility in Minecraft.")
                                .arg(srcProf->mcVersion, dstProf->mcVersion);
    }

    QString destName = worldFolderName;
    QString dstWorld = dstSaves + "/" + destName;
    if (QFileInfo::exists(dstWorld)) {
        if (replaceExisting) {
            if (!DataPaths::safeRemoveDirectoryInside(dstSaves, dstWorld, errorOut)) return false;
        } else {
            destName = pickNonCollidingFolderName(dstSaves, worldFolderName);
            dstWorld = dstSaves + "/" + destName;
        }
    }

    if (!DataPaths::safeCopyDirectoryNoSymlinks(srcWorld, dstWorld, errorOut)) {
        DataPaths::safeRemoveDirectoryInside(dstSaves, dstWorld);
        return false;
    }

    emit logMessage(LogSeverity::Info, "Worlds",
                    QString("Copied world '%1' independently to profile [%2] as '%3'.")
                        .arg(worldFolderName, targetProfileId.left(8), destName));
    refreshProfileSync(targetProfileId, false);
    return true;
}

bool InstalledContentService::deleteWorld(const QString& profileId,
                                          const QString& worldFolderName,
                                          QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return false;
    if (!DataPaths::isSafeSingleFileName(worldFolderName)) {
        if (errorOut) *errorOut = "Invalid world folder name.";
        return false;
    }
    const QString savesDir = contentDirectoryPath(profileId, LocalContentType::World);
    const QString worldDir = savesDir + "/" + worldFolderName;
    if (!DataPaths::safeRemoveDirectoryInside(savesDir, worldDir, errorOut)) {
        return false;
    }
    emit logMessage(LogSeverity::Info, "Worlds",
                    QString("Deleted world folder '%1' from profile [%2].").arg(worldFolderName, profileId.left(8)));
    refreshProfileSync(profileId, false);
    return true;
}

// ================= World-Specific Data Packs (<world>/datapacks/) =================

int InstalledContentService::importDataPacks(const QString& profileId,
                                             const QString& worldFolderName,
                                             const QStringList& sourcePaths,
                                             bool replaceExisting,
                                             QStringList* conflictingNamesOut,
                                             QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return 0;
    const QString destDir = contentDirectoryPath(profileId, LocalContentType::DataPack, worldFolderName);
    if (destDir.isEmpty()) {
        if (errorOut) *errorOut = "Select a valid world before adding data packs.";
        return 0;
    }
    const QString savesDir = contentDirectoryPath(profileId, LocalContentType::World);
    const QString worldDir = savesDir + "/" + worldFolderName;
    if (!DataPaths::isPathStrictlyInside(savesDir, worldDir) || !QDir(worldDir).exists()) {
        if (errorOut) *errorOut = "Target world does not exist.";
        return 0;
    }
    if (!QDir().mkpath(destDir)) {
        if (errorOut) *errorOut = "Failed to create world datapacks directory.";
        return 0;
    }

    int imported = 0;
    QStringList errs;
    for (const QString& src : sourcePaths) {
        const QFileInfo fi(src);
        if (!fi.exists() || fi.isSymLink()) {
            errs << "Invalid or symbolic-link source: " + src;
            continue;
        }
        const QString fname = fi.fileName();
        if (!DataPaths::isSafeSingleFileName(fname)) {
            errs << "Unsafe filename: " + fname;
            continue;
        }
        if (fi.isFile() && !fname.endsWith(".zip", Qt::CaseInsensitive)) {
            errs << "Data pack must be a .zip archive or folder: " + fname;
            continue;
        }

        const QString dstPath = destDir + "/" + fname;
        if (QFileInfo::exists(dstPath)) {
            if (!replaceExisting) {
                if (conflictingNamesOut) conflictingNamesOut->push_back(fname);
                continue;
            }
            QString rmErr;
            if (QFileInfo(dstPath).isDir()) {
                if (!DataPaths::safeRemoveDirectoryInside(destDir, dstPath, &rmErr)) {
                    errs << rmErr;
                    continue;
                }
            } else if (!QFile::remove(dstPath)) {
                errs << "Unable to replace existing data pack: " + fname;
                continue;
            }
        }

        QString cpErr;
        if (fi.isDir()) {
            if (!DataPaths::safeCopyDirectoryNoSymlinks(fi.absoluteFilePath(), dstPath, &cpErr)) {
                errs << cpErr;
                continue;
            }
        } else {
            if (!atomicCopyFile(fi.absoluteFilePath(), dstPath, &cpErr)) {
                errs << cpErr;
                continue;
            }
        }
        ++imported;
    }

    if (!errs.isEmpty() && errorOut) *errorOut = errs.join("\n");
    if (imported > 0) {
        emit logMessage(LogSeverity::Info, "DataPacks",
                        QString("Imported %1 data pack(s) into world '%2' (level.dat left untouched).")
                            .arg(imported).arg(worldFolderName));
        refreshProfileSync(profileId, false);
    }
    return imported;
}

int InstalledContentService::removeDataPacks(const QString& profileId,
                                             const QString& worldFolderName,
                                             const QStringList& relativePaths,
                                             QString* errorOut) {
    if (isProfileLockedForModification(profileId, errorOut)) return 0;
    const QString dpDir = contentDirectoryPath(profileId, LocalContentType::DataPack, worldFolderName);
    const QString gameDir = resolveProfileGameDir(profileId);
    if (dpDir.isEmpty() || gameDir.isEmpty()) {
        if (errorOut) *errorOut = "Invalid world datapacks directory.";
        return 0;
    }

    int removed = 0;
    QStringList errs;
    for (const QString& rel : relativePaths) {
        const QString absPath = QDir::cleanPath(gameDir + "/" + rel);
        if (!DataPaths::isPathStrictlyInside(dpDir, absPath)) {
            errs << "Refused removal outside world datapacks directory: " + rel;
            continue;
        }
        const QFileInfo fi(absPath);
        if (fi.isSymLink() || !fi.exists()) continue;
        if (fi.isDir()) {
            QString rmErr;
            if (!DataPaths::safeRemoveDirectoryInside(dpDir, absPath, &rmErr)) {
                errs << rmErr;
                continue;
            }
        } else if (!QFile::remove(fi.canonicalFilePath())) {
            errs << "Failed to remove data pack: " + fi.fileName();
            continue;
        }
        ++removed;
    }

    if (!errs.isEmpty() && errorOut) *errorOut = errs.join("\n");
    if (removed > 0) {
        emit logMessage(LogSeverity::Info, "DataPacks",
                        QString("Removed %1 data pack(s) from world '%2'.").arg(removed).arg(worldFolderName));
        refreshProfileSync(profileId, false);
    }
    return removed;
}

ContentCopyResult InstalledContentService::copyDataPacksToWorld(const QString& sourceProfileId,
                                                                const QString& sourceWorldFolder,
                                                                const QString& targetProfileId,
                                                                const QString& targetWorldFolder,
                                                                const QStringList& relativePaths,
                                                                bool replaceConflicts) {
    return copyItemsToProfile(sourceProfileId, targetProfileId, LocalContentType::DataPack,
                              relativePaths, replaceConflicts, sourceWorldFolder, targetWorldFolder);
}

} // namespace hiko
