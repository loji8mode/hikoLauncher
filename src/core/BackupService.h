#pragma once

#include "DataPaths.h"
#include "Database.h"
#include "Models.h"
#include "TaskManager.h"
#include "ProfileRepository.h"
#include "ServerModels.h"
#include "ServerProcessManager.h"
#include "ServerRepository.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

namespace hiko {

enum class BackupScope {
    World = 0,            // Single client profile world (saves/<worldName>)
    ClientProfile = 1,    // Client profile mods, config, packs & optionally worlds
    ServerWorld = 2,      // Dedicated server world
    DedicatedServer = 3,  // Dedicated server world, mods, config & server.properties (never secrets)
    Presets = 4,          // Launcher presets/
    LocalSkins = 5,       // Local custom skins (skins/*.png, never proprietary default assets)
    Settings = 6,         // Launcher settings & non-secret metadata
    Database = 7          // SQLite database pre-migration safety snapshot
};

inline QString backupScopeId(BackupScope s) {
    switch (s) {
        case BackupScope::World: return "world";
        case BackupScope::ClientProfile: return "profile";
        case BackupScope::ServerWorld: return "server_world";
        case BackupScope::DedicatedServer: return "dedicated_server";
        case BackupScope::Presets: return "presets";
        case BackupScope::LocalSkins: return "local_skins";
        case BackupScope::Settings: return "settings";
        case BackupScope::Database: return "database";
    }
    return "profile";
}

inline QString backupScopeDisplayName(BackupScope s) {
    switch (s) {
        case BackupScope::World: return "Minecraft World";
        case BackupScope::ClientProfile: return "Client Profile";
        case BackupScope::ServerWorld: return "Server World";
        case BackupScope::DedicatedServer: return "Dedicated Server";
        case BackupScope::Presets: return "Launcher Presets";
        case BackupScope::LocalSkins: return "Local Account Skins";
        case BackupScope::Settings: return "Launcher Settings";
        case BackupScope::Database: return "Database Snapshot";
    }
    return "Backup";
}

inline BackupScope backupScopeFromId(const QString& id) {
    if (id == "world") return BackupScope::World;
    if (id == "profile") return BackupScope::ClientProfile;
    if (id == "server_world") return BackupScope::ServerWorld;
    if (id == "dedicated_server") return BackupScope::DedicatedServer;
    if (id == "presets") return BackupScope::Presets;
    if (id == "local_skins") return BackupScope::LocalSkins;
    if (id == "settings") return BackupScope::Settings;
    if (id == "database") return BackupScope::Database;
    return BackupScope::ClientProfile;
}

struct BackupRecord {
    QString id;
    BackupScope scope = BackupScope::ClientProfile;
    QString targetId;       // profileId, serverId, or "profileId::worldFolder"
    QString targetName;
    QString mcVersion;
    LoaderType loader = LoaderType::Vanilla;
    QString archivePath;
    QString sha256;
    qint64 sizeBytes = 0;
    int fileCount = 0;
    QString createdAt;
    QString triggerReason = "manual"; // manual, scheduled, pre_update, pre_migration, pre_world_replace
    bool consistentLive = false;
    QString notes;
};

struct BackupCreateRequest {
    BackupScope scope = BackupScope::ClientProfile;
    QString targetId;          // profileId or serverId
    QString worldFolderName;   // for World or ServerWorld
    QString triggerReason = "manual";
    bool includeWorlds = true; // for ClientProfile / DedicatedServer
    bool allowLiveServerCoordination = true;
    qint64 minRequiredFreeSpaceMarginBytes = 64LL * 1024 * 1024; // 64 MiB default safety floor
    qint64 simulatedAvailableBytesOverride = -1;                 // >=0 only in unit tests
    bool simulateInterruptedCrash = false;                       // true only in recovery unit tests
    QString notes;
};

struct BackupCreateResult {
    bool ok = false;
    bool cancelled = false;
    bool insufficientSpace = false;
    BackupRecord record;
    int prunedOldBackups = 0;
    QString errorMessage;
};

struct BackupVerifyReport {
    bool valid = false;
    BackupScope scope = BackupScope::ClientProfile;
    QString targetName;
    QString mcVersion;
    LoaderType loader = LoaderType::Vanilla;
    int manifestVersion = 0;
    int fileCount = 0;
    int verifiedFiles = 0;
    qint64 totalUncompressedBytes = 0;
    bool hasUnsafeEntries = false;
    bool hasLevelDat = false;
    int worldDataVersion = 0;
    QString worldVersionName;
    QString errorMessage;
};

enum class BackupRestoreMode {
    NewIndependentTarget = 0, // Safe non-destructive default (new profile / new world / new server)
    OverwriteExisting = 1     // Explicit confirmed overwrite with automatic rollback protection
};

struct BackupRestoreOptions {
    BackupRestoreMode mode = BackupRestoreMode::NewIndependentTarget;
    QString targetProfileOrServerId; // Required when restoring a World into an existing profile or OverwriteExisting
    QString newTargetName;           // Optional display name for NewIndependentTarget
    bool allowUnsafeDowngrade = false;
    bool simulateMidRestoreFailure = false; // true only in rollback unit tests
};

struct BackupRestoreResult {
    bool ok = false;
    bool rolledBack = false;
    bool blockedUnsafeDowngrade = false;
    QString restoredId;        // Created or overwritten profileId / serverId
    QString restoredPath;      // Destination directory on disk
    QString summary;
    QString errorMessage;
};

struct BackupStorageSummary {
    QString destinationDir;
    int backupCount = 0;
    qint64 totalBackupBytes = 0;
    qint64 availableDiskBytes = 0;
};

// Widget-free native Backup & Recovery service in hiko_core (Milestone 5.0B, §§13-17).
// - Reuses ContentArchiveReader bounded ZIP & NBT infrastructure
// - Excludes shared immutable Minecraft binaries & credentials/API keys/tokens
// - Coordinates running dedicated servers via save-off -> save-all flush -> archive -> RAII save-on
// - Enforces disk-space checks, retention counts, storage caps, SHA-256 verification & rollback restoration
class BackupService : public QObject {
    Q_OBJECT
public:
    explicit BackupService(Database* db,
                           const DataPaths* paths,
                           ProfileRepository* profiles,
                           ServerRepository* servers,
                           ServerProcessManager* serverProcMgr,
                           const GlobalSettings* settings,
                           QObject* parent = nullptr);

