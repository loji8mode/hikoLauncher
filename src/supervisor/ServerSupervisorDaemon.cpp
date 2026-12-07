#include "ServerSupervisorDaemon.h"

#include "../core/ServerConfigService.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QSettings>

namespace hiko {

ServerSupervisorDaemon::ServerSupervisorDaemon(const QString& customDataRoot,
                                               bool autoExitWhenIdle,
                                               int idleExitSeconds,
                                               QObject* parent)
    : QObject(parent),
      m_customDataRoot(customDataRoot),
      m_autoExitWhenIdle(autoExitWhenIdle),
      m_idleExitSeconds(qMax(2, idleExitSeconds)),
      m_paths(customDataRoot) {
    m_sysInfo = MockData::probeSystemReadOnly();
    m_idleExitTimer.setSingleShot(true);
    connect(&m_idleExitTimer, &QTimer::timeout, this, [this]() {
        if (m_autoExitWhenIdle && runningServerCount() == 0 && m_clients.isEmpty()) {
            shutdownGracefully(false);
        }
    });
}

ServerSupervisorDaemon::~ServerSupervisorDaemon() {
    if (!m_shuttingDown) {
        shutdownGracefully(true);
    }
}

void ServerSupervisorDaemon::reloadPersistentState() {
    // Reload global Java default setting so newly selected Java runtimes take effect immediately
    std::unique_ptr<QSettings> store;
    if (!m_customDataRoot.trimmed().isEmpty()) {
        store = std::make_unique<QSettings>(m_paths.rootDir() + "/settings.ini", QSettings::IniFormat);
    } else if (m_paths.isUsingLegacyDevRoot()) {
        store = std::make_unique<QSettings>("hikoLauncher-dev", "hikoLauncher-gui");
    } else {
        store = std::make_unique<QSettings>("hikoLauncher", "hikoLauncher");
    }
    m_settings.defaultJavaPath = store->value("java/defaultPath", QString()).toString();
    m_settings.autoSelectJava = store->value("java/autoSelect", true).toBool();

    if (m_database.isOpen()) {
        if (m_javaService) {
            m_javaService->loadFromDatabase();
            if (m_javaService->runtimes().isEmpty()) {
                m_javaService->scanNow();
            }
            m_javaService->applyDefaultFlag(m_settings.defaultJavaPath);
        }
        if (m_serverRepo) {
            m_serverRepo->loadAll();
        }
        if (m_versionService) {
            m_versionService->loadFromCache();
        }
    }
}

bool ServerSupervisorDaemon::start(QString* errorOut) {
    m_runtimeDir = ServerSupervisorProtocol::runtimeDirForDataRoot(m_paths.rootDir());
    m_socketPath = ServerSupervisorProtocol::socketPathForDataRoot(m_paths.rootDir());
    m_metaPath = ServerSupervisorProtocol::metadataFilePathForDataRoot(m_paths.rootDir());

    if (!ServerSupervisorProtocol::ensureSecureRuntimeDir(m_runtimeDir, errorOut)) {
        return false;
    }

    // Safely remove stale socket ONLY if previous supervisor is confirmed dead
    ServerSupervisorProtocol::cleanupStaleSocketIfDead(m_paths.rootDir());

    // Single-supervisor lock for this dataRoot (§11)
    m_lockFile = std::make_unique<QLockFile>(ServerSupervisorProtocol::lockFilePathForDataRoot(m_paths.rootDir()));
    m_lockFile->setStaleLockTime(0);
    if (!m_lockFile->tryLock(200)) {
        if (errorOut) *errorOut = "Another hikoServerSupervisor instance is already running for this data directory.";
        return false;
    }

    QString dbErr;
    if (!m_database.open(m_paths.databaseFilePath(), &dbErr)) {
        if (errorOut) *errorOut = "Supervisor failed opening SQLite database: " + dbErr;
        m_lockFile->unlock();
        return false;
    }

    m_versionService = std::make_unique<MinecraftVersionService>(&m_database, &m_paths, this);
    m_loaderMetaService = std::make_unique<LoaderMetadataService>(&m_paths, this);
    m_javaService = std::make_unique<JavaRuntimeService>(&m_database, &m_paths, this);
    m_serverRepo = std::make_unique<ServerRepository>(&m_database, &m_paths, this);
    m_serverInstaller = std::make_unique<ServerInstallerService>(
        &m_paths, m_serverRepo.get(), m_versionService.get(), m_loaderMetaService.get(),
        m_javaService.get(), &m_settings, this);
    m_procMgr = std::make_unique<ServerProcessManager>(
        &m_paths, m_serverRepo.get(), m_serverInstaller.get(), m_versionService.get(),
        m_javaService.get(), &m_settings, &m_sysInfo, this);
    m_metricsService = std::make_unique<ServerMetricsService>(m_serverRepo.get(), m_procMgr.get(), this);

    reloadPersistentState();

    // Wire real-time ServerProcessManager & ServerMetricsService events to IPC broadcasts
    connect(m_procMgr.get(), &ServerProcessManager::serverProcessStarted,
            this, [this](const QString& sid, qint64 pid, quint64 startTicks) {
        const auto* rec = m_serverRepo->findById(sid);
        int maxPlayers = 10;
        QString bindIp = rec ? rec->bindAddress : QStringLiteral("127.0.0.1");
        int port = rec ? rec->port : 25565;
        if (rec) {
            ServerPropertiesDocument doc;
            if (ServerConfigService::loadPropertiesFile(rec->runtimeDir, &doc)) {
                const auto cfg = doc.toConfig();
                maxPlayers = cfg.maxPlayers;
                if (!cfg.serverIp.isEmpty()) bindIp = cfg.serverIp;
                if (cfg.serverPort > 0) port = cfg.serverPort;
            }
        }
        m_metricsService->trackServerProcess(
            sid, pid, startTicks, DedicatedServerState::Starting,
            rec ? rec->minRamMb : 1024, rec ? rec->maxRamMb : 2048,
            maxPlayers, bindIp, port, rec ? rec->runtimeDir : QString(), false);
        // Mark as hosted in background for client-facing snapshots
        auto snap = m_metricsService->snapshotForServer(sid);
        snap.hostedInBackground = true;
        broadcastEvent("server_started", buildServerSummaryJson(sid));
        evaluateIdleExitTimer();
    });

    connect(m_procMgr.get(), &ServerProcessManager::serverStateChanged,
            this, [this](const QString& sid, DedicatedServerState st, const QString& detail) {
        m_metricsService->updateServerState(sid, st);
        QJsonObject pl = buildServerSummaryJson(sid);
        pl["detail"] = detail;
        broadcastEvent("server_state", pl);
        evaluateIdleExitTimer();
    });

    connect(m_procMgr.get(), &ServerProcessManager::consoleLineAdded,
            this, [this](const QString& sid, const ServerConsoleLine& line) {
        m_metricsService->ingestConsoleLine(sid, line.text);
        QJsonObject pl;
        pl["serverId"] = sid;
        pl["timestamp"] = line.timestamp;
        pl["severity"] = static_cast<int>(line.severity);
        pl["text"] = line.text;
        pl["isStderr"] = line.isStderr;
        broadcastEvent("console_line", pl);
    });

    connect(m_procMgr.get(), &ServerProcessManager::serverStopped,
            this, [this](const QString& sid, int exitCode, bool crashed) {
        m_metricsService->untrackServerProcess(
            sid, crashed ? DedicatedServerState::Failed : DedicatedServerState::Stopped);
        QJsonObject pl;
        pl["serverId"] = sid;
        pl["exitCode"] = exitCode;
        pl["crashed"] = crashed;
        broadcastEvent("server_stopped", pl);
        evaluateIdleExitTimer();
    });

    connect(m_procMgr.get(), &ServerProcessManager::serverError,
            this, [this](const QString& sid, const QString& title, const QString& message) {
        QJsonObject pl;
        pl["serverId"] = sid;
        pl["title"] = title;
        pl["message"] = message;
        broadcastEvent("server_error", pl);
    });

    connect(m_metricsService.get(), &ServerMetricsService::serverMetricsUpdated,
            this, [this](const QString& sid, const ServerMetricsSnapshot& snap) {
        if (m_clients.isEmpty()) return; // Avoid JSON serialization work when no GUI client is attached!
        ServerMetricsSnapshot out = snap;
        out.hostedInBackground = true;
        QJsonObject pl;
        pl["serverId"] = sid;
        pl["snapshot"] = out.toJson();
        broadcastEvent("metrics_update", pl);
    });

    // Listen on protected owner-only Unix-domain socket (§14)
    QLocalServer::removeServer(m_socketPath);
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server.listen(m_socketPath)) {
        if (errorOut) *errorOut = "Supervisor failed listening on Unix socket: " + m_server.errorString();
        m_lockFile->unlock();
        return false;
    }
    if (!ServerSupervisorProtocol::enforceSocketPermissions(m_socketPath, errorOut)) {
        m_server.close();
        m_lockFile->unlock();
        return false;
    }

