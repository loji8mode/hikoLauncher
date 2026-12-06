#pragma once

#include "DataPaths.h"
#include "ServerMetricsService.h"
#include "ServerModels.h"
#include "ServerSupervisorProtocol.h"

#include <QHash>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>

namespace hiko {

struct RemoteServerRuntimeInfo {
    QString serverId;
    DedicatedServerState state = DedicatedServerState::Stopped;
    qint64 pid = 0;
    quint64 startTimeTicks = 0;
    QString lastError;
    ServerMetricsSnapshot metrics;
    bool skinSyncRunning = false;
    int skinSyncPort = 0;
    QString skinSyncUrl;
    int skinSyncCount = 0;
};

// Widget-free secure Unix-domain socket IPC client for hikoServerSupervisor (Milestone 4.2B, §§10-15).
class ServerSupervisorClient : public QObject {
    Q_OBJECT
public:
    explicit ServerSupervisorClient(const DataPaths* paths, QObject* parent = nullptr);
    ~ServerSupervisorClient() override;

    static QString locateSupervisorExecutable();

    bool isConnected() const;
    qint64 supervisorPid() const { return m_supervisorPid; }
    quint64 supervisorStartTimeTicks() const { return m_supervisorStartTicks; }
    QString supervisorStartedAtUtc() const { return m_supervisorStartedAt; }
    QString socketPath() const;

    // Discover & reconnect to an already-running supervisor without launching a new one (§13).
    bool connectToExisting(int timeoutMs = 1200, QString* errorOut = nullptr);
    // Ensure connected, launching detached hikoServerSupervisor on demand if requested (§10-11).
    bool ensureConnected(bool spawnIfNeeded,
                         bool autoExitWhenIdle = true,
                         int timeoutMs = 4000,
                         QString* errorOut = nullptr);
    // Disconnect cleanly WITHOUT stopping servers hosted by the supervisor (§12 Keep Running)!
    void disconnectCleanly();

    // Structured allowlisted IPC commands (request-ID matched, bounded timeout)
    bool ping(QJsonObject* dataOut = nullptr, int timeoutMs = 1500, QString* errorOut = nullptr);
    bool refreshActiveServers(QString* errorOut = nullptr);
    bool startServer(const QString& serverId, QString* errorOut = nullptr);
    bool stopServer(const QString& serverId, QString* errorOut = nullptr);
    bool forceStopServer(const QString& serverId, QString* errorOut = nullptr);
    bool restartServer(const QString& serverId, QString* errorOut = nullptr);
    bool sendCommand(const QString& serverId, const QString& command, QString* errorOut = nullptr);
    bool sampleTps(const QString& serverId, QString* errorOut = nullptr);
    bool fetchConsoleHistory(const QString& serverId,
                             QVector<ServerConsoleLine>* linesOut,
                             int limit = 500,
                             QString* errorOut = nullptr);
    bool fetchMetricsAndHistory(const QString& serverId,
                                ServerMetricsSnapshot* snapshotOut,
                                QVector<ServerMetricPoint>* historyOut,
                                QString* errorOut = nullptr);
    bool stopAllServers(int maxWaitMs = 15000, QString* errorOut = nullptr);
    bool shutdownSupervisor(bool stopServers, QString* errorOut = nullptr);

    // Cached authoritative remote runtime state (cleared immediately on disconnect!)
    bool hasRemoteServer(const QString& serverId) const;
    RemoteServerRuntimeInfo remoteServerInfo(const QString& serverId) const;
    QStringList remoteActiveServerIds() const;
    int remoteRunningServerCount() const;

signals:
    void connectedToSupervisor(qint64 pid, int recoveredActiveServers);
    void disconnectedFromSupervisor(bool unexpected);
    void remoteServerStateChanged(const QString& serverId, DedicatedServerState newState, const QString& detail);
    void remoteConsoleLineReceived(const QString& serverId, const ServerConsoleLine& line);
    void remoteMetricsReceived(const QString& serverId,
                               const ServerMetricsSnapshot& snapshot,
                               bool hasHistoryReplacement,
                               const QVector<ServerMetricPoint>& history);
    void remoteServerStopped(const QString& serverId, int exitCode, bool unexpectedCrash);
    void remoteServerError(const QString& serverId, const QString& title, const QString& message);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    bool sendRequestSync(const QString& cmd,
                         const QJsonObject& params,
                         QJsonObject* dataOut,
                         int timeoutMs,
                         QString* errorOut);
    void onSocketReadyRead();
    void onSocketDisconnected();
    void handleIncomingFrame(const QJsonObject& frame);
    void parseAndStoreServerSummary(const QJsonObject& o);

    const DataPaths* m_paths = nullptr;
    QLocalSocket m_socket;
    QByteArray m_recvBuffer;
    bool m_intentionalDisconnect = false;

    qint64 m_supervisorPid = 0;
    quint64 m_supervisorStartTicks = 0;
    QString m_supervisorStartedAt;

    quint64 m_nextReqSeq = 1;
    QHash<QString, QJsonObject> m_pendingResponses;
    QHash<QString, RemoteServerRuntimeInfo> m_remoteServers;
};

} // namespace hiko
