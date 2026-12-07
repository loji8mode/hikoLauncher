#include "ServerSupervisorClient.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QProcess>
#include <QThread>

namespace hiko {

ServerSupervisorClient::ServerSupervisorClient(const DataPaths* paths, QObject* parent)
    : QObject(parent), m_paths(paths) {
    connect(&m_socket, &QLocalSocket::readyRead, this, &ServerSupervisorClient::onSocketReadyRead);
    connect(&m_socket, &QLocalSocket::disconnected, this, &ServerSupervisorClient::onSocketDisconnected);
}

ServerSupervisorClient::~ServerSupervisorClient() {
    disconnectCleanly();
}

QString ServerSupervisorClient::locateSupervisorExecutable() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + "/hikoServerSupervisor",
        QDir::cleanPath(appDir + "/../bin/hikoServerSupervisor"),
        QStringLiteral("/usr/bin/hikoServerSupervisor"),
        QStringLiteral("/usr/local/bin/hikoServerSupervisor")
    };
    for (const QString& c : candidates) {
        const QFileInfo fi(c);
        if (fi.exists() && fi.isFile() && fi.isExecutable()) return fi.absoluteFilePath();
    }
    return {};
}

QString ServerSupervisorClient::socketPath() const {
    return m_paths ? ServerSupervisorProtocol::socketPathForDataRoot(m_paths->rootDir()) : QString();
}

bool ServerSupervisorClient::isConnected() const {
    return m_socket.state() == QLocalSocket::ConnectedState;
}

bool ServerSupervisorClient::connectToExisting(int timeoutMs, QString* errorOut) {
    if (isConnected()) return true;
    if (!m_paths) {
        if (errorOut) *errorOut = "DataPaths unavailable.";
        return false;
    }

    QString staleNote;
    if (ServerSupervisorProtocol::cleanupStaleSocketIfDead(m_paths->rootDir(), &staleNote) && !staleNote.isEmpty()) {
        emit logMessage(LogSeverity::Warning, "Supervisor", staleNote);
    }

    const QString sockPath = socketPath();
    if (!QFileInfo::exists(sockPath)) {
        if (errorOut) *errorOut = "No background server supervisor is currently running.";
        return false;
    }

    m_intentionalDisconnect = false;
    m_recvBuffer.clear();
    m_socket.connectToServer(sockPath);
    if (!m_socket.waitForConnected(qMax(200, timeoutMs))) {
        if (errorOut) *errorOut = "Failed connecting to supervisor socket: " + m_socket.errorString();
        m_socket.abort();
        return false;
    }

    QJsonObject pingData;
    if (!ping(&pingData, qMax(500, timeoutMs), errorOut)) {
        disconnectCleanly();
        return false;
    }

    m_supervisorPid = pingData.value("pid").toVariant().toLongLong();
    m_supervisorStartTicks = pingData.value("startTimeTicks").toString().toULongLong();
    m_supervisorStartedAt = pingData.value("startedAtUtc").toString();

    refreshActiveServers();
    emit connectedToSupervisor(m_supervisorPid, remoteRunningServerCount());
    emit logMessage(LogSeverity::Info, "Supervisor",
                    QString("Connected to hikoServerSupervisor (PID %1, %2 active server(s)).")
                        .arg(m_supervisorPid).arg(remoteRunningServerCount()));
    return true;
}

bool ServerSupervisorClient::ensureConnected(bool spawnIfNeeded,
                                             bool autoExitWhenIdle,
                                             int timeoutMs,
                                             QString* errorOut) {
    if (isConnected()) return true;
    if (connectToExisting(qMin(800, timeoutMs))) return true;
    if (!spawnIfNeeded) {
        if (errorOut) *errorOut = "Background server supervisor is not running.";
        return false;
    }

    const QString exe = locateSupervisorExecutable();
    if (exe.isEmpty()) {
        if (errorOut) *errorOut = "hikoServerSupervisor executable not found alongside hikoLauncher.";
        return false;
    }

    QStringList args;
    if (m_paths && !m_paths->rootDir().isEmpty()) {
        args << "--data-dir" << m_paths->rootDir();
    }
    if (!autoExitWhenIdle) {
        args << "--no-idle-exit";
    }

    qint64 spawnedPid = 0;
    if (!QProcess::startDetached(exe, args, QString(), &spawnedPid)) {
        if (errorOut) *errorOut = "Failed to spawn detached hikoServerSupervisor process.";
        return false;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < qMax(1000, timeoutMs)) {
        if (connectToExisting(400)) {
            return true;
        }
        QThread::msleep(60);
    }

    if (errorOut) *errorOut = "Timed out waiting for hikoServerSupervisor socket to become ready.";
    return false;
}

