#pragma once

#include "AccountRepository.h"
#include "ContentBrowserManager.h"
#include "ContentUpdateService.h"
#include "DataPaths.h"
#include "Database.h"
#include "InstalledContentService.h"
#include "JavaInstallerService.h"
#include "JavaRuntimeService.h"
#include "LaunchConfig.h"
#include "LoaderMetadataService.h"
#include "LocalSkinService.h"
#include "MicrosoftAuthService.h"
#include "MinecraftLauncherService.h"
#include "MinecraftVersionService.h"
#include "Models.h"
#include "ModpackService.h"
#include "PresetService.h"
#include "ProfileRepository.h"
#include "SecretStore.h"
#include "ServerConfigService.h"
#include "ServerCompatibilityService.h"
#include "ServerInstallerService.h"
#include "ServerMetricsService.h"
#include "ServerProcessManager.h"
#include "ServerRepository.h"
#include "ServerSupervisorClient.h"
#include "SystemProbe.h"
#include "TaskManager.h"
#include "ZeroTierService.h"
#include "BackupService.h"
#include "LauncherUpdateService.h"

#include <QElapsedTimer>
#include <QObject>
#include <QSettings>
#include <QTimer>
#include <memory>

namespace hiko {

enum class LaunchPhase {
    Idle,
    Preparing,
    Launching,
    Running,
    Error
};

class AppState : public QObject {
    Q_OBJECT
public:
    explicit AppState(const QString& customDataRoot = QString(),
                      bool autoFetchMetadata = true,
                      QObject* parent = nullptr);

    void loadSettings();
    void saveSettings();

    // Real Persistent Storage & Services (Milestone 2.0)
    const DataPaths& dataPaths() const { return m_paths; }
    Database& database() { return m_database; }
    const Database& database() const { return m_database; }
    bool isDatabaseHealthy() const { return m_database.isOpen(); }
    QString databaseError() const { return m_databaseError; }

    ProfileRepository& profileRepository() { return m_profileRepo; }
    const ProfileRepository& profileRepository() const { return m_profileRepo; }

    AccountRepository& accountRepository() { return m_accountRepo; }
    const AccountRepository& accountRepository() const { return m_accountRepo; }

    SecretStore& secretStore() { return *m_secretStore; }
    const SecretStore& secretStore() const { return *m_secretStore; }

    MicrosoftAuthService& microsoftAuthService() { return *m_msAuthService; }
    const MicrosoftAuthService& microsoftAuthService() const { return *m_msAuthService; }

    MinecraftVersionService& versionService() { return m_versionService; }
    const MinecraftVersionService& versionService() const { return m_versionService; }

    LoaderMetadataService& loaderMetadataService() { return m_loaderMetaService; }
    const LoaderMetadataService& loaderMetadataService() const { return m_loaderMetaService; }

    JavaRuntimeService& javaService() { return m_javaService; }
    const JavaRuntimeService& javaService() const { return m_javaService; }

    JavaInstallerService& javaInstaller() { return m_javaInstaller; }
    const JavaInstallerService& javaInstaller() const { return m_javaInstaller; }

    MinecraftLauncherService& launcherService() { return m_launcherService; }
    const MinecraftLauncherService& launcherService() const { return m_launcherService; }

    InstalledContentService& installedContentService() { return m_contentService; }
    const InstalledContentService& installedContentService() const { return m_contentService; }

    // Real Unified Content Browser, Providers, Cache & Installer (Milestone 3.0)
    ContentBrowserManager& contentBrowserManager() { return *m_browserManager; }
    const ContentBrowserManager& contentBrowserManager() const { return *m_browserManager; }
    ContentProviderRegistry& providerRegistry() { return m_browserManager->registry(); }
    const ContentProviderRegistry& providerRegistry() const { return m_browserManager->registry(); }
    RemoteMediaCache& remoteMediaCache() { return m_browserManager->mediaCache(); }
    ContentInstallService& contentInstallService() { return m_browserManager->installService(); }
    ContentTransactionService& contentTransactionService() { return m_browserManager->transactionService(); }
    ContentUpdateService& contentUpdateService() { return *m_updateService; }
    const ContentUpdateService& contentUpdateService() const { return *m_updateService; }
    ModpackService& modpackService() { return *m_modpackService; }
    const ModpackService& modpackService() const { return *m_modpackService; }
    PresetService& presetService() { return *m_presetService; }
    const PresetService& presetService() const { return *m_presetService; }
    LocalSkinService& localSkinService() { return *m_skinService; }
    const LocalSkinService& localSkinService() const { return *m_skinService; }

