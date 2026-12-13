#pragma once

#include "AccountRepository.h"
#include "ArchiveExtractor.h"
#include "CosmeticSyncBridge.h"
#include "DataPaths.h"
#include "DownloadManager.h"
#include "NetworkRetryPolicy.h"
#include "ForgeInstallerProcessor.h"
#include "JavaRuntimeService.h"
#include "LaunchConfig.h"
#include "LoaderMetadataService.h"
#include "MicrosoftAuthService.h"
#include "MinecraftLaunchBuilder.h"
#include "MinecraftMetadata.h"
#include "MinecraftVersionService.h"
#include "Models.h"
#include "ProfileRepository.h"
#include "SecretStore.h"
#include "VanillaSkinSessionService.h"

#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>

namespace hiko {

class LocalSkinService;
class InstalledContentService;

enum class LaunchWorkflowPhase {
    Idle = 0,
    Checking,
    WaitingForJava,
    Downloading,
    DownloadingLoader,
    PreparingInstaller,
    ProcessingLoader,
    Verifying,
    Preparing,
    Launching,
    Running,
    Error
};

struct LaunchProgressInfo {
    LaunchWorkflowPhase phase = LaunchWorkflowPhase::Idle;
    QString profileId;
    QString profileName;
    int percent = 0;            // 0..100
    QString statusText = "Ready";
    QString detailText;
    qint64 downloadedBytes = 0;
    qint64 totalBytes = 0;
    double bytesPerSecond = 0.0;
    int etaSeconds = -1;
    int completedFiles = 0;
    int totalFiles = 0;
    int skippedValidFiles = 0;
};

struct CrashDiagnosticReport {
    int exitCode = 0;
    bool crashed = false;
    QString category;           // e.g. "Incorrect Java Version", "Graphics Initialization Failure"
    QString summary;
    QString technicalDetails;
    QString crashReportPath;    // Path to newest file in <gameDir>/crash-reports/ if created
};

// Complete real Vanilla Minecraft installation, verification/repair, and QProcess
// launching orchestrator (Milestone 2.2, §5-§17).
class MinecraftLauncherService : public QObject {
    Q_OBJECT
public:
    explicit MinecraftLauncherService(const DataPaths* paths,
                                      ProfileRepository* profiles,
                                      AccountRepository* accounts,
                                      MinecraftVersionService* versions,
                                      LoaderMetadataService* loaderMeta,
                                      JavaRuntimeService* javaService,
                                      const GlobalSettings* settings,
                                      const SystemProbeInfo* sysInfo,
                                      QObject* parent = nullptr);
    ~MinecraftLauncherService() override;

    static CrashDiagnosticReport analyzeFailureOutput(int exitCode,
                                                      bool crashedExit,
                                                      const QStringList& recentLines,
                                                      const QString& gameDir,
                                                      const QDateTime& launchStartedUtc);

    void setOfflineMode(bool offline) { m_offlineMode = offline; }
    bool isOfflineMode() const { return m_offlineMode; }
    void setPendingQuickPlayMultiplayer(const QString& hostPort) { m_pendingQuickPlayMultiplayer = hostPort.trimmed(); }
    void setPendingQuickPlaySingleplayer(const QString& worldFolder) { m_pendingQuickPlaySingleplayer = worldFolder.trimmed(); }
    VanillaSkinSessionService& vanillaSkinSessionService() { return m_vanillaSkinSession; }
    const VanillaSkinSessionService& vanillaSkinSessionService() const { return m_vanillaSkinSession; }
    void setPendingMultiplayerSkinSync(const QString& cslRootUrl, const QString& uploadToken = QString()) {
        m_pendingSkinSyncUrl = cslRootUrl.trimmed();
        m_pendingSkinSyncToken = uploadToken.trimmed();
    }
    void setLocalSkinIntegration(LocalSkinService* skinService, InstalledContentService* contentService) {
        m_skinService = skinService;
        m_contentService = contentService;
    }
    void setMicrosoftAuthIntegration(MicrosoftAuthService* authService, SecretStore* secretStore) {
        m_msAuthService = authService;
        m_secretStore = secretStore;
    }
    void setPendingCosmeticSyncPeer(const CosmeticSyncPeerConfig& peerCfg) {
        m_pendingCosmeticPeer = peerCfg;
    }
    CosmeticSyncBridge* cosmeticSyncBridge() { return m_cosmeticBridge; }

    bool isBusy() const { return m_phase != LaunchWorkflowPhase::Idle && m_phase != LaunchWorkflowPhase::Error; }
    bool isRunningGame() const { return m_phase == LaunchWorkflowPhase::Launching || m_phase == LaunchWorkflowPhase::Running; }
    bool hasStartedGameProcess() const { return m_gameProcess != nullptr && m_gameProcess->state() == QProcess::Running; }
    int runningGameCount() const { return runningGameProfileIds().size(); }
    QStringList runningGameProfileIds() const;
    bool isProfileLockedByRunningClient(const QString& profileId) const;
    // Record/verify detached Minecraft clients across GUI exit & restart (HIKO-SEC-010)
    void recordDetachedClientLock(const QString& profileId, qint64 pid, quint64 startTimeTicks);
    QStringList detachedRunningProfileIds() const;
    QString activeProfileId() const { return m_activeProfileId; }
    const LaunchProgressInfo& progress() const { return m_progress; }
    const QVector<LogEntry>& gameLogsForProfile(const QString& profileId) const;
    QString latestLogPathForProfile(const QString& profileId) const;