void ServerSupervisorClient::disconnectCleanly() {
    m_intentionalDisconnect = true;
    if (m_socket.state() != QLocalSocket::UnconnectedState) {
        m_socket.disconnectFromServer();
        if (m_socket.state() != QLocalSocket::UnconnectedState) {
            m_socket.waitForDisconnected(300);
        }
    }
    m_recvBuffer.clear();
    m_pendingResponses.clear();
    m_supervisorPid = 0;
    m_supervisorStartTicks = 0;
    m_supervisorStartedAt.clear();
}

bool ServerSupervisorClient::sendRequestSync(const QString& cmd,
                                             const QJsonObject& params,
                                             QJsonObject* dataOut,
                                             int timeoutMs,
                                             QString* errorOut) {
    if (!isConnected()) {
        if (errorOut) *errorOut = "Not connected to hikoServerSupervisor.";
        return false;
    }
    const QString reqId = QString("r-%1").arg(m_nextReqSeq++);
    const QJsonObject req = ServerSupervisorProtocol::makeRequest(reqId, cmd, params);
    const QByteArray wire = ServerSupervisorProtocol::encodeFrame(req);
    if (m_socket.write(wire) != wire.size()) {
        if (errorOut) *errorOut = "Failed writing IPC request to supervisor: " + m_socket.errorString();
        return false;
    }
    m_socket.flush();

    QElapsedTimer timer;
    timer.start();
    while (!m_pendingResponses.contains(reqId) && timer.elapsed() < qMax(200, timeoutMs)) {
        if (!isConnected()) {
            if (errorOut) *errorOut = "Supervisor disconnected while waiting for response to '" + cmd + "'.";
            return false;
        }
        if (m_socket.waitForReadyRead(100)) {
            onSocketReadyRead();
        }
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
    }

    if (!m_pendingResponses.contains(reqId)) {
        if (errorOut) *errorOut = QString("Timed out waiting for supervisor response to '%1'.").arg(cmd);
        return false;
    }

    const QJsonObject res = m_pendingResponses.take(reqId);
    if (!res.value("ok").toBool()) {
        if (errorOut) *errorOut = res.value("error").toString("Supervisor command failed.");
        return false;
    }
    if (dataOut) *dataOut = res.value("data").toObject();
    return true;
}

void ServerSupervisorClient::onSocketReadyRead() {
    constexpr qint64 kMaxRecvBufBytes = static_cast<qint64>(ServerSupervisorProtocol::kMaxFrameBytes) + 8;
    const qint64 remaining = kMaxRecvBufBytes - m_recvBuffer.size();
    if (remaining <= 0) {
        emit logMessage(LogSeverity::Warning, "Supervisor", "IPC receive buffer exceeded maximum frame limit; disconnecting.");
        m_socket.disconnectFromServer();
        return;
    }
    m_recvBuffer.append(m_socket.read(remaining));
    QVector<QJsonObject> frames;
    QString err;
    if (!ServerSupervisorProtocol::extractFrames(m_recvBuffer, frames, &err)) {
        emit logMessage(LogSeverity::Warning, "Supervisor", "IPC framing error: " + err);
        m_socket.disconnectFromServer();
        return;
    }
    for (const auto& f : frames) {
        handleIncomingFrame(f);
    }
}

void ServerSupervisorClient::onSocketDisconnected() {
    const bool unexpected = !m_intentionalDisconnect;
    m_recvBuffer.clear();
    m_supervisorPid = 0;
    m_supervisorStartTicks = 0;
    m_supervisorStartedAt.clear();

    const QStringList lostIds = m_remoteServers.keys();
    m_remoteServers.clear();
    if (unexpected) {
        emit logMessage(LogSeverity::Warning, "Supervisor",
                        "Disconnected unexpectedly from hikoServerSupervisor; active server states cleared until reconnection.");
        for (const QString& sid : lostIds) {
            emit remoteServerStateChanged(sid, DedicatedServerState::Stopped,
                                          "Lost connection to background supervisor");
        }
    }
    emit disconnectedFromSupervisor(unexpected);
}