    m_selfPid = QCoreApplication::applicationPid();
    const auto selfRd = ServerMetricsService::readLinuxProcessMetrics(m_selfPid, false, 0, nullptr);
    m_selfStartTimeTicks = selfRd.valid ? selfRd.startTimeTicks : 1;
    m_startedAtUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

    ServerSupervisorProtocol::SupervisorIdentity meta;
    meta.valid = true;
    meta.pid = m_selfPid;
    meta.startTimeTicks = m_selfStartTimeTicks;
    meta.protocolVersion = ServerSupervisorProtocol::kProtocolVersion;
    meta.startedAtUtc = m_startedAtUtc;
    meta.dataRoot = m_paths.rootDir();
    ServerSupervisorProtocol::writeSupervisorMetadata(m_metaPath, meta);

    connect(&m_server, &QLocalServer::newConnection, this, &ServerSupervisorDaemon::onNewConnection);
    evaluateIdleExitTimer();
    return true;
}

int ServerSupervisorDaemon::runningServerCount() const {
    return m_procMgr ? m_procMgr->runningServerCount() : 0;
}

void ServerSupervisorDaemon::evaluateIdleExitTimer() {
    if (!m_autoExitWhenIdle || m_shuttingDown) {
        m_idleExitTimer.stop();
        return;
    }
    if (runningServerCount() == 0 && m_clients.isEmpty()) {
        if (!m_idleExitTimer.isActive()) {
            m_idleExitTimer.start(m_idleExitSeconds * 1000);
        }
    } else {
        m_idleExitTimer.stop();
    }
}

