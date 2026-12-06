#pragma once

#include "DataPaths.h"
#include "JavaRuntimeService.h"
#include "MinecraftVersionService.h"
#include "ServerInstallerService.h"
#include "ServerModels.h"
#include "ServerRepository.h"
#include "ServerSkinSyncService.h"

#include <QFile>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <memory>

namespace hiko {

class ServerSupervisorClient;

// Real multi-server QProcess lifecycle manager, interactive console, readiness detector,
// background supervisor delegation bridge, and running-server lock coordinator.
class ServerProcessManager : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxConsoleLines = 1500;
    static constexpr int kGracefulStopTimeoutMs = 30000;

    explicit ServerProcessManager(const DataPaths* paths,
                                  ServerRepository* repo,
                                  ServerInstallerService* installer,
                                  MinecraftVersionService* versionService,
                                  JavaRuntimeService* javaService,
                                  const GlobalSettings* settings,
                                  const SystemProbeInfo* sysInfo,
                                  QObject* parent = nullptr);
    ~ServerProcessManager() override;

    // Pure deterministic helpers (unit-tested directly)
    static ServerLaunchCommand buildLaunchCommand(const DedicatedServerRecord& server,
                                                  const QVector<JavaRuntime>& javaRuntimes,
                                                  const MinecraftJavaRequirement& javaReq,
                                                  const QString& globalDefaultJavaPath,
                                                  int totalSystemRamMb = 16384);
    static bool isServerReadyLogLine(const QString& line);
    static bool sanitizeConsoleCommand(const QString& rawInput, QString* cleanedOut, QString* errorOut = nullptr);

    void setSupervisorClient(ServerSupervisorClient* supervisor);
    ServerSupervisorClient* supervisorClient() const { return m_supervisor; }
    bool isServerHostedInBackground(const QString& serverId) const;
    int backgroundHostedServerCount() const;
    int localInProcessServerCount() const;

    DedicatedServerState serverState(const QString& serverId) const;
    bool isServerRunningOrBusy(const QString& serverId) const;
    bool isServerLocked(const QString& serverId) const;
    int runningServerCount() const; // Starting + Running + Stopping
    int readyServerCount() const;   // Strictly Running
    QStringList activeServerIds() const;
    QString lastErrorForServer(const QString& serverId) const;
    qint64 serverPid(const QString& serverId) const;
    quint64 serverStartTimeTicks(const QString& serverId) const;
    ServerSkinSyncStatus skinSyncStatus(const QString& serverId) const;
    ServerSkinSyncService& localSkinSyncService() { return m_skinSync; }

    const QVector<ServerConsoleLine>& consoleLines(const QString& serverId) const;
    QString consoleLogFilePath(const QString& serverId) const;
    void clearConsoleDisplay(const QString& serverId);

    bool startServer(const QString& serverId, QString* errorOut = nullptr);
    bool stopServer(const QString& serverId, QString* errorOut = nullptr);
    bool forceKillServer(const QString& serverId, QString* errorOut = nullptr);
    bool restartServer(const QString& serverId, QString* errorOut = nullptr);
    bool sendCommand(const QString& serverId, const QString& rawCommand, QString* errorOut = nullptr);
    bool requestTpsSample(const QString& serverId, QString* errorOut = nullptr);

    // Graceful shutdown of all active dedicated servers (used only after explicit user confirmation on quit).
    void stopAllServersGracefully(int maxWaitMs = 15000);

signals:
    void serverStateChanged(const QString& serverId, DedicatedServerState newState, const QString& detail);
    void serverProcessStarted(const QString& serverId, qint64 pid, quint64 startTimeTicks);
    void consoleLineAdded(const QString& serverId, const ServerConsoleLine& line);
    void serverReady(const QString& serverId);
    void serverStopped(const QString& serverId, int exitCode, bool unexpectedCrash);
    void serverError(const QString& serverId, const QString& title, const QString& message);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    struct RunningHandle {
        QString serverId;
        QString serverName;
        QString runtimeDir;
        DedicatedServerState state = DedicatedServerState::Stopped;
        qint64 pid = 0;
        quint64 startTimeTicks = 0;
        QPointer<QProcess> process;
        QFile logFile;
        bool stopRequested = false;
        bool forceKillRequested = false;
        bool restartPending = false;
        QTimer gracefulStopTimer;
    };

    void appendConsoleLine(const QString& serverId, const QString& rawText, bool isStderr, LogSeverity* sevOverride = nullptr);
    void setRuntimeState(const QString& serverId, DedicatedServerState state, const QString& detail = QString());

    const DataPaths* m_paths = nullptr;
    ServerRepository* m_repo = nullptr;
    ServerInstallerService* m_installer = nullptr;
    MinecraftVersionService* m_versions = nullptr;
    JavaRuntimeService* m_javaService = nullptr;
    const GlobalSettings* m_settings = nullptr;
    const SystemProbeInfo* m_sysInfo = nullptr;
    ServerSupervisorClient* m_supervisor = nullptr;

    QHash<QString, std::shared_ptr<RunningHandle>> m_handles;
    QHash<QString, QVector<ServerConsoleLine>> m_consoleBuffers;
    QHash<QString, QString> m_lastErrors;
    QVector<ServerConsoleLine> m_emptyConsole;
    ServerSkinSyncService m_skinSync;
};

} // namespace hiko