    // Real Dedicated Local Minecraft Server Management (Milestone 4.0B)
    ServerRepository& serverRepository() { return *m_serverRepo; }
    const ServerRepository& serverRepository() const { return *m_serverRepo; }
    ServerInstallerService& serverInstaller() { return *m_serverInstaller; }
    const ServerInstallerService& serverInstaller() const { return *m_serverInstaller; }
    ServerProcessManager& serverProcessManager() { return *m_serverProcessManager; }
    const ServerProcessManager& serverProcessManager() const { return *m_serverProcessManager; }
    ServerMetricsService& serverMetricsService() { return *m_serverMetricsService; }
    const ServerMetricsService& serverMetricsService() const { return *m_serverMetricsService; }
    ServerSupervisorClient& serverSupervisorClient() { return *m_serverSupervisorClient; }
    const ServerSupervisorClient& serverSupervisorClient() const { return *m_serverSupervisorClient; }
    ZeroTierService& zeroTierService() { return m_zeroTierService; }
    const ZeroTierService& zeroTierService() const { return m_zeroTierService; }
    ServerCompatibilityService& serverCompatibilityService() { return *m_serverCompatService; }
    const ServerCompatibilityService& serverCompatibilityService() const { return *m_serverCompatService; }
    BackupService& backupService() { return *m_backupService; }
    const BackupService& backupService() const { return *m_backupService; }
    LauncherUpdateService& launcherUpdateService() { return *m_launcherUpdateService; }
    const LauncherUpdateService& launcherUpdateService() const { return *m_launcherUpdateService; }
    const QVector<DedicatedServerRecord>& dedicatedServers() const { return m_serverRepo->servers(); }
    void stopAllDedicatedServersGracefully(int maxWaitMs = 15000);

    // System & Real Java Runtimes (Milestone 2.1)
    const SystemProbeInfo& systemInfo() const { return m_systemInfo; }
    QVector<JavaRuntime>& javaRuntimes() { return m_javaService.runtimes(); }
    const QVector<JavaRuntime>& javaRuntimes() const { return m_javaService.runtimes(); }
    void rescanJava();
    bool addManualJava(const QString& executablePath, QString* errorOut = nullptr);
    bool setDefaultJavaPath(const QString& executablePath);
    bool removeManagedJava(const QString& runtimeId, QString* errorOut = nullptr);
    bool removeManualJava(const QString& runtimeId, QString* errorOut = nullptr);
    MinecraftJavaRequirement javaRequirementForProfile(const GameProfile& profile) const;
    EffectiveLaunchConfig resolveEffectiveLaunchConfig(const GameProfile& profile) const;

    // Offline mode (affects real MinecraftVersionService & Browse cache display)
    bool isOfflineMode() const { return m_offlineMode; }
    void setOfflineMode(bool offline);

    // Settings (QSettings — ordinary UI & global launch preferences)
    GlobalSettings& settings() { return m_settings; }
    const GlobalSettings& settings() const { return m_settings; }
    void notifySettingsChanged();

    // Pause non-essential visual timers when launcher window is hidden to system tray (§8).
    // Never suspends Minecraft/server process supervision, downloads, transactions, or logging.
    void setUiSuspendedForTray(bool suspended);
    bool isUiSuspendedForTray() const { return m_uiSuspendedForTray; }
    int activeTransactionCount() const;

