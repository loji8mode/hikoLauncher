#include "StorageAuditService.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

namespace hiko {

namespace {

void measureDir(const QString& dirPath, qint64* bytesOut, int* filesOut) {
    if (bytesOut) *bytesOut = 0;
    if (filesOut) *filesOut = 0;
    QDir d(dirPath);
    if (!d.exists()) return;
    QDirIterator it(dirPath, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (fi.isSymLink()) continue;
        if (bytesOut) *bytesOut += fi.size();
        if (filesOut) ++(*filesOut);
    }
}

StorageCategoryUsage makeCat(const QString& id,
                             const QString& label,
                             const QString& path,
                             bool safeToClean,
                             const QString& note) {
    StorageCategoryUsage c;
    c.id = id;
    c.label = label;
    c.path = path;
    c.safeToClean = safeToClean;
    c.note = note;
    measureDir(path, &c.bytes, &c.fileCount);
    return c;
}

} // namespace

StorageAuditReport StorageAuditService::auditManagedStorage(const DataPaths& paths,
                                                            const QString& backupDestinationDir) {
    StorageAuditReport rep;
    rep.dataRoot = paths.rootDir();
    const QStorageInfo si(rep.dataRoot);
    rep.availableDiskBytes = si.isValid() ? si.bytesAvailable() : 0;

    const QString bkDir = backupDestinationDir.trimmed().isEmpty()
                              ? paths.backupsDir()
                              : QDir::cleanPath(backupDestinationDir.trimmed());

    rep.categories = {
        makeCat("shared_assets",    "Shared Minecraft Assets",    paths.sharedAssetsDir(),                false, "Shared immutable game assets"),
        makeCat("shared_libraries", "Shared Libraries",           paths.sharedLibrariesDir(),             false, "Shared Java & mod loader libraries"),
        makeCat("shared_versions",  "Minecraft Versions",         paths.sharedVersionsDir(),              false, "Shared client/server JARs (reference-tracked)"),
        makeCat("profiles",         "Client Profiles & Worlds",   paths.profilesDir(),                    false, "Personal client profiles, mods & worlds"),
        makeCat("servers",          "Dedicated Servers",          paths.serversDir(),                     false, "Isolated local dedicated servers & worlds"),
        makeCat("java_runtimes",    "Managed Java Runtimes",      paths.sharedJavaDir(),                  false, "Launcher-installed Eclipse Temurin JVMs"),
        makeCat("provider_cache",   "Metadata & SQLite Database", paths.databaseDir(),                    false, "SQLite catalog & cached provider metadata"),
        makeCat("media_cache",      "Download & Media Caches",    paths.remoteMediaCacheDir(),            true,  "Cached mod icons/thumbnails (safe to clear)"),
        makeCat("skins",            "Skin Textures",              paths.skinsDir(),                       false, "Custom local skins & extracted default skins"),
        makeCat("backups",          "Backup Archives",            bkDir,                                  false, "Verified .hikobackup.zip archives"),
        makeCat("update_staging",   "Update Staging",             paths.rootDir() + "/updates/staging",   true,  "Temporary updater staging files"),
        makeCat("logs",             "Logs & Crash Reports",       paths.logsDir(),                        true,  "Launcher diagnostic logs"),
        makeCat("temp_staging",     "Abandoned Temporary Files",  paths.modpackStagingDir(),              true,  "Temporary modpack/content staging")
    };

    // Add cache/staging temporary directory into temp_staging category if present
    qint64 extraBytes = 0;
    int extraFiles = 0;
    measureDir(paths.contentStagingDir(), &extraBytes, &extraFiles);
    rep.categories.last().bytes += extraBytes;
    rep.categories.last().fileCount += extraFiles;

    for (const auto& c : rep.categories) {
        rep.totalManagedBytes += c.bytes;
        if (c.safeToClean) rep.cleanableCacheBytes += c.bytes;
    }
    return rep;
}

QSet<QString> StorageAuditService::collectReferencedMinecraftVersions(const ProfileRepository* profiles,
                                                                      const ServerRepository* servers) {
    QSet<QString> refs;
    if (profiles) {
        for (const auto& p : profiles->profiles()) {
            if (!p.mcVersion.trimmed().isEmpty()) refs.insert(p.mcVersion.trimmed());
        }
    }
    if (servers) {
        for (const auto& s : servers->servers()) {
            if (!s.mcVersion.trimmed().isEmpty()) refs.insert(s.mcVersion.trimmed());
        }
    }
    return refs;
}

StorageCleanupResult StorageAuditService::cleanSafeCaches(const DataPaths& paths, bool hasActiveTransactions) {
    StorageCleanupResult res;
    if (hasActiveTransactions) {
        res.errorMessage = "Cannot clean staging caches while an installation or transaction is active.";
        return res;
    }

    const QString root = paths.rootDir();
    const QStringList safeDirs = {
        paths.remoteMediaCacheDir(),
        paths.modpackStagingDir(),
        paths.contentStagingDir(),
        root + "/updates/staging"
    };

    for (const QString& dirPath : safeDirs) {
        if (!DataPaths::isPathStrictlyInside(root, dirPath) || !QDir(dirPath).exists()) continue;
        QDirIterator it(dirPath, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        QStringList files;
        while (it.hasNext()) {
            it.next();
            const QFileInfo fi = it.fileInfo();
            if (fi.isSymLink()) continue;
            if (DataPaths::isPathStrictlyInside(dirPath, fi.absoluteFilePath())) {
                files << fi.absoluteFilePath();
            }
        }
        for (const QString& fp : files) {
            const qint64 sz = QFileInfo(fp).size();
            if (QFile::remove(fp)) {
                ++res.filesRemoved;
                res.bytesFreed += sz;
                res.removedItems << fp;
            }
        }
    }

    res.ok = true;
    res.summary = QString("Cleaned %1 disposable cache file(s), freeing %2 KiB. Personal profiles, worlds, servers, skins, and backups were untouched.")
                      .arg(res.filesRemoved)
                      .arg(res.bytesFreed / 1024);
    return res;
}

StorageCleanupResult StorageAuditService::pruneUnreferencedSharedVersions(const DataPaths& paths,
                                                                          const ProfileRepository* profiles,
                                                                          const ServerRepository* servers,
                                                                          bool hasActiveTransactions) {
    StorageCleanupResult res;
    if (hasActiveTransactions) {
        res.errorMessage = "Cannot prune shared versions while an installation or transaction is active.";
        return res;
    }
    const QSet<QString> referenced = collectReferencedMinecraftVersions(profiles, servers);
    const QString versDir = paths.sharedVersionsDir();
    QDir d(versDir);
    if (!d.exists()) {
        res.ok = true;
        res.summary = "No shared Minecraft versions directory to prune.";
        return res;
    }

    for (const QFileInfo& sd : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (sd.isSymLink()) continue;
        const QString verId = sd.fileName();
        if (referenced.contains(verId)) continue; // STRICTLY PROTECTED — used by a profile or dedicated server!
        const QString abs = sd.absoluteFilePath();
        if (!DataPaths::isPathStrictlyInside(versDir, abs)) continue;
        qint64 dirBytes = 0;
        int dirFiles = 0;
        measureDir(abs, &dirBytes, &dirFiles);
        if (DataPaths::safeRemoveDirectoryInside(versDir, abs)) {
            res.filesRemoved += dirFiles;
            res.bytesFreed += dirBytes;
            res.removedItems << verId;
        }
    }

    res.ok = true;
    res.summary = res.removedItems.isEmpty()
                      ? QStringLiteral("All shared Minecraft versions are referenced by active profiles or servers (0 removed).")
                      : QString("Pruned %1 unreferenced shared Minecraft version(s), freeing %2 KiB.")
                            .arg(res.removedItems.size()).arg(res.bytesFreed / 1024);
    return res;
}

} // namespace hiko
