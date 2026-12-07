#pragma once

#include "../core/DataPaths.h"
#include "../core/Database.h"
#include "../core/JavaRuntimeService.h"
#include "../core/LoaderMetadataService.h"
#include "../core/MinecraftVersionService.h"
#include "../core/SystemProbe.h"
#include "../core/ServerInstallerService.h"
#include "../core/ServerMetricsService.h"
#include "../core/ServerProcessManager.h"
#include "../core/ServerRepository.h"
#include "../core/ServerSupervisorProtocol.h"

#include <QHash>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <memory>

namespace hiko {

// Headless persistent dedicated server supervisor daemon (Milestone 4.2B, §§10-15).
// Owns Minecraft dedicated server QProcess instances independently of the launcher GUI,
// serves structured same-user SO_PEERCRED-authenticated Unix-domain socket IPC,
// and requires ZERO graphical display (no Qt6::Widgets / Qt6::Gui / X11).
class ServerSupervisorDaemon : public QObject {
    Q_OBJECT
public:
    explicit ServerSupervisorDaemon(const QString& customDataRoot = QString(),
                                    bool autoExitWhenIdle = true,
                                    int idleExitSeconds = 20,
                                    QObject* parent = nullptr);
    ~ServerSupervisorDaemon() override;

    bool start(QString* errorOut = nullptr);
    void shutdownGracefully(bool stopActiveServers = true);

    QString socketPath() const { return m_socketPath; }
    qint64 supervisorPid() const { return m_selfPid; }
    quint64 supervisorStartTimeTicks() const { return m_selfStartTimeTicks; }
    int runningServerCount() const;
    int connectedClientCount() const { return m_clients.size(); }

signals:
    void shutdownCompleted();

private:
    struct ClientConn {
        QLocalSocket* socket = nullptr;
        QByteArray recvBuffer;
        quint32 peerUid = 0;
        qint64 peerPid = 0;
    };

    void reloadPersistentState();
    void onNewConnection();
    void onClientReadyRead(QLocalSocket* sock);
    void onClientDisconnected(QLocalSocket* sock);
    void handleRequest(const QPointer<QLocalSocket>& sock, const QJsonObject& req);
    void sendFrame(QLocalSocket* sock, const QJsonObject& obj);
    void broadcastEvent(const QString& eventName, const QJsonObject& payload);
    void evaluateIdleExitTimer();
    QJsonObject buildServerSummaryJson(const QString& serverId) const;

    QString m_customDataRoot;
    bool m_autoExitWhenIdle = true;
    int m_idleExitSeconds = 20;

    DataPaths m_paths;
    Database m_database;
    SystemProbeInfo m_sysInfo;
    GlobalSettings m_settings;

    std::unique_ptr<MinecraftVersionService> m_versionService;
    std::unique_ptr<LoaderMetadataService> m_loaderMetaService;
    std::unique_ptr<JavaRuntimeService> m_javaService;
    std::unique_ptr<ServerRepository> m_serverRepo;
    std::unique_ptr<ServerInstallerService> m_serverInstaller;
    std::unique_ptr<ServerProcessManager> m_procMgr;
    std::unique_ptr<ServerMetricsService> m_metricsService;

    QString m_runtimeDir;
    QString m_socketPath;
    QString m_metaPath;
    std::unique_ptr<QLockFile> m_lockFile;
    QLocalServer m_server;
    QHash<QLocalSocket*, ClientConn> m_clients;
    QTimer m_idleExitTimer;

    qint64 m_selfPid = 0;
    quint64 m_selfStartTimeTicks = 0;
    QString m_startedAtUtc;
    bool m_shuttingDown = false;
};

} // namespace hiko