void ServerSupervisorClient::parseAndStoreServerSummary(const QJsonObject& o) {
    const QString sid = o.value("serverId").toString();
    if (sid.isEmpty()) return;
    RemoteServerRuntimeInfo info;
    info.serverId = sid;
    info.state = static_cast<DedicatedServerState>(o.value("state").toInt());
    info.pid = o.value("pid").toVariant().toLongLong();
    info.startTimeTicks = o.value("startTimeTicks").toString().toULongLong();
    info.lastError = o.value("lastError").toString();
    info.skinSyncRunning = o.value("skinSyncRunning").toBool(false);
    info.skinSyncPort = o.value("skinSyncPort").toInt(0);
    info.skinSyncUrl = o.value("skinSyncUrl").toString();
    info.skinSyncCount = o.value("skinSyncCount").toInt(0);
    if (o.contains("metrics")) {
        info.metrics = ServerMetricsSnapshot::fromJson(o.value("metrics").toObject());
        info.metrics.hostedInBackground = true;
    }
    const bool active = (info.state == DedicatedServerState::Starting
                         || info.state == DedicatedServerState::Running
                         || info.state == DedicatedServerState::Stopping);
    if (active) {
        m_remoteServers[sid] = info;
    } else {
        m_remoteServers.remove(sid);
    }
}

void ServerSupervisorClient::handleIncomingFrame(const QJsonObject& frame) {
    const QString type = frame.value("type").toString();
    if (type == QStringLiteral("res")) {
        const QString id = frame.value("id").toString();
        if (!id.isEmpty()) m_pendingResponses.insert(id, frame);
        return;
    }
    if (type != QStringLiteral("evt")) return;

    const QString ev = frame.value("event").toString();
    const QJsonObject data = frame.value("data").toObject();
    const QString sid = data.value("serverId").toString();

    if (ev == QStringLiteral("server_started") || ev == QStringLiteral("server_state")) {
        parseAndStoreServerSummary(data);
        const auto st = static_cast<DedicatedServerState>(data.value("state").toInt());
        emit remoteServerStateChanged(sid, st, data.value("detail").toString());
        if (data.contains("metrics")) {
            auto snap = ServerMetricsSnapshot::fromJson(data.value("metrics").toObject());
            snap.hostedInBackground = true;
            emit remoteMetricsReceived(sid, snap, false, {});
        }
    } else if (ev == QStringLiteral("console_line")) {
        ServerConsoleLine line;
        line.timestamp = data.value("timestamp").toString();
        line.severity = static_cast<LogSeverity>(data.value("severity").toInt());
        line.text = data.value("text").toString();
        line.isStderr = data.value("isStderr").toBool();
        emit remoteConsoleLineReceived(sid, line);
    } else if (ev == QStringLiteral("metrics_update")) {
        auto snap = ServerMetricsSnapshot::fromJson(data.value("snapshot").toObject());
        snap.hostedInBackground = true;
        if (m_remoteServers.contains(sid)) {
            m_remoteServers[sid].metrics = snap;
            m_remoteServers[sid].pid = snap.pid;
            m_remoteServers[sid].startTimeTicks = snap.startTimeTicks;
        }
        emit remoteMetricsReceived(sid, snap, false, {});
    } else if (ev == QStringLiteral("server_stopped")) {
        m_remoteServers.remove(sid);
        emit remoteServerStopped(sid, data.value("exitCode").toInt(), data.value("crashed").toBool());
    } else if (ev == QStringLiteral("server_error")) {
        emit remoteServerError(sid, data.value("title").toString(), data.value("message").toString());
    }
}

bool ServerSupervisorClient::ping(QJsonObject* dataOut, int timeoutMs, QString* errorOut) {
    return sendRequestSync("ping", {}, dataOut, timeoutMs, errorOut);
}

bool ServerSupervisorClient::refreshActiveServers(QString* errorOut) {
    QJsonObject data;
    if (!sendRequestSync("list_servers", {}, &data, 3000, errorOut)) return false;

    m_remoteServers.clear();
    const QJsonArray arr = data.value("servers").toArray();
    for (const auto& v : arr) {
        const QJsonObject o = v.toObject();
        parseAndStoreServerSummary(o);
        const QString sid = o.value("serverId").toString();
        if (sid.isEmpty()) continue;

        // Reconnect bounded metric history & emit live state (§13)
        ServerMetricsSnapshot snap;
        QVector<ServerMetricPoint> hist;
        if (fetchMetricsAndHistory(sid, &snap, &hist)) {
            snap.hostedInBackground = true;
            if (m_remoteServers.contains(sid)) m_remoteServers[sid].metrics = snap;
            emit remoteMetricsReceived(sid, snap, true, hist);
        }
        emit remoteServerStateChanged(sid, static_cast<DedicatedServerState>(o.value("state").toInt()),
                                      "Reconnected to background supervisor");
    }
    return true;
}

