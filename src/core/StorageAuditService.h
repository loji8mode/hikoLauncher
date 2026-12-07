#pragma once

#include "DataPaths.h"
#include "ProfileRepository.h"
#include "ServerRepository.h"

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

struct StorageCategoryUsage {
    QString id;           // "shared_assets", "shared_libraries", "shared_versions", "profiles", etc.
    QString label;
    QString path;
    qint64 bytes = 0;
    int fileCount = 0;
    bool safeToClean = false;
    QString note;
};

struct StorageAuditReport {
    QString dataRoot;
    qint64 totalManagedBytes = 0;
    qint64 cleanableCacheBytes = 0;
    qint64 availableDiskBytes = 0;
    QVector<StorageCategoryUsage> categories;
};

struct StorageCleanupResult {
    bool ok = false;
    int filesRemoved = 0;
    qint64 bytesFreed = 0;
    QStringList removedItems;
    QString summary;
    QString errorMessage;
};

// Widget-free launcher storage audit & reference-safe cleanup service (Milestone 5.0D, §25).
// - Accurately measures all 13 launcher-managed storage categories
// - Strictly refuses any operation outside DataPaths::rootDir()
// - NEVER automatically deletes personal worlds, profiles, dedicated servers, or skins
// - Reference-tracks active profile & dedicated server mcVersions before pruning unreferenced shared files
class StorageAuditService {
public:
    static StorageAuditReport auditManagedStorage(const DataPaths& paths,
                                                  const QString& backupDestinationDir = QString());

    // Collect every Minecraft version ID referenced by ANY client profile or dedicated server
    static QSet<QString> collectReferencedMinecraftVersions(const ProfileRepository* profiles,
                                                            const ServerRepository* servers);

    // Clean safe disposable caches only (remote media cache, abandoned staging/temp files, update staging).
    // Never touches worlds, profiles, servers, skins, backups, or active transaction journals!
    static StorageCleanupResult cleanSafeCaches(const DataPaths& paths, bool hasActiveTransactions = false);

    // Prune ONLY shared version directories whose mcVersion is referenced by ZERO profiles and ZERO dedicated servers.
    static StorageCleanupResult pruneUnreferencedSharedVersions(const DataPaths& paths,
                                                                const ProfileRepository* profiles,
                                                                const ServerRepository* servers,
                                                                bool hasActiveTransactions = false);
};

} // namespace hiko
