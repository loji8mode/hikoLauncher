#pragma once

#include "DataPaths.h"
#include "Database.h"
#include "Models.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>

#include <atomic>
#include <memory>

namespace hiko {

class ProfileRepository;
class MinecraftLauncherService;

// Unified, widget-free service managing real locally installed Minecraft content
// (mods, resource packs, shader packs, worlds, world-specific data packs, legacy texture packs).
// Shared by Browse, the Profile Editor, and Home. Filesystem is always authoritative;
// SQLite schema v3 caches parsed metadata, icons, fingerprints, and future provider fields.
class InstalledContentService : public QObject {
    Q_OBJECT
public:
    InstalledContentService(Database* db,
                            const DataPaths* paths,
                            ProfileRepository* profileRepo,
                            MinecraftLauncherService* launcherService,
                            QObject* parent = nullptr);
    ~InstalledContentService() override;

    // Access cached snapshot for a profile (returns empty unloaded snapshot if not yet scanned).
    ProfileContentSnapshot snapshot(const QString& profileId) const;
    bool hasSnapshot(const QString& profileId) const;

    // Watch management (tracks active profiles for external filesystem / PCManFM changes).
    void watchProfile(const QString& profileId);
    void unwatchProfile(const QString& profileId);
    void syncWatchedProfiles(const QStringList& profileIds);

    // Scanning (async non-blocking for UI; synchronous helper for tests & immediate refreshes).
    void refreshProfileAsync(const QString& profileId);
    ProfileContentSnapshot refreshProfileSync(const QString& profileId, bool computeHashes = false);

    // Compute SHA-1 and SHA-512 asynchronously for a profile's items (persists to SQLite cache).
    void computeHashesAsync(const QString& profileId);
    bool ensureItemHashes(const QString& profileId,
                          LocalContentType type,
                          const QString& relativePath,
                          QString* sha1Out = nullptr,
                          QString* sha512Out = nullptr);

    // Running-profile modification safety lock.
    bool isProfileLockedForModification(const QString& profileId, QString* reasonOut = nullptr) const;
    void setTestLockedProfileId(const QString& profileId) { m_testLockedProfileId = profileId; }

    // Reversible Mod Enable / Disable (.jar <-> .jar.disabled).
    bool setModEnabled(const QString& profileId,
                       const QString& relativePath,
                       bool enable,
                       QString* newRelativePathOut = nullptr,
                       QString* errorOut = nullptr);
    int setModsEnabledBulk(const QString& profileId,
                           const QStringList& relativePaths,
                           bool enable,
                           QStringList* errorsOut = nullptr);

    // Local Import & Removal (Mods, Resource Packs, Shader Packs, Legacy Texture Packs).
    int importFiles(const QString& profileId,
                    LocalContentType type,
                    const QStringList& sourcePaths,
                    bool replaceExisting,
                    QStringList* conflictingNamesOut = nullptr,
                    QString* errorOut = nullptr);

    int removeItems(const QString& profileId,
                    LocalContentType type,
                    const QStringList& relativePaths,
                    QString* errorOut = nullptr);

    // Cross-profile copying (independent copies; never mutates source; never symlinks).
    ContentCopyPreview previewCopyToProfile(const QString& sourceProfileId,
                                            const QString& targetProfileId,
                                            LocalContentType type,
                                            const QStringList& relativePaths,
                                            const QString& sourceWorldFolder = QString(),
                                            const QString& targetWorldFolder = QString()) const;

    ContentCopyResult copyItemsToProfile(const QString& sourceProfileId,
                                         const QString& targetProfileId,
                                         LocalContentType type,
                                         const QStringList& relativePaths,
                                         bool replaceConflicts,
                                         const QString& sourceWorldFolder = QString(),
                                         const QString& targetWorldFolder = QString());

    // World management (saves/) — never silently overwrites or mutates level.dat.
    bool importWorldFromFolder(const QString& profileId,
                               const QString& sourceFolderPath,
                               QString* createdFolderNameOut = nullptr,
                               QString* errorOut = nullptr);