bool ServerSupervisorClient::startServer(const QString& serverId, QString* errorOut) {
    QJsonObject data;
    const bool ok = sendRequestSync("start_server", {{"serverId", serverId}}, &data, 8000, errorOut);
    if (ok) parseAndStoreServerSummary(data);
    return ok;
}

bool ServerSupervisorClient::stopServer(const QString& serverId, QString* errorOut) {
    QJsonObject data;
    return sendRequestSync("stop_server", {{"serverId", serverId}}, &data, 5000, errorOut);
}

bool ServerSupervisorClient::forceStopServer(const QString& serverId, QString* errorOut) {
    QJsonObject data;
    return sendRequestSync("force_stop_server", {{"serverId", serverId}}, &data, 5000, errorOut);
}

bool ServerSupervisorClient::restartServer(const QString& serverId, QString* errorOut) {
    QJsonObject data;
    return sendRequestSync("restart_server", {{"serverId", serverId}}, &data, 5000, errorOut);
}

bool ServerSupervisorClient::sendCommand(const QString& serverId, const QString& command, QString* errorOut) {
    return sendRequestSync("send_command", {{"serverId", serverId}, {"command", command}}, nullptr, 3000, errorOut);
}

bool ServerSupervisorClient::sampleTps(const QString& serverId, QString* errorOut) {
    return sendRequestSync("sample_tps", {{"serverId", serverId}}, nullptr, 3000, errorOut);
}

bool ServerSupervisorClient::fetchConsoleHistory(const QString& serverId,
                                                 QVector<ServerConsoleLine>* linesOut,
                                                 int limit,
                                                 QString* errorOut) {
    QJsonObject data;
    if (!sendRequestSync("get_console", {{"serverId", serverId}, {"limit", limit}}, &data, 4000, errorOut)) {
        return false;
    }
    if (linesOut) {
        linesOut->clear();
        for (const auto& v : data.value("lines").toArray()) {
            const QJsonObject lo = v.toObject();
            ServerConsoleLine l;
            l.timestamp = lo.value("timestamp").toString();
            l.severity = static_cast<LogSeverity>(lo.value("severity").toInt());
            l.text = lo.value("text").toString();
            l.isStderr = lo.value("isStderr").toBool();
            linesOut->push_back(l);
        }
    }
    return true;
}

bool ServerSupervisorClient::fetchMetricsAndHistory(const QString& serverId,
                                                    ServerMetricsSnapshot* snapshotOut,
                                                    QVector<ServerMetricPoint>* historyOut,
                                                    QString* errorOut) {
    QJsonObject data;
    if (!sendRequestSync("get_metrics", {{"serverId", serverId}, {"includeHistory", historyOut != nullptr}},
                         &data, 4000, errorOut)) {
        return false;
    }
    if (snapshotOut) {
        *snapshotOut = ServerMetricsSnapshot::fromJson(data.value("snapshot").toObject());
        snapshotOut->hostedInBackground = true;
    }
    if (historyOut) {
        historyOut->clear();
        for (const auto& v : data.value("history").toArray()) {
            historyOut->push_back(ServerMetricPoint::fromJson(v.toObject()));
        }
    }
    return true;
}

bool ServerSupervisorClient::stopAllServers(int maxWaitMs, QString* errorOut) {
    return sendRequestSync("stop_all_servers", {{"maxWaitMs", maxWaitMs}}, nullptr, maxWaitMs + 5000, errorOut);
}

bool ServerSupervisorClient::shutdownSupervisor(bool stopServers, QString* errorOut) {
    const bool ok = sendRequestSync("shutdown_supervisor", {{"stopServers", stopServers}}, nullptr,
                                    stopServers ? 20000 : 3000, errorOut);
    if (ok) disconnectCleanly();
    return ok;
}

bool ServerSupervisorClient::hasRemoteServer(const QString& serverId) const {
    return m_remoteServers.contains(serverId);
}

RemoteServerRuntimeInfo ServerSupervisorClient::remoteServerInfo(const QString& serverId) const {
    return m_remoteServers.value(serverId);
}

QStringList ServerSupervisorClient::remoteActiveServerIds() const {
    return m_remoteServers.keys();
}

int ServerSupervisorClient::remoteRunningServerCount() const {
    return m_remoteServers.size();
}

} // namespace hiko
