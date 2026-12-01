#pragma once

#include "BackendBoundary.h"
#include "DataPaths.h"
#include "Database.h"
#include "MinecraftVersionService.h"
#include "Models.h"
#include "ProfileRepository.h"

#include <QObject>
#include <QTimer>

namespace hiko {

enum class LaunchPhase {
    Idle,
    Preparing,
    Launching,
    Running,
    Error
};

class AppState : public QObject, public ILaunchBackend, public ILocalServerBackend {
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

    MinecraftVersionService& versionService() { return m_versionService; }
    const MinecraftVersionService& versionService() const { return m_versionService; }

    // System & Java
    const SystemProbeInfo& systemInfo() const { return m_systemInfo; }
    QVector<JavaRuntime>& javaRuntimes() { return m_javaRuntimes; }
    const QVector<JavaRuntime>& javaRuntimes() const { return m_javaRuntimes; }
    void rescanJava();

    // Offline mode (affects real MinecraftVersionService & Browse cache display)
    bool isOfflineMode() const { return m_offlineMode; }
    void setOfflineMode(bool offline);

    // Settings (QSettings — ordinary UI preferences)
    GlobalSettings& settings() { return m_settings; }
    const GlobalSettings& settings() const { return m_settings; }
    void notifySettingsChanged();

    // Accounts (Remaining Mock)
    QVector<Account>& accounts() { return m_accounts; }
    const QVector<Account>& accounts() const { return m_accounts; }
    QString activeAccountId() const { return m_activeAccountId; }
    const Account* activeAccount() const;
    void setActiveAccount(const QString& id);
    void addLocalAccount(const QString& username);
    void addMockMicrosoftAccount(const QString& username);
    void renameAccount(const QString& id, const QString& newName);
    void removeAccount(const QString& id);
    void setDefaultAccount(const QString& id);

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

    // Launch flow status (Honest Milestone 2.0: launching/installing not yet implemented)
    LaunchPhase launchPhase() const { return m_launchPhase; }
    int launchProgress() const { return m_launchProgress; }
    QString launchStatusText() const { return m_launchStatusText; }
    QString launchErrorText() const { return m_launchErrorText; }
    void cancelMockLaunch();
    void stopMockRunningGame();

    // Content Browser & Providers (Remaining Mock catalog, reads real profiles)
    QVector<ContentProject>& contentProjects() { return m_contentProjects; }
    QVector<ProviderConfig>& providers() { return m_providers; }
    void notifyProvidersChanged();
    void resetProvidersToDefault();
    bool isProjectCompatibleWithProfile(const LaunchTarget* profile, const ContentProject& project) const;
    bool isProjectInstalledInProfile(const QString& profileId, const ContentProject& project, QString* installedVerOut = nullptr) const;

    // Presets (Remaining Mock)
    QVector<TemplateItem>& templates() { return m_templates; }
    void addTemplate(const TemplateItem& tpl);
    void updateTemplate(const TemplateItem& tpl);
    void removeTemplate(const QString& id);
    void duplicateTemplate(const QString& id);
    QString createPresetFromProfile(const QString& profileId, const QString& presetName, const QStringList& selectedModIds = {});

    // Local Servers (Remaining Mock, reads real profiles as source options)
    QVector<LocalServer>& servers() { return m_servers; }
    const QVector<LocalServer>& servers() const { return m_servers; }
    LocalServer* findServer(const QString& id);
    int runningServerCount() const;
    int totalAllocatedRunningServerRamMb() const;
    int totalRunningServerRamUsedMb() const;
    double totalRunningServerCpuPercent() const;
    const QVector<ServerResourceSample>& serverResourceHistory() const { return m_serverHistory; }
    bool canStartAnotherServer(const SystemProbeInfo& sys,
                               int runningCount,
                               ResourcePolicy policy,
                               QString* reasonOut) const override;
    QString addServer(const LocalServer& srv);
    void updateServer(const LocalServer& srv);
    void duplicateServer(const QString& id);
    void removeServer(const QString& id);
    bool startServerMock(const QString& id, QString* refusalReason = nullptr);
    void stopServerMock(const QString& id);
    void restartServerMock(const QString& id);
    void stopAllServersMock();
    void appendServerConsoleCommand(const QString& id, const QString& cmd);

    // Downloads & Tasks (Remaining Mock)
    QVector<TaskItem>& tasks() { return m_tasks; }
    void addTask(const TaskItem& task);
    void pauseOrResumeTask(const QString& id);
    void cancelTask(const QString& id);
    void retryTask(const QString& id);
    void clearCompletedTasks();
    int activeTaskCount() const;

    // Backups (Remaining Mock)
    QVector<BackupItem>& backups() { return m_backups; }
    void addBackup(const BackupItem& b);
    void removeBackup(const QString& id);

    // Logs
    const QVector<LogEntry>& logs() const { return m_logs; }
    void addLog(LogSeverity sev, const QString& source, const QString& message);
    void clearLogs();

signals:
    void settingsChanged();
    void offlineModeChanged(bool offline);
    void accountsChanged();
    void targetsChanged();
    void selectionChanged(const QString& targetId);
    void browseTargetChanged(const QString& profileId);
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
    void reconcileSelectionsAfterProfileRemoval(const QString& removedId);
    void recordServerResourceSample(bool jitter = false);

    DataPaths m_paths;
    Database m_database;
    QString m_databaseError;
    ProfileRepository m_profileRepo;
    MinecraftVersionService m_versionService;

    SystemProbeInfo m_systemInfo;
    QVector<JavaRuntime> m_javaRuntimes;
    GlobalSettings m_settings;
    bool m_offlineMode = false;

    QVector<Account> m_accounts;
    QString m_activeAccountId;

    QString m_selectedTargetId;
    QString m_browseTargetId;

    LaunchPhase m_launchPhase = LaunchPhase::Idle;
    int m_launchProgress = 0;
    QString m_launchStatusText = "Ready";
    QString m_launchErrorText;

    QVector<ContentProject> m_contentProjects;
    QVector<ProviderConfig> m_providers;
    QVector<TemplateItem> m_templates;
    QVector<LocalServer> m_servers;
    QVector<ServerResourceSample> m_serverHistory;
    QTimer m_serverMetricsTimer;
    QVector<TaskItem> m_tasks;
    QVector<BackupItem> m_backups;
    QVector<LogEntry> m_logs;
};

} // namespace hiko