    QString effectiveDestinationDir() const;
    bool loadCatalog(QString* errorOut = nullptr);
    const QVector<BackupRecord>& backups() const { return m_backups; }
    const BackupRecord* findById(const QString& backupId) const;

    BackupStorageSummary storageSummary() const;
    qint64 estimateBackupSizeBytes(const BackupCreateRequest& req) const;

    // Security filter: strictly excludes secrets, API keys, tokens, shared immutable binaries & caches
    static bool isExcludedRelativePath(const QString& relativePath);

    // Create backup atomically with disk-space check, cancellation check, journal, & retention pruning
    BackupCreateResult createBackupSync(const BackupCreateRequest& req);
    void cancelActiveBackup() { m_cancelRequested.store(true); }

    // Pre-migration SQLite snapshot helper (§14, §22)
    BackupCreateResult createDatabaseBackupSync(const QString& reason = QStringLiteral("pre_migration"));

    // Clean up any leftover .tmp archives, interrupted backup/restore journals, and re-enable live server save-on (§17)
    int recoverInterruptedBackups();

    // Optional callback to block overwriting a client profile currently locked by a running/detached Minecraft JVM
    void setProfileRunningChecker(std::function<bool(const QString&)> fn) { m_isProfileRunningFn = std::move(fn); }
    void setTaskManager(TaskManager* tm) { m_taskManager = tm; }

    // Enforce retentionCount & maxStorageMb for destination directory
    int applyRetentionPolicy(BackupScope scope, const QString& targetId);

    // Full integrity & security verification (ZIP structure, path safety, manifest, per-file SHA-256, level.dat)
    static BackupVerifyReport verifyBackupArchive(const QString& archivePath);

    // Safe restoration (non-destructive NewIndependentTarget default, or OverwriteExisting with rollback)
    BackupRestoreResult restoreBackupSync(const QString& backupIdOrArchivePath,
                                          const BackupRestoreOptions& opts);

    bool deleteBackup(const QString& backupId, bool deleteArchiveFile = true, QString* errorOut = nullptr);

signals:
    void backupsChanged();
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    bool collectDirectoryFiles(const QString& baseDir,
                               const QString& archivePrefix,
                               QVector<QPair<QString, QString>>& outDiskEntries,
                               qint64* totalBytesOut,
                               QString* errorOut) const;

    bool coordinateLiveServerSaveOff(const QString& serverId, int timeoutMs, QString* errorOut);
    bool coordinateLiveServerFlush(const QString& serverId, int timeoutMs, QString* errorOut);
    void coordinateLiveServerSaveOn(const QString& serverId);

    bool persistRecord(const BackupRecord& rec, QString* errorOut);

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    ProfileRepository* m_profiles = nullptr;
    ServerRepository* m_servers = nullptr;
    ServerProcessManager* m_serverProcMgr = nullptr;
    const GlobalSettings* m_settings = nullptr;

    QVector<BackupRecord> m_backups;
    std::atomic<bool> m_cancelRequested{false};
    std::function<bool(const QString&)> m_isProfileRunningFn;
    TaskManager* m_taskManager = nullptr;
};

} // namespace hiko