    // One-click real Play (install/verify if needed, then launch)
    bool startInstallAndPlay(const QString& profileId, QString* immediateError = nullptr);
    // Targeted Verify / Repair without launching (never deletes worlds/mods/configs)
    bool startVerifyOrRepair(const QString& profileId, QString* immediateError = nullptr);

    void cancelActiveOperation();
    void stopRunningGame(bool forceKill = false);
    // Detach any running Minecraft client before GUI exit so it stays alive & connected (§12, §29).
    void detachRunningGameForGuiExit();

    // Pure disk-check helper (also unit-tested directly)
    static QVector<DownloadRequest> collectRequiredDownloads(const VersionPackageMetadata& meta,
                                                             const AssetIndexData& assetIndex,
                                                             const DataPaths& paths,
                                                             const PlatformRuleContext& ctx = PlatformRuleContext::currentLinux());

signals:
    void progressChanged(const LaunchProgressInfo& info);
    void javaInstallRequired(const QString& profileId, int recommendedMajor, const QString& reason);
    void gameProcessStarted(const QString& profileId, qint64 pid);
    void gameReadyConfirmed(const QString& profileId);
    void gameExited(const QString& profileId, const CrashDiagnosticReport& report);
    void repairFinished(const QString& profileId, bool ok, const QString& summary);
    void operationFailed(const QString& profileId, const QString& title, const QString& message);
    void gameLogAdded(const QString& profileId, const LogEntry& entry);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    bool beginWorkflow(const QString& profileId, bool launchAfterInstall, QString* immediateError);
    void stepLoadOrFetchVersionJson();
    void stepLoadOrFetchLoaderMetadata();
    void stepLoadOrFetchAssetIndex();
    void stepVerifyAndDownloadFiles();
    void stepRunInstallerProcessorsIfNeeded(const DownloadBatchResult& dlRes);
    void stepFinalizeInstallAndMaybeLaunch(const QString& summary);
    void stepPrepareAndLaunch();
    void launchGameProcess(const BuiltLaunchCommand& cmd);

    void setPhase(LaunchWorkflowPhase phase, const QString& statusText, int percent = 0, const QString& detail = QString());
    void failWorkflow(const QString& title, const QString& message, ProfileInstallState newState = ProfileInstallState::Failed);
    void appendGameOutputLine(const QString& rawLine, bool isStderr);
    void confirmGameReady();
    void closeGameLogFile();

    const DataPaths* m_paths = nullptr;
    ProfileRepository* m_profiles = nullptr;
    AccountRepository* m_accounts = nullptr;
    MinecraftVersionService* m_versions = nullptr;
    LoaderMetadataService* m_loaderMeta = nullptr;
    JavaRuntimeService* m_javaService = nullptr;
    const GlobalSettings* m_settings = nullptr;
    const SystemProbeInfo* m_sysInfo = nullptr;
    LocalSkinService* m_skinService = nullptr;
    InstalledContentService* m_contentService = nullptr;
    MicrosoftAuthService* m_msAuthService = nullptr;
    SecretStore* m_secretStore = nullptr;
    CosmeticSyncBridge* m_cosmeticBridge = nullptr;
    CosmeticSyncPeerConfig m_pendingCosmeticPeer;
    bool m_waitingForMsRefresh = false;

    QNetworkAccessManager m_nam;
    QPointer<RetryingHttpGet> m_metaGet;
    DownloadManager m_downloader;
    ForgeInstallerProcessor m_forgeProcessor;
    VanillaSkinSessionService m_vanillaSkinSession;

    bool m_offlineMode = false;
    QString m_pendingQuickPlayMultiplayer;
    QString m_pendingQuickPlaySingleplayer;
    QString m_pendingSkinSyncUrl;
    QString m_pendingSkinSyncToken;
    bool m_launchAfterInstall = true;
    bool m_cancelled = false;
    LaunchWorkflowPhase m_phase = LaunchWorkflowPhase::Idle;
    LaunchProgressInfo m_progress;

    QString m_activeProfileId;
    GameProfile m_activeProfileCopy;
    VersionPackageMetadata m_activeBaseVersionMeta;
    VersionPackageMetadata m_activeVersionMeta;
    bool m_hasActiveInstallerBundle = false;
    LoaderMetadataService::PreparedInstallerBundle m_activeInstallerBundle;
    DownloadBatchResult m_lastDownloadResult;
    AssetIndexData m_activeAssetIndex;
    EffectiveLaunchConfig m_activeEffectiveConfig;

    QPointer<QProcess> m_gameProcess;
    QFile m_gameLogFile;
    QDateTime m_launchStartUtc;
    QElapsedTimer m_installTimer;
    QTimer m_readinessFallbackTimer;
    bool m_readinessConfirmed = false;
    bool m_seenLwjglOrUser = false;
    bool m_stopRequested = false;

    // Stateful decoder for Mojang's Log4j2 XML log format (client-1.21.2.xml)
    QString m_xmlEventLevel;
    QString m_xmlEventThread;
    bool m_inXmlCdata = false;

    QHash<QString, QVector<LogEntry>> m_profileGameLogs;
    QStringList m_recentOutputLines;
    QVector<LogEntry> m_emptyLogs;
};

} // namespace hiko