    // Real Persistent Local Accounts (Milestone 2.1 — backed by SQLite AccountRepository)
    QVector<Account>& accounts() { return m_accountRepo.accounts(); }
    const QVector<Account>& accounts() const { return m_accountRepo.accounts(); }
    QString activeAccountId() const { return m_accountRepo.activeAccountId(); }
    const Account* activeAccount() const { return m_accountRepo.activeAccount(); }
    bool setActiveAccount(const QString& id);
    QString addLocalAccount(const QString& username,
                            const QString& avatarColor = QString(),
                            const QString& avatarPath = QString(),
                            QString* errorOut = nullptr);
    bool updateLocalAccount(const QString& id,
                            const QString& newUsername,
                            const QString& avatarColor,
                            const QString& avatarPath,
                            QString* errorOut = nullptr);
    bool renameAccount(const QString& id, const QString& newName, QString* errorOut = nullptr);
    bool removeAccount(const QString& id, QString* errorOut = nullptr);
    bool setDefaultAccount(const QString& id, QString* errorOut = nullptr);
    // Push an account's current skin (or reset/rename) to every running local server with skin sync enabled (Milestone 5.0A).
    int syncAccountSkinToRunningServers(const QString& accountId, const QString& previousUsername = QString());

    // Real Unified Profiles (backed by ProfileRepository / SQLite — §5, §11, §12, §13)
    QVector<LaunchTarget>& targets() { return m_profileRepo.profiles(); }
    const QVector<LaunchTarget>& targets() const { return m_profileRepo.profiles(); }

    // Active Home Launch Target (independent of Browse destination)
    QString selectedTargetId() const { return m_selectedTargetId; }
    LaunchTarget* selectedTarget();
    const LaunchTarget* selectedTarget() const;
    void setSelectedTarget(const QString& id);

    // Independent Browse Installation Destination (never changes Home launch target)
    QString browseTargetProfileId() const { return m_browseTargetId; }
    LaunchTarget* browseTargetProfile();
    const LaunchTarget* browseTargetProfile() const;
    void setBrowseTargetProfileId(const QString& id);

    LaunchTarget* findTarget(const QString& id);
    const LaunchTarget* findTarget(const QString& id) const;

    QString addInstance(const LaunchTarget& inst, QString* errorOut = nullptr);
    QString addProfile(const LaunchTarget& profile, bool selectAsLaunchTarget = true, QString* errorOut = nullptr);
    bool updateTarget(const LaunchTarget& updated, QString* errorOut = nullptr);
    bool renameTarget(const QString& id, const QString& newName, QString* errorOut = nullptr);
    bool setTargetIcon(const QString& id, const QString& iconKey, const QString& managedIconPath = QString(), QString* errorOut = nullptr);
    bool setTargetCover(const QString& id, const QString& coverKey, const QString& managedCoverPath = QString(), QString* errorOut = nullptr);
    QString duplicateInstance(const QString& id, const QString& newName = QString(), QString* errorOut = nullptr);
    bool removeTarget(const QString& id, bool deleteLocalFiles = false, QString* errorOut = nullptr);

    // Real Minecraft Installation & Launching
    LaunchPhase launchPhase() const { return m_launchPhase; }
    int launchProgress() const { return m_launchProgress; }
    QString launchStatusText() const { return m_launchStatusText; }
    QString launchErrorText() const { return m_launchErrorText; }
    bool startInstallAndPlay(const QString& profileId, QString* errorOut = nullptr);
    bool startVerifyOrRepair(const QString& profileId, QString* errorOut = nullptr);
    void cancelActiveLaunch();
    void stopRunningGame();

    // Real Dedicated Server Runtime Summary
    int runningServerCount() const;
    int totalAllocatedRunningServerRamMb() const;
    int totalRunningServerRamUsedMb() const;
    double totalRunningServerCpuPercent() const;
    const QVector<ServerResourceSample>& serverResourceHistory() const { return m_serverHistory; }
    bool canStartAnotherServer(const SystemProbeInfo& sys,
                               int runningCount,
                               ResourcePolicy policy,
                               QString* reasonOut) const;

