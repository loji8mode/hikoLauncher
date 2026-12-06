#pragma once

#include "ContentBrowserManager.h"
#include "DownloadManager.h"
#include "ModpackManifestParser.h"
#include "ModpackModels.h"
#include "ProfileRepository.h"

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QObject>

namespace hiko {

// Widget-free hiko_core service for modpack installation, staged profile creation,
// journaled crash recovery, CurseForge manifest resolution, provenance tracking,
// and Native (.hikoprofile.zip) / Modrinth (.mrpack) profile export (§7-§15, §25).
class ModpackService : public QObject {
    Q_OBJECT
public:
    ModpackService(Database* db,
                   const DataPaths* paths,
                   ProfileRepository* profileRepo,
                   InstalledContentService* contentService,
                   ContentBrowserManager* browserManager,
                   QObject* parent = nullptr);

    bool isBusy() const { return m_installActive || m_archiveDownloadActive; }

    // Download a remote .mrpack / modpack archive from Browse into staging and inspect its manifest.
    bool downloadAndInspectModpackArchive(const RemoteProjectSummary& project,
                                          const RemoteVersionInfo& version,
                                          bool offlineMode = false,
                                          QString* immediateErrorOut = nullptr);
    void cancelArchiveDownload();

    // Legitimate CurseForge manifest metadata resolution (requires configured personal CurseForge API key).
    bool resolveCurseForgeManifest(const ModpackManifest& manifest,
                                   bool offlineMode = false,
                                   QString* immediateErrorOut = nullptr);

    // Pure helper to apply CurseForge file metadata objects onto a parsed CurseForge manifest (used by live API & tests).
    static ModpackManifest applyCurseForgeFileMetadata(const ModpackManifest& manifest,
                                                       const QHash<QString, RemoteVersionInfo>& resolvedByFileId);

    // Start async staged modpack installation into a brand-new independent profile.
    bool startModpackInstall(const ModpackManifest& manifest,
                             const ModpackInstallOptions& options,
                             bool offlineMode = false,
                             QString* immediateErrorOut = nullptr);
    void cancelActiveInstall();

    // Synchronous local-only / pre-staged installation entry point (for HikoProfile archives & deterministic tests).
    // preStagedFilesByRelPath maps manifest relativePath -> local file path to copy instead of downloading.
    bool executeLocalModpackInstall(const ModpackManifest& manifest,
                                    const ModpackInstallOptions& options,
                                    const QHash<QString, QString>& preStagedFilesByRelPath = {},
                                    ModpackInstallResult* resultOut = nullptr);

    // Startup crash recovery for interrupted modpack installation journals (cache/journals/modpack-*.json).
    QVector<ModpackRecoveryReport> recoverInterruptedModpackInstalls();

    // Clean up temporary downloaded modpack archive staging safely without touching active operations or user profiles (§13).
    void cleanupDownloadedArchiveStaging(const QString& archivePath = QString());
    qint64 stagingDiskUsageBytes() const;
    int purgeAbandonedStaging(QStringList* removedNamesOut = nullptr);

    // Profile Export (§14): Native hikoLauncher (.hikoprofile.zip) and Modrinth (.mrpack)
    ProfileExportResult exportProfile(const QString& profileId, const ProfileExportOptions& options) const;

    // Modpack Provenance (§15)
    ModpackProvenanceRecord provenanceForProfile(const QString& profileId) const;
    bool isModpackManagedFile(const QString& profileId, const QString& relativePath) const;

    // Test-only fault injection hook ("Downloading", "ExtractingOverrides", "Publishing", or empty to disable)
    void setTestFailAtPhase(const QString& phase) { m_testFailPhase = phase; }

signals:
    void archiveDownloadProgress(const QString& label, const DownloadBatchProgress& progress);
    void archiveDownloadedAndInspected(const ModpackManifest& manifest, const QString& errorMessage);
    void curseForgeResolutionFinished(const ModpackManifest& resolvedManifest, bool ok, const QString& errorMessage);

    void modpackInstallStarted(const QString& profileName);
    void modpackInstallProgress(const QString& statusText, int percent, const DownloadBatchProgress& dlProgress);
    void modpackInstallFinished(const ModpackInstallResult& result);

    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private slots:
    void onArchiveDownloadFinished(const DownloadBatchResult& result);
    void onInstallDownloadsFinished(const DownloadBatchResult& result);

private:
    struct ModpackJournal {
        QString journalId;
        QString journalFilePath;
        QString stagedProfileId;
        QString stagingDir;
        QString phase; // Staging, Downloading, ExtractingOverrides, Publishing, Committed
        QString profileName;
    };

    bool writeModpackJournal(const ModpackJournal& j, QString* errorOut = nullptr) const;
    static bool readModpackJournal(const QString& path, ModpackJournal* out);
    void rollbackStagedModpack(const ModpackJournal& j);
    ModpackInstallResult finalizeStagedInstall(const ModpackManifest& manifest,
                                               const ModpackInstallOptions& options,
                                               ModpackJournal& journal,
                                               const QVector<ModpackFileEntry>& installedEntries,
                                               int skippedOptionalCount,
                                               qint64 downloadedBytes,
                                               qint64 elapsedMs);
    bool extractManifestOverrides(const ModpackManifest& manifest,
                                  const QString& destGameDir,
                                  int* extractedCountOut,
                                  QString* errorOut) const;
    bool saveModpackProvenance(const QString& profileId,
                               const ModpackManifest& manifest,
                               const QStringList& managedRelPaths) const;
    ProfileExportResult exportProfileNative(const GameProfile& profile, const ProfileExportOptions& options) const;
    ProfileExportResult exportProfileMrpack(const GameProfile& profile, const ProfileExportOptions& options) const;

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    InstalledContentService* m_contentService = nullptr;
    ContentBrowserManager* m_browser = nullptr;

    DownloadManager m_archiveDownloader;
    DownloadManager m_installDownloader;
    QNetworkAccessManager m_cfNam;

    // Active remote archive download state
    bool m_archiveDownloadActive = false;
    RemoteProjectSummary m_dlProject;
    RemoteVersionInfo m_dlVersion;
    QString m_dlArchivePath;
    QString m_dlArchiveStageDir;

    // Active staged modpack install state
    bool m_installActive = false;
    ModpackManifest m_activeManifest;
    ModpackInstallOptions m_activeOptions;
    ModpackJournal m_activeJournal;
    QVector<ModpackFileEntry> m_activeDownloadEntries;
    QVector<ModpackFileEntry> m_activeAllSelectedEntries;
    int m_activeSkippedOptional = 0;
    qint64 m_activeDownloadedBytes = 0;
    QElapsedTimer m_activeTimer;

    QString m_testFailPhase;
};

} // namespace hiko