    bool importWorldFromZip(const QString& profileId,
                            const QString& zipPath,
                            QString* createdFolderNameOut = nullptr,
                            QString* errorOut = nullptr);

    bool exportWorldToZip(const QString& profileId,
                          const QString& worldFolderName,
                          const QString& destZipPath,
                          QString* errorOut = nullptr);

    bool duplicateWorld(const QString& profileId,
                        const QString& worldFolderName,
                        const QString& requestedNewFolderName = QString(),
                        QString* createdFolderNameOut = nullptr,
                        QString* errorOut = nullptr);

    // Explicitly renames ONLY the save folder name in saves/ (does not rewrite level.dat NBT LevelName).
    bool renameWorldFolder(const QString& profileId,
                           const QString& oldFolderName,
                           const QString& newFolderName,
                           QString* errorOut = nullptr);

    bool copyWorldToProfile(const QString& sourceProfileId,
                            const QString& targetProfileId,
                            const QString& worldFolderName,
                            bool replaceExisting = false,
                            QString* compatWarningOut = nullptr,
                            QString* errorOut = nullptr);

    bool deleteWorld(const QString& profileId,
                     const QString& worldFolderName,
                     QString* errorOut = nullptr);

    // World-specific Data Packs (<world>/datapacks/) — never rewrites level.dat.
    int importDataPacks(const QString& profileId,
                        const QString& worldFolderName,
                        const QStringList& sourcePaths,
                        bool replaceExisting,
                        QStringList* conflictingNamesOut = nullptr,
                        QString* errorOut = nullptr);

    int removeDataPacks(const QString& profileId,
                        const QString& worldFolderName,
                        const QStringList& relativePaths,
                        QString* errorOut = nullptr);

    ContentCopyResult copyDataPacksToWorld(const QString& sourceProfileId,
                                           const QString& sourceWorldFolder,
                                           const QString& targetProfileId,
                                           const QString& targetWorldFolder,
                                           const QStringList& relativePaths,
                                           bool replaceConflicts);

    // Directory path helper (creates directory optionally via DirectoryOpener).
    QString contentDirectoryPath(const QString& profileId,
                                 LocalContentType type,
                                 const QString& worldFolder = QString()) const;

signals:
    void profileContentChanged(const QString& profileId);
    void profileScanStarted(const QString& profileId);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    struct CacheRecord {
        QString relativePath;
        int contentType = 0;
        qint64 fileSize = 0;
        qint64 mtimeMs = 0;
        QString sha1;
        QString sha512;
        QString metadataJson;
        QString iconCachePath;
        QString providerId;
        QString projectId;
        QString versionId;
        QString sourceUrl;
    };

    static ProfileContentSnapshot scanProfileOnWorker(const GameProfile& profile,
                                                      const QString& iconCacheDir,
                                                      const QHash<QString, CacheRecord>& cacheMap,
                                                      bool computeHashes);

    QHash<QString, CacheRecord> loadCacheForProfile(const QString& profileId) const;
    void saveCacheForProfile(const QString& profileId, const ProfileContentSnapshot& snap);
    void updateCachePathRename(const QString& profileId,
                               LocalContentType type,
                               const QString& oldRelPath,
                               const QString& newRelPath);
    void syncProfileSummaryFields(const QString& profileId, const ProfileContentSnapshot& snap);
    void rebuildDirectoryWatches();
    void scheduleDebouncedRescan(const QString& profileId);
    QString resolveProfileGameDir(const QString& profileId) const;

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    MinecraftLauncherService* m_launcherService = nullptr;

    QHash<QString, ProfileContentSnapshot> m_snapshots;
    QHash<QString, quint64> m_scanGenerations;
    QSet<QString> m_watchedProfiles;
    QHash<QString, QString> m_watchedDirToProfile;
    QFileSystemWatcher m_watcher;
    QSet<QString> m_pendingRescanProfiles;
    QTimer m_debounceTimer;
    QString m_testLockedProfileId;
    std::shared_ptr<std::atomic_bool> m_alive;
};

} // namespace hiko
