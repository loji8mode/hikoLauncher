#pragma once

#include "BackendBoundary.h"
#include "Models.h"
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
    explicit AppState(QObject* parent = nullptr);

    void loadSettings();
    void saveSettings();

    // System & Java
    const SystemProbeInfo& systemInfo() const { return m_systemInfo; }
    QVector<JavaRuntime>& javaRuntimes() { return m_javaRuntimes; }
    const QVector<JavaRuntime>& javaRuntimes() const { return m_javaRuntimes; }
    void rescanJava();

    // Offline simulation (§40)
    bool isOfflineMode() const { return m_offlineMode; }
    void setOfflineMode(bool offline);

    // Settings
    GlobalSettings& settings() { return m_settings; }
    const GlobalSettings& settings() const { return m_settings; }
    void notifySettingsChanged();

    // Accounts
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

    // Launch Targets (Instances + Ordinary MC Versions)
    QVector<LaunchTarget>& targets() { return m_targets; }
    const QVector<LaunchTarget>& targets() const { return m_targets; }
    QString selectedTargetId() const { return m_selectedTargetId; }
    LaunchTarget* selectedTarget();
    const LaunchTarget* selectedTarget() const;
    LaunchTarget* findTarget(const QString& id);
    void setSelectedTarget(const QString& id);
    QString addInstance(const LaunchTarget& inst);
    QString addProfile(const LaunchTarget& profile);
    void updateTarget(const LaunchTarget& updated);
    void renameTarget(const QString& id, const QString& newName);
    void setTargetIcon(const QString& id, const QString& iconKey);
    void setTargetCover(const QString& id, const QString& coverKey, const QString& coverPath = QString());
    void duplicateInstance(const QString& id);
    void removeTarget(const QString& id);
    void installTargetMock(const QString& id);

    // Content Installation & Installed Content Management (Browse)
    bool isProjectCompatibleWithProfile(const LaunchTarget* profile, const ContentProject& project) const;
    bool isProjectInstalledInProfile(const QString& profileId, const ContentProject& project, QString* installedVerOut = nullptr) const;
    QString installContentToProfile(const QString& profileId,
                                    const ContentProject& project,
                                    const QString& source = QString(),
                                    const QString& version = QString());
    void toggleInstalledContent(const QString& profileId, ContentType type, const QString& itemId);
    void removeInstalledContent(const QString& profileId, ContentType type, const QString& itemId);
    bool updateInstalledContentMock(const QString& profileId, ContentType type, const QString& itemId);
    int updateAllCompatibleContentMock(const QString& profileId, ContentType type);
    void changeInstalledContentVersionMock(const QString& profileId, ContentType type, const QString& itemId, const QString& newVersion);

    // Presets (reusable content collections)
    int applyPresetToProfileMock(const QString& presetId, const QString& profileId);
    QString createPresetFromProfile(const QString& profileId, const QString& presetName, const QStringList& selectedModIds = {});

    // Launch flow simulation (§10)
    LaunchPhase launchPhase() const { return m_launchPhase; }
    int launchProgress() const { return m_launchProgress; }
    QString launchStatusText() const { return m_launchStatusText; }
    QString launchErrorText() const { return m_launchErrorText; }
    void startMockLaunch();
    void cancelMockLaunch();
    void stopMockRunningGame();
    void triggerMockLaunchError();

    // Content Browser & Providers
    QVector<ContentProject>& contentProjects() { return m_contentProjects; }
    QVector<ProviderConfig>& providers() { return m_providers; }
    void notifyProvidersChanged();
    void resetProvidersToDefault();

    // Templates
    QVector<TemplateItem>& templates() { return m_templates; }
    void addTemplate(const TemplateItem& tpl);
    void updateTemplate(const TemplateItem& tpl);
    void removeTemplate(const QString& id);
    void duplicateTemplate(const QString& id);

    // Local Servers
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

    // Downloads & Tasks
    QVector<TaskItem>& tasks() { return m_tasks; }
    void addTask(const TaskItem& task);
    void pauseOrResumeTask(const QString& id);
    void cancelTask(const QString& id);
    void retryTask(const QString& id);
    void clearCompletedTasks();
    int activeTaskCount() const;

    // Backups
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
    SystemProbeInfo m_systemInfo;
    QVector<JavaRuntime> m_javaRuntimes;
    GlobalSettings m_settings;
    bool m_offlineMode = false;

    QVector<Account> m_accounts;
    QString m_activeAccountId;

    QVector<LaunchTarget> m_targets;
    QString m_selectedTargetId;

    LaunchPhase m_launchPhase = LaunchPhase::Idle;
    int m_launchProgress = 0;
    QString m_launchStatusText = "Ready (GUI Prototype)";
    QString m_launchErrorText;
    QTimer m_launchTimer;

    QVector<ContentProject> m_contentProjects;
    QVector<ProviderConfig> m_providers;
    QVector<TemplateItem> m_templates;
    QVector<LocalServer> m_servers;
    QVector<ServerResourceSample> m_serverHistory;
    QTimer m_serverMetricsTimer;
    void recordServerResourceSample(bool jitter = false);
    QVector<TaskItem> m_tasks;
    QVector<BackupItem> m_backups;
    QVector<LogEntry> m_logs;
};

} // namespace hiko