    // Real Application-Wide Download & Task Queue (v0.5.2 — zero mock tasks!)
    TaskManager& taskManager() { return m_taskManager; }
    const TaskManager& taskManager() const { return m_taskManager; }
    void cancelTask(const QString& id) { m_taskManager.cancelTask(id); }
    void retryTask(const QString& id) { m_taskManager.retryTask(id); }
    void clearCompletedTasks() { m_taskManager.clearCompleted(); }
    int activeTaskCount() const { return m_taskManager.activeTaskCount(); }

    // Logs
    const QVector<LogEntry>& logs() const { return m_logs; }
    void addLog(LogSeverity sev, const QString& source, const QString& message);
    void clearLogs();

signals:
    void settingsChanged();
    void offlineModeChanged(bool offline);
    void accountsChanged();
    void javaRuntimesChanged();
    void targetsChanged();
    void selectionChanged(const QString& targetId);
    void browseTargetChanged(const QString& profileId);
    void installedContentChanged(const QString& profileId);
    void launchStateChanged();
    void providersChanged();
    void templatesChanged();
    void serversChanged();
    void serverMetricsUpdated();
    void tasksChanged();
    void backupsChanged();
    void logsChanged();
    void toastRequested(const QString& title, const QString& message);

private:
    std::unique_ptr<QSettings> createSettingsStore() const;
    void reconcileSelectionsAfterProfileRemoval(const QString& removedId);
    void recordServerResourceSample(bool jitter = false);

    bool m_useIsolatedSettingsFile = false;
    DataPaths m_paths;
    Database m_database;
    QString m_databaseError;
    ProfileRepository m_profileRepo;
    AccountRepository m_accountRepo;
    std::unique_ptr<LinuxSecretStore> m_secretStore;
    std::unique_ptr<MicrosoftAuthService> m_msAuthService;
    MinecraftVersionService m_versionService;
    LoaderMetadataService m_loaderMetaService;
    JavaRuntimeService m_javaService;
    JavaInstallerService m_javaInstaller;
    MinecraftLauncherService m_launcherService;
    InstalledContentService m_contentService;
    std::unique_ptr<ContentBrowserManager> m_browserManager;
    std::unique_ptr<ContentUpdateService> m_updateService;
    std::unique_ptr<ModpackService> m_modpackService;
    std::unique_ptr<PresetService> m_presetService;
    std::unique_ptr<LocalSkinService> m_skinService;
    std::unique_ptr<ServerRepository> m_serverRepo;
    std::unique_ptr<ServerInstallerService> m_serverInstaller;
    std::unique_ptr<ServerProcessManager> m_serverProcessManager;
    std::unique_ptr<ServerMetricsService> m_serverMetricsService;
    std::unique_ptr<ServerSupervisorClient> m_serverSupervisorClient;
    ZeroTierService m_zeroTierService;
    std::unique_ptr<ServerCompatibilityService> m_serverCompatService;
    std::unique_ptr<BackupService> m_backupService;
    std::unique_ptr<LauncherUpdateService> m_launcherUpdateService;
    QTimer m_scheduledBackupTimer;

    SystemProbeInfo m_systemInfo;
    GlobalSettings m_settings;
    bool m_offlineMode = false;
    bool m_uiSuspendedForTray = false;

    QString m_selectedTargetId;
    QString m_browseTargetId;

    LaunchPhase m_launchPhase = LaunchPhase::Idle;
    int m_launchProgress = 0;
    QString m_launchStatusText = "Ready";
    QString m_launchErrorText;

    TaskManager m_taskManager;
    QString m_activeMcTaskId;
    QString m_activeJavaTaskId;
    QElapsedTimer m_javaDlTimer;
    QString m_activeContentInstallTaskId;
    QString m_activeContentTxnTaskId;
    QString m_activeModpackTaskId;
    QString m_activeServerInstallTaskId;

    QVector<ServerResourceSample> m_serverHistory;
    QVector<LogEntry> m_logs;
};

} // namespace hiko