void ServerSupervisorDaemon::onNewConnection() {
    while (m_server.hasPendingConnections()) {
        QLocalSocket* sock = m_server.nextPendingConnection();
        if (!sock) continue;

        if (m_clients.size() >= 32) {
            sock->disconnectFromServer();
            sock->deleteLater();
            continue;
        }

        quint32 peerUid = 0;
        qint64 peerPid = 0;
        QString authErr;
        if (!ServerSupervisorProtocol::verifyUnixPeerSameUser(sock->socketDescriptor(), &peerUid, &peerPid, &authErr)) {
            sock->disconnectFromServer();
            sock->deleteLater();
            continue;
        }

        ClientConn conn;
        conn.socket = sock;
        conn.peerUid = peerUid;
        conn.peerPid = peerPid;
        m_clients.insert(sock, conn);

        connect(sock, &QLocalSocket::readyRead, this, [this, sock]() { onClientReadyRead(sock); });
        connect(sock, &QLocalSocket::disconnected, this, [this, sock]() { onClientDisconnected(sock); });
        evaluateIdleExitTimer();
    }
}

void ServerSupervisorDaemon::onClientReadyRead(QLocalSocket* sock) {
    QPointer<QLocalSocket> guard(sock);
    auto it = m_clients.find(sock);
    if (it == m_clients.end()) return;

    // Bounded read prevents memory exhaustion before frame-length validation (HIKO-SEC-002 / 017)
    constexpr qint64 kMaxRecvBufBytes = static_cast<qint64>(ServerSupervisorProtocol::kMaxFrameBytes) + 8;
    const qint64 remaining = kMaxRecvBufBytes - it.value().recvBuffer.size();
    if (remaining <= 0) {
        sendFrame(sock, ServerSupervisorProtocol::makeResponse(QStringLiteral("frame-error"), false, {}, "IPC receive buffer limit exceeded."));
        sock->disconnectFromServer();
        return;
    }
    it.value().recvBuffer.append(sock->read(remaining));
    if (sock->bytesAvailable() > 0 && it.value().recvBuffer.size() >= kMaxRecvBufBytes) {
        sendFrame(sock, ServerSupervisorProtocol::makeResponse(QStringLiteral("frame-error"), false, {}, "IPC frame exceeds maximum allowed size."));
        sock->disconnectFromServer();
        return;
    }

    QVector<QJsonObject> frames;
    QString err;
    if (!ServerSupervisorProtocol::extractFrames(it.value().recvBuffer, frames, &err)) {
        sendFrame(sock, ServerSupervisorProtocol::makeResponse(QStringLiteral("frame-error"), false, {}, err));
        sock->disconnectFromServer();
        return;
    }
    // Never hold QHash iterator across handleRequest (which may pump processEvents and trigger disconnect!)
    for (const auto& frame : frames) {
        if (!guard || !m_clients.contains(sock)) break;
        handleRequest(guard, frame);
    }
}

void ServerSupervisorDaemon::onClientDisconnected(QLocalSocket* sock) {
    m_clients.remove(sock);
    sock->deleteLater();
    evaluateIdleExitTimer();
}

void ServerSupervisorDaemon::sendFrame(QLocalSocket* sock, const QJsonObject& obj) {
    if (!sock || sock->state() != QLocalSocket::ConnectedState) return;
    sock->write(ServerSupervisorProtocol::encodeFrame(obj));
    sock->flush();
}

void ServerSupervisorDaemon::broadcastEvent(const QString& eventName, const QJsonObject& payload) {
    if (m_clients.isEmpty()) return;
    const QByteArray bytes = ServerSupervisorProtocol::encodeFrame(
        ServerSupervisorProtocol::makeEvent(eventName, payload));
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.key() && it.key()->state() == QLocalSocket::ConnectedState) {
            it.key()->write(bytes);
            it.key()->flush();
        }
    }
}

QJsonObject ServerSupervisorDaemon::buildServerSummaryJson(const QString& serverId) const {
    QJsonObject o;
    o["serverId"] = serverId;
    const auto st = m_procMgr ? m_procMgr->serverState(serverId) : DedicatedServerState::Stopped;
    o["state"] = static_cast<int>(st);
    o["pid"] = m_procMgr ? m_procMgr->serverPid(serverId) : 0;
    o["startTimeTicks"] = QString::number(m_procMgr ? m_procMgr->serverStartTimeTicks(serverId) : 0ULL);
    o["lastError"] = m_procMgr ? m_procMgr->lastErrorForServer(serverId) : QString();
    if (m_procMgr) {
        const auto sss = m_procMgr->skinSyncStatus(serverId);
        o["skinSyncRunning"] = sss.running;
        o["skinSyncPort"] = sss.port;
        o["skinSyncUrl"] = sss.rootUrl;
        o["skinSyncCount"] = sss.skinCount;
    }
    if (m_metricsService) {
        auto snap = m_metricsService->snapshotForServer(serverId);
        snap.hostedInBackground = true;
        o["metrics"] = snap.toJson();
    }
    return o;
}

void ServerSupervisorDaemon::handleRequest(const QPointer<QLocalSocket>& sock, const QJsonObject& req) {
    if (!sock) return;
    const QString reqId = req.value("id").toString();
    QString valErr;
    if (!ServerSupervisorProtocol::validateRequest(req, &valErr)) {
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, false, {}, valErr));
        return;
    }

    const QString cmd = req.value("cmd").toString();
    const QJsonObject params = req.value("params").toObject();

    if (cmd == QStringLiteral("ping")) {
        QJsonObject data;
        data["pid"] = m_selfPid;
        data["startTimeTicks"] = QString::number(m_selfStartTimeTicks);
        data["startedAtUtc"] = m_startedAtUtc;
        data["protocolVersion"] = ServerSupervisorProtocol::kProtocolVersion;
        data["runningServerCount"] = runningServerCount();
        data["dataRoot"] = m_paths.rootDir();
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, true, data));
        return;
    }

    if (cmd == QStringLiteral("list_servers")) {
        QJsonArray arr;
        const auto activeIds = m_procMgr->activeServerIds();
        for (const QString& sid : activeIds) {
            arr.append(buildServerSummaryJson(sid));
        }
        QJsonObject data;
        data["servers"] = arr;
        data["supervisorPid"] = m_selfPid;
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, true, data));
        return;
    }

    if (cmd == QStringLiteral("start_server")) {
        reloadPersistentState();
        const QString sid = params.value("serverId").toString();
        QString err;
        const bool ok = m_procMgr->startServer(sid, &err);
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, ok, buildServerSummaryJson(sid), err));
        return;
    }

    if (cmd == QStringLiteral("stop_server")) {
        const QString sid = params.value("serverId").toString();
        QString err;
        const bool ok = m_procMgr->stopServer(sid, &err);
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, ok, buildServerSummaryJson(sid), err));
        return;
    }

    if (cmd == QStringLiteral("force_stop_server")) {
        const QString sid = params.value("serverId").toString();
        QString err;
        const bool ok = m_procMgr->forceKillServer(sid, &err);
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, ok, buildServerSummaryJson(sid), err));
        return;
    }

    if (cmd == QStringLiteral("restart_server")) {
        reloadPersistentState();
        const QString sid = params.value("serverId").toString();
        QString err;
        const bool ok = m_procMgr->restartServer(sid, &err);
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, ok, buildServerSummaryJson(sid), err));
        return;
    }

    if (cmd == QStringLiteral("send_command")) {
        const QString sid = params.value("serverId").toString();
        const QString line = params.value("command").toString();
        QString err;
        const bool ok = m_procMgr->sendCommand(sid, line, &err);
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, ok, {}, err));
        return;
    }

    if (cmd == QStringLiteral("sample_tps")) {
        const QString sid = params.value("serverId").toString();
        QString err;
        const bool ok = m_procMgr->requestTpsSample(sid, &err);
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, ok, {}, err));
        return;
    }

    if (cmd == QStringLiteral("get_console")) {
        const QString sid = params.value("serverId").toString();
        const int limit = qBound(1, params.value("limit").toInt(500), ServerProcessManager::kMaxConsoleLines);
        const auto& all = m_procMgr->consoleLines(sid);
        const int startIdx = qMax(0, static_cast<int>(all.size()) - limit);
        QJsonArray lines;
        for (int i = startIdx; i < all.size(); ++i) {
            QJsonObject lo;
            lo["timestamp"] = all[i].timestamp;
            lo["severity"] = static_cast<int>(all[i].severity);
            lo["text"] = all[i].text;
            lo["isStderr"] = all[i].isStderr;
            lines.append(lo);
        }
        QJsonObject data;
        data["serverId"] = sid;
        data["lines"] = lines;
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, true, data));
        return;
    }

    if (cmd == QStringLiteral("get_metrics")) {
        const QString sid = params.value("serverId").toString();
        const bool incHist = params.value("includeHistory").toBool(false);
        auto snap = m_metricsService->snapshotForServer(sid);
        snap.hostedInBackground = true;
        QJsonObject data;
        data["serverId"] = sid;
        data["snapshot"] = snap.toJson();
        if (incHist) {
            // Keep IPC response comfortably bounded (send up to latest 900 pts = 15m; 1h stays within 1 MiB)
            const auto hist = m_metricsService->fullHistoryForServer(sid);
            const int startIdx = qMax(0, static_cast<int>(hist.size()) - 900);
            QJsonArray hArr;
            for (int i = startIdx; i < hist.size(); ++i) hArr.append(hist[i].toJson());
            data["history"] = hArr;
        }
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, true, data));
        return;
    }

    if (cmd == QStringLiteral("stop_all_servers")) {
        const int maxWaitMs = qBound(1000, params.value("maxWaitMs").toInt(15000), 30000);
        m_procMgr->stopAllServersGracefully(maxWaitMs);
        if (sock) sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, true));
        return;
    }

    if (cmd == QStringLiteral("shutdown_supervisor")) {
        const bool stopServers = params.value("stopServers").toBool(false);
        if (!stopServers && runningServerCount() > 0) {
            sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(
                reqId, false, {}, "Refusing supervisor shutdown while servers are running (pass stopServers=true to stop them gracefully first)."));
            return;
        }
        sendFrame(sock.data(), ServerSupervisorProtocol::makeResponse(reqId, true));
        QTimer::singleShot(50, this, [this, stopServers]() { shutdownGracefully(stopServers); });
        return;
    }
}

void ServerSupervisorDaemon::shutdownGracefully(bool stopActiveServers) {
    if (m_shuttingDown) return;
    m_shuttingDown = true;
    m_idleExitTimer.stop();

    if (stopActiveServers && m_procMgr) {
        m_procMgr->stopAllServersGracefully(15000);
    }

    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.key()) it.key()->disconnectFromServer();
    }
    m_clients.clear();
    m_server.close();
    if (!m_socketPath.isEmpty()) QFile::remove(m_socketPath);
    if (!m_metaPath.isEmpty()) QFile::remove(m_metaPath);
    if (m_lockFile) m_lockFile->unlock();

    emit shutdownCompleted();
}

} // namespace hiko
