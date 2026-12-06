#include "ServerSkinSyncService.h"
#include "DataPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUrl>

namespace hiko {

ServerSkinSyncService::ServerSkinSyncService(QObject* parent)
    : QObject(parent) {}

ServerSkinSyncService::~ServerSkinSyncService() {
    stopAll();
}

bool ServerSkinSyncService::isValidSkinUsername(const QString& username) {
    static const QRegularExpression rx(QStringLiteral("^[A-Za-z0-9_]{1,32}$"));
    return rx.match(username).hasMatch();
}

bool ServerSkinSyncService::isValidSha256Hex(const QString& sha256) {
    static const QRegularExpression rx(QStringLiteral("^[0-9a-f]{64}$"));
    return rx.match(sha256).hasMatch();
}

bool ServerSkinSyncService::isValidOwnerAccountId(const QString& accountId) {
    static const QRegularExpression rx(QStringLiteral("^[A-Za-z0-9._-]{1,80}$"));
    return rx.match(accountId).hasMatch();
}

bool ServerSkinSyncService::constantTimeEquals(const QByteArray& a, const QByteArray& b) {
    if (a.isEmpty() || b.isEmpty() || a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    }
    return diff == 0;
}

QByteArray ServerSkinSyncService::buildExtraListJson(const QString& serverName, const QString& cslRootUrl) {
    QString cleanRoot = cslRootUrl.trimmed();
    if (!cleanRoot.endsWith('/')) cleanRoot += '/';
    QJsonObject obj;
    obj["name"] = QString("hikoLauncher-%1").arg(serverName.trimmed().isEmpty() ? QStringLiteral("Server") : serverName.trimmed());
    obj["type"] = "CustomSkinAPI";
    obj["root"] = cleanRoot;
    return QJsonDocument(obj).toJson(QJsonDocument::Indented);
}

QVector<SynchronizedSkinRecord> ServerSkinSyncService::loadRegistryFromDisk(const QString& serverRootDir) {
    QVector<SynchronizedSkinRecord> out;
    const QString regPath = serverRootDir + "/skin_sync/registry.json";
    QFile f(regPath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return out;
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return out;
    const QJsonArray arr = doc.object().value("skins").toArray();
    for (const auto& v : arr) {
        const QJsonObject o = v.toObject();
        SynchronizedSkinRecord r;
        r.username = o.value("username").toString();
        r.ownerAccountId = o.value("ownerAccountId").toString();
        r.model = (o.value("model").toString().compare("slim", Qt::CaseInsensitive) == 0)
                      ? SkinModel::Slim
                      : SkinModel::Classic;
        r.sha256 = o.value("sha256").toString().toLower();
        r.updatedAt = o.value("updatedAt").toString();
        if (isValidSkinUsername(r.username) && isValidSha256Hex(r.sha256)) {
            const QString texPath = serverRootDir + "/skin_sync/textures/" + r.sha256 + ".png";
            if (QFileInfo::exists(texPath)) {
                out.push_back(r);
            }
        }
    }
    return out;
}

bool ServerSkinSyncService::loadEndpointStore(ServerEndpoint& ep) const {
    ep.recordsByLowerUser.clear();
    for (const auto& r : loadRegistryFromDisk(ep.serverRootDir)) {
        ep.recordsByLowerUser.insert(r.username.toLower(), r);
    }
    return true;
}

bool ServerSkinSyncService::saveEndpointStore(const ServerEndpoint& ep, QString* errorOut) const {
    if (!QDir().mkpath(ep.storeDir) || !QDir().mkpath(ep.texturesDir)) {
        if (errorOut) *errorOut = "Failed creating server skin_sync directories.";
        return false;
    }
    QJsonArray arr;
    for (auto it = ep.recordsByLowerUser.constBegin(); it != ep.recordsByLowerUser.constEnd(); ++it) {
        const auto& r = it.value();
        QJsonObject o;
        o["username"] = r.username;
        o["ownerAccountId"] = r.ownerAccountId;
        o["model"] = (r.model == SkinModel::Slim) ? QStringLiteral("slim") : QStringLiteral("default");
        o["sha256"] = r.sha256;
        o["updatedAt"] = r.updatedAt;
        arr.append(o);
    }
    QJsonObject root;
    root["version"] = 1;
    root["skins"] = arr;

    const QString regPath = ep.storeDir + "/registry.json";
    QSaveFile sf(regPath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || sf.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0
        || !sf.commit()) {
        if (errorOut) *errorOut = "Failed saving server skin_sync registry.";
        return false;
    }
    return true;
}

void ServerSkinSyncService::garbageCollectOrphanTextures(const ServerEndpoint& ep) const {
    QSet<QString> liveHashes;
    for (auto it = ep.recordsByLowerUser.constBegin(); it != ep.recordsByLowerUser.constEnd(); ++it) {
        liveHashes.insert(it.value().sha256 + ".png");
    }
    QDir td(ep.texturesDir);
    for (const QFileInfo& fi : td.entryInfoList(QDir::Files)) {
        if (fi.isSymLink()) continue;
        if (!liveHashes.contains(fi.fileName())) {
            if (DataPaths::isPathStrictlyInside(ep.texturesDir, fi.absoluteFilePath())) {
                QFile::remove(fi.absoluteFilePath());
            }
        }
    }
}

qint64 ServerSkinSyncService::computeTextureStorageBytes(const ServerEndpoint& ep) const {
    qint64 total = 0;
    QDir td(ep.texturesDir);
    for (const QFileInfo& fi : td.entryInfoList(QDir::Files)) {
        if (!fi.isSymLink()) total += fi.size();
    }
    return total;
}

bool ServerSkinSyncService::startForServer(const QString& serverId,
                                           const QString& serverRootDir,
                                           const QString& serverName,
                                           const QString& bindAddress,
                                           int port,
                                           const QString& uploadToken,
                                           QString* errorOut) {
    stopForServer(serverId);

    const QString trimmedBind = bindAddress.trimmed();
    if (trimmedBind.isEmpty()) {
        if (errorOut) *errorOut = "Skin sync service requires an explicit bind address (refusing implicit 0.0.0.0).";
        return false;
    }
    if (port < 1024 || port > 65535) {
        if (errorOut) *errorOut = QString("Invalid skin sync port %1 (must be 1024..65535).").arg(port);
        return false;
    }
    if (uploadToken.trimmed().size() < 16) {
        if (errorOut) *errorOut = "Skin sync service requires a valid local upload token.";
        return false;
    }

    QHostAddress addr;
    if (!addr.setAddress(trimmedBind)) {
        if (errorOut) *errorOut = QString("Invalid bind IP address '%1' for skin sync service.").arg(trimmedBind);
        return false;
    }

    ServerEndpoint ep;
    ep.serverId = serverId;
    ep.serverRootDir = QDir::cleanPath(serverRootDir);
    ep.storeDir = ep.serverRootDir + "/skin_sync";
    ep.texturesDir = ep.storeDir + "/textures";
    ep.serverName = serverName;
    ep.bindAddress = trimmedBind;
    ep.port = port;
    const QString hostFmt = trimmedBind.contains(':') ? QString("[%1]").arg(trimmedBind) : trimmedBind;
    ep.rootUrl = QString("http://%1:%2/csl/").arg(hostFmt).arg(port);
    ep.uploadTokenUtf8 = uploadToken.trimmed().toUtf8();

    if (!QDir().mkpath(ep.texturesDir)) {
        if (errorOut) *errorOut = "Unable to create server skin_sync storage directory.";
        return false;
    }
    loadEndpointStore(ep);

    auto* tcp = new QTcpServer(this);
    if (!tcp->listen(addr, static_cast<quint16>(port))) {
        const QString err = QString("Failed binding skin sync HTTP endpoint on %1:%2: %3")
                                .arg(trimmedBind).arg(port).arg(tcp->errorString());
        delete tcp;
        if (errorOut) *errorOut = err;
        return false;
    }
    ep.tcpServer = tcp;
    m_endpoints.insert(serverId, ep);

    connect(tcp, &QTcpServer::newConnection, this, [this, serverId]() {
        handleNewConnection(serverId);
    });

    emit logMessage(LogSeverity::Info, "SkinSync",
                    QString("Started multiplayer CustomSkinAPI skin sync for '%1' at %2 (%3 stored skin%4).")
                        .arg(serverName, ep.rootUrl).arg(ep.recordsByLowerUser.size())
                        .arg(ep.recordsByLowerUser.size() == 1 ? "" : "s"));
    return true;
}

void ServerSkinSyncService::stopForServer(const QString& serverId) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) return;

    // Close active client sockets for this server
    QList<QTcpSocket*> toClose;
    for (auto cit = m_conns.begin(); cit != m_conns.end(); ++cit) {
        if (cit.value().serverId == serverId) toClose.push_back(cit.key());
    }
    for (QTcpSocket* s : toClose) {
        m_conns.remove(s);
        s->disconnect();
        s->abort();
        s->deleteLater();
    }

    if (it->tcpServer) {
        it->tcpServer->close();
        it->tcpServer->deleteLater();
    }
    m_endpoints.erase(it);
}

void ServerSkinSyncService::stopAll() {
    const auto ids = m_endpoints.keys();
    for (const QString& id : ids) stopForServer(id);
}

ServerSkinSyncStatus ServerSkinSyncService::statusForServer(const QString& serverId) const {
    ServerSkinSyncStatus st;
    auto it = m_endpoints.constFind(serverId);
    if (it == m_endpoints.constEnd()) return st;
    st.running = (it->tcpServer && it->tcpServer->isListening());
    st.bindAddress = it->bindAddress;
    st.port = it->port;
    st.rootUrl = it->rootUrl;
    st.skinCount = it->recordsByLowerUser.size();
    st.totalTextureBytes = computeTextureStorageBytes(*it);
    return st;
}

bool ServerSkinSyncService::isRunningForServer(const QString& serverId) const {
    return statusForServer(serverId).running;
}

bool ServerSkinSyncService::upsertSkinInternal(ServerEndpoint& ep,
                                               const QString& username,
                                               const QString& ownerAccountId,
                                               const QByteArray& rawPngBytes,
                                               SkinModel model,
                                               bool allowOwnerOverride,
                                               int* httpStatusOut,
                                               QString* sha256Out,
                                               QString* errorOut) {
    auto fail = [&](int code, const QString& msg) {
        if (httpStatusOut) *httpStatusOut = code;
        if (errorOut) *errorOut = msg;
        return false;
    };

    const QString user = username.trimmed();
    if (!isValidSkinUsername(user)) {
        return fail(400, "Invalid Minecraft username for skin synchronization.");
    }
    const QString owner = ownerAccountId.trimmed();
    if (!isValidOwnerAccountId(owner)) {
        return fail(400, "Invalid or missing account owner identifier.");
    }
    if (rawPngBytes.isEmpty() || rawPngBytes.size() > kMaxHttpBodyBytes) {
        return fail(413, "Skin payload is empty or exceeds the 2 MiB safety limit.");
    }

    const QString lowerKey = user.toLower();
    if (ep.recordsByLowerUser.contains(lowerKey)) {
        const auto& existing = ep.recordsByLowerUser[lowerKey];
        if (!allowOwnerOverride && !existing.ownerAccountId.isEmpty() && existing.ownerAccountId != owner) {
            return fail(403, QString("Player '%1' skin record is owned by a different account; unauthorized overwrite blocked.").arg(user));
        }
    } else if (ep.recordsByLowerUser.size() >= kMaxSkinsPerServer) {
        return fail(507, "Server synchronized skin registry limit reached.");
    }

    const auto val = LocalSkinService::validateAndNormalizeSkinPngBytes(rawPngBytes);
    if (!val.ok || val.normalizedPng64x64.isEmpty() || !isValidSha256Hex(val.sha256)) {
        return fail(400, val.errorMessage.isEmpty() ? QStringLiteral("Invalid skin PNG texture.") : val.errorMessage);
    }

    const qint64 currentBytes = computeTextureStorageBytes(ep);
    const QString texPath = ep.texturesDir + "/" + val.sha256 + ".png";
    if (!QFileInfo::exists(texPath) && (currentBytes + val.normalizedPng64x64.size() > kMaxStorageBytesPerServer)) {
        return fail(507, "Server synchronized skin storage quota exceeded.");
    }
    if (!DataPaths::isPathStrictlyInside(ep.texturesDir, texPath)) {
        return fail(400, "Rejected unsafe texture path.");
    }

    if (!QDir().mkpath(ep.texturesDir)) {
        return fail(500, "Failed creating skin_sync textures directory.");
    }
    {
        QSaveFile sf(texPath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || sf.write(val.normalizedPng64x64) != val.normalizedPng64x64.size()
            || !sf.commit()) {
            return fail(500, "Failed writing synchronized skin texture to disk.");
        }
    }

    SynchronizedSkinRecord rec;
    rec.username = user;
    rec.ownerAccountId = owner;
    rec.model = model;
    rec.sha256 = val.sha256;
    rec.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    ep.recordsByLowerUser.insert(lowerKey, rec);

    QString saveErr;
    if (!saveEndpointStore(ep, &saveErr)) {
        return fail(500, saveErr);
    }
    garbageCollectOrphanTextures(ep);

    if (httpStatusOut) *httpStatusOut = 200;
    if (sha256Out) *sha256Out = rec.sha256;
    emit skinsChanged(ep.serverId, ep.recordsByLowerUser.size());
    return true;
}

bool ServerSkinSyncService::removeSkinInternal(ServerEndpoint& ep,
                                               const QString& username,
                                               const QString& ownerAccountId,
                                               bool allowOwnerOverride,
                                               int* httpStatusOut,
                                               QString* errorOut) {
    auto fail = [&](int code, const QString& msg) {
        if (httpStatusOut) *httpStatusOut = code;
        if (errorOut) *errorOut = msg;
        return false;
    };

    const QString user = username.trimmed();
    if (!isValidSkinUsername(user)) return fail(400, "Invalid username.");
    const QString lowerKey = user.toLower();
    if (!ep.recordsByLowerUser.contains(lowerKey)) {
        if (httpStatusOut) *httpStatusOut = 200;
        return true;
    }
    const auto& existing = ep.recordsByLowerUser[lowerKey];
    if (!allowOwnerOverride && !existing.ownerAccountId.isEmpty()
        && existing.ownerAccountId != ownerAccountId.trimmed()) {
        return fail(403, "Unauthorized skin removal blocked (owned by a different account).");
    }

    ep.recordsByLowerUser.remove(lowerKey);
    QString saveErr;
    if (!saveEndpointStore(ep, &saveErr)) return fail(500, saveErr);
    garbageCollectOrphanTextures(ep);
    if (httpStatusOut) *httpStatusOut = 200;
    emit skinsChanged(ep.serverId, ep.recordsByLowerUser.size());
    return true;
}

bool ServerSkinSyncService::upsertSkinDirect(const QString& serverId,
                                             const QString& username,
                                             const QString& ownerAccountId,
                                             const QByteArray& rawPngBytes,
                                             SkinModel model,
                                             bool allowOwnerOverride,
                                             QString* sha256Out,
                                             QString* errorOut) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return false;
    }
    int status = 200;
    return upsertSkinInternal(*it, username, ownerAccountId, rawPngBytes, model,
                              allowOwnerOverride, &status, sha256Out, errorOut);
}

bool ServerSkinSyncService::removeSkinDirect(const QString& serverId,
                                             const QString& username,
                                             const QString& ownerAccountId,
                                             bool allowOwnerOverride,
                                             QString* errorOut) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return false;
    }
    int status = 200;
    return removeSkinInternal(*it, username, ownerAccountId, allowOwnerOverride, &status, errorOut);
}

bool ServerSkinSyncService::renameOwnerSkinDirect(const QString& serverId,
                                                  const QString& ownerAccountId,
                                                  const QString& oldUsername,
                                                  const QString& newUsername,
                                                  QString* errorOut) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) return true;
    const QString oldKey = oldUsername.trimmed().toLower();
    const QString newTrim = newUsername.trimmed();
    const QString newKey = newTrim.toLower();
    if (!isValidSkinUsername(newTrim) || oldKey == newKey) return true;
    if (!it->recordsByLowerUser.contains(oldKey)) return true;

    const auto existing = it->recordsByLowerUser.value(oldKey);
    if (existing.ownerAccountId != ownerAccountId.trimmed()) {
        if (errorOut) *errorOut = "Cannot migrate skin owned by a different account.";
        return false;
    }
    if (it->recordsByLowerUser.contains(newKey)
        && it->recordsByLowerUser.value(newKey).ownerAccountId != ownerAccountId.trimmed()) {
        if (errorOut) *errorOut = "Target username is already owned by another account.";
        return false;
    }

    SynchronizedSkinRecord moved = existing;
    moved.username = newTrim;
    moved.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    it->recordsByLowerUser.remove(oldKey);
    it->recordsByLowerUser.insert(newKey, moved);
    const bool ok = saveEndpointStore(*it, errorOut);
    if (ok) emit skinsChanged(serverId, it->recordsByLowerUser.size());
    return ok;
}

QVector<SynchronizedSkinRecord> ServerSkinSyncService::listSkins(const QString& serverId) const {
    QVector<SynchronizedSkinRecord> out;
    auto it = m_endpoints.constFind(serverId);
    if (it == m_endpoints.constEnd()) return out;
    for (auto rit = it->recordsByLowerUser.constBegin(); rit != it->recordsByLowerUser.constEnd(); ++rit) {
        out.push_back(rit.value());
    }
    return out;
}

bool ServerSkinSyncService::checkRateLimit(ServerEndpoint& ep, const QString& peerIp, bool isWrite) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    auto& w = ep.rateByIp[peerIp];
    if (w.windowStartMs == 0 || (nowMs - w.windowStartMs) >= 60000) {
        w.windowStartMs = nowMs;
        w.readCount = 0;
        w.writeCount = 0;
    }
    if (isWrite) {
        if (w.writeCount >= kMaxWriteRequestsPerMinutePerIp) return false;
        ++w.writeCount;
    } else {
        if (w.readCount >= kMaxReadRequestsPerMinutePerIp) return false;
        ++w.readCount;
    }
    if (ep.rateByIp.size() > 256) ep.rateByIp.clear();
    return true;
}

void ServerSkinSyncService::handleNewConnection(const QString& serverId) {
    auto epIt = m_endpoints.find(serverId);
    if (epIt == m_endpoints.end() || !epIt->tcpServer) return;

    while (epIt->tcpServer->hasPendingConnections()) {
        QTcpSocket* sock = epIt->tcpServer->nextPendingConnection();
        if (!sock) continue;
        if (epIt->activeConnections >= kMaxConcurrentConnections) {
            sendHttpResponse(sock, 503, "Service Unavailable", "text/plain", "Too many concurrent connections");
            sock->disconnectFromHost();
            sock->deleteLater();
            continue;
        }
        ++epIt->activeConnections;

        PendingHttpConn conn;
        conn.serverId = serverId;
        conn.peerIp = sock->peerAddress().toString();
        m_conns.insert(sock, conn);

        // Enforce strict 5s request timeout so stalled clients cannot hold resources
        auto* timer = new QTimer(sock);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, sock, [sock]() {
            sock->abort();
        });
        timer->start(5000);

        connect(sock, &QTcpSocket::readyRead, this, [this, sock]() {
            handleSocketData(sock);
        });
        connect(sock, &QTcpSocket::disconnected, this, [this, sock, serverId]() {
            m_conns.remove(sock);
            auto it = m_endpoints.find(serverId);
            if (it != m_endpoints.end() && it->activeConnections > 0) {
                --it->activeConnections;
            }
            sock->deleteLater();
        });
    }
}

void ServerSkinSyncService::handleSocketData(QTcpSocket* sock) {
    auto it = m_conns.find(sock);
    if (it == m_conns.end() || it->handled) return;

    it->buffer.append(sock->readAll());
    if (!it->headersComplete) {
        const int idx = it->buffer.indexOf("\r\n\r\n");
        if (idx < 0) {
            if (it->buffer.size() > kMaxHttpHeaderBytes) {
                it->handled = true;
                sendHttpResponse(sock, 431, "Request Header Fields Too Large", "text/plain", "Headers too large");
            }
            return;
        }
        if (idx > kMaxHttpHeaderBytes) {
            it->handled = true;
            sendHttpResponse(sock, 431, "Request Header Fields Too Large", "text/plain", "Headers too large");
            return;
        }
        it->headersComplete = true;
        it->headerEndPos = idx + 4;

        const QList<QByteArray> lines = it->buffer.left(idx).split('\n');
        if (lines.isEmpty()) {
            it->handled = true;
            sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Malformed request");
            return;
        }
        const QList<QByteArray> reqParts = lines.first().trimmed().split(' ');
        if (reqParts.size() < 2) {
            it->handled = true;
            sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Malformed request line");
            return;
        }
        it->method = QString::fromLatin1(reqParts[0]).toUpper();
        const QString rawTarget = QString::fromUtf8(reqParts[1]);
        const int qPos = rawTarget.indexOf('?');
        it->path = (qPos >= 0) ? rawTarget.left(qPos) : rawTarget;

        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines[i].trimmed();
            const int colon = line.indexOf(':');
            if (colon <= 0) continue;
            const QString key = QString::fromLatin1(line.left(colon)).trimmed().toLower();
            const QString val = QString::fromUtf8(line.mid(colon + 1)).trimmed();
            it->headers.insert(key, val);
        }

        bool lenOk = true;
        if (it->headers.contains("content-length")) {
            it->contentLength = it->headers.value("content-length").toLongLong(&lenOk);
            if (!lenOk || it->contentLength < 0 || it->contentLength > kMaxHttpBodyBytes) {
                it->handled = true;
                sendHttpResponse(sock, 413, "Payload Too Large", "text/plain", "Payload exceeds 2 MiB limit");
                return;
            }
        }
    }

    const qint64 bodyReceived = it->buffer.size() - it->headerEndPos;
    if (bodyReceived > kMaxHttpBodyBytes) {
        it->handled = true;
        sendHttpResponse(sock, 413, "Payload Too Large", "text/plain", "Payload exceeds 2 MiB limit");
        return;
    }
    if (bodyReceived < it->contentLength) return;

    it->handled = true;
    dispatchHttpRequest(sock, *it);
}

void ServerSkinSyncService::dispatchHttpRequest(QTcpSocket* sock, PendingHttpConn& conn) {
    auto epIt = m_endpoints.find(conn.serverId);
    if (epIt == m_endpoints.end()) {
        sendHttpResponse(sock, 503, "Service Unavailable", "text/plain", "Server stopped");
        return;
    }
    ServerEndpoint& ep = *epIt;

    // Reject path traversal sequences early
    if (conn.path.contains("..") || conn.path.contains('\\') || conn.path.contains('\0')) {
        sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Invalid path");
        return;
    }

    const bool isWrite = (conn.method == "PUT" || conn.method == "DELETE" || conn.method == "POST");
    if (!checkRateLimit(ep, conn.peerIp, isWrite)) {
        sendHttpResponse(sock, 429, "Too Many Requests", "application/json",
                         R"({"error":"Rate limit exceeded"})");
        return;
    }

    // 1. GET /hiko/v1/health
    if ((conn.method == "GET" || conn.method == "HEAD") && conn.path == "/hiko/v1/health") {
        QJsonObject o;
        o["ok"] = true;
        o["skinCount"] = ep.recordsByLowerUser.size();
        const QByteArray payload = QJsonDocument(o).toJson(QJsonDocument::Compact);
        sendHttpResponse(sock, 200, "OK", "application/json",
                         conn.method == "HEAD" ? QByteArray() : payload);
        return;
    }

    // 2. GET /hiko/v1/extralist (secret-free CustomSkinLoader ExtraList JSON)
    if ((conn.method == "GET" || conn.method == "HEAD") && conn.path == "/hiko/v1/extralist") {
        const QByteArray payload = buildExtraListJson(ep.serverName, ep.rootUrl);
        sendHttpResponse(sock, 200, "OK", "application/json",
                         conn.method == "HEAD" ? QByteArray() : payload);
        return;
    }

    // 3. GET /csl/textures/{sha256} (also tolerate optional .png suffix)
    if ((conn.method == "GET" || conn.method == "HEAD") && conn.path.startsWith("/csl/textures/")) {
        QString hash = conn.path.mid(QStringLiteral("/csl/textures/").size());
        if (hash.endsWith(".png", Qt::CaseInsensitive)) hash.chop(4);
        hash = hash.toLower();
        if (!isValidSha256Hex(hash)) {
            sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Invalid texture hash");
            return;
        }
        const QString texPath = ep.texturesDir + "/" + hash + ".png";
        if (!DataPaths::isPathStrictlyInside(ep.texturesDir, texPath) || !QFileInfo::exists(texPath)) {
            sendHttpResponse(sock, 404, "Not Found", "text/plain", "Texture not found");
            return;
        }
        QFile f(texPath);
        if (!f.open(QIODevice::ReadOnly)) {
            sendHttpResponse(sock, 500, "Internal Server Error", "text/plain", "Failed reading texture");
            return;
        }
        const QByteArray pngBytes = f.readAll();
        sendHttpResponse(sock, 200, "OK", "image/png",
                         conn.method == "HEAD" ? QByteArray() : pngBytes,
                         "Cache-Control: public, max-age=31536000, immutable\r\n");
        return;
    }

    // 4. GET /csl/{username}.json (standard CustomSkinLoader CustomSkinAPI profile)
    if ((conn.method == "GET" || conn.method == "HEAD")
        && conn.path.startsWith("/csl/") && conn.path.endsWith(".json")) {
        const QString rawUser = QUrl::fromPercentEncoding(
            conn.path.mid(5, conn.path.size() - 5 - 5).toUtf8());
        if (!isValidSkinUsername(rawUser)) {
            sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid username"})");
            return;
        }
        const QString lowerKey = rawUser.toLower();
        if (!ep.recordsByLowerUser.contains(lowerKey)) {
            sendHttpResponse(sock, 404, "Not Found", "application/json", R"({"error":"Skin not found"})");
            return;
        }
        const auto& rec = ep.recordsByLowerUser[lowerKey];
        QJsonObject skinsObj;
        const QString modelKey = (rec.model == SkinModel::Slim) ? QStringLiteral("slim") : QStringLiteral("default");
        skinsObj[modelKey] = rec.sha256;

        QJsonObject prof;
        prof["username"] = rec.username;
        prof["skins"] = skinsObj;
        const QByteArray payload = QJsonDocument(prof).toJson(QJsonDocument::Compact);
        sendHttpResponse(sock, 200, "OK", "application/json",
                         conn.method == "HEAD" ? QByteArray() : payload,
                         "Cache-Control: no-cache, no-store, must-revalidate\r\n");
        return;
    }

    // 5. PUT / DELETE /hiko/v1/skins/{username} (Token-authenticated skin management)
    if ((conn.method == "PUT" || conn.method == "DELETE") && conn.path.startsWith("/hiko/v1/skins/")) {
        const QByteArray providedToken = conn.headers.value("x-hiko-skin-token").toUtf8();
        if (!constantTimeEquals(providedToken, ep.uploadTokenUtf8)) {
            sendHttpResponse(sock, 401, "Unauthorized", "application/json",
                             R"({"error":"Missing or invalid X-Hiko-Skin-Token"})");
            return;
        }

        const QString rawUser = QUrl::fromPercentEncoding(
            conn.path.mid(QStringLiteral("/hiko/v1/skins/").size()).toUtf8());
        const QString ownerId = conn.headers.value("x-hiko-account-id");

        int statusCode = 200;
        QString errMsg;
        if (conn.method == "PUT") {
            const QString modelHdr = conn.headers.value("x-hiko-skin-model").trimmed().toLower();
            if (!modelHdr.isEmpty() && modelHdr != "classic" && modelHdr != "default" && modelHdr != "slim") {
                sendHttpResponse(sock, 400, "Bad Request", "application/json",
                                 R"json({"error":"Invalid X-Hiko-Skin-Model (expected classic or slim)"})json");
                return;
            }
            const SkinModel model = (modelHdr == "slim") ? SkinModel::Slim : SkinModel::Classic;
            const QByteArray body = conn.buffer.mid(conn.headerEndPos, static_cast<int>(conn.contentLength));
            QString shaOut;
            if (!upsertSkinInternal(ep, rawUser, ownerId, body, model, false, &statusCode, &shaOut, &errMsg)) {
                QJsonObject e;
                e["error"] = errMsg;
                sendHttpResponse(sock, statusCode, "Error", "application/json",
                                 QJsonDocument(e).toJson(QJsonDocument::Compact));
                return;
            }
            QJsonObject ok;
            ok["ok"] = true;
            ok["username"] = rawUser;
            ok["sha256"] = shaOut;
            ok["model"] = (model == SkinModel::Slim) ? "slim" : "default";
            sendHttpResponse(sock, 200, "OK", "application/json",
                             QJsonDocument(ok).toJson(QJsonDocument::Compact));
            return;
        } else {
            if (!removeSkinInternal(ep, rawUser, ownerId, false, &statusCode, &errMsg)) {
                QJsonObject e;
                e["error"] = errMsg;
                sendHttpResponse(sock, statusCode, "Error", "application/json",
                                 QJsonDocument(e).toJson(QJsonDocument::Compact));
                return;
            }
            sendHttpResponse(sock, 200, "OK", "application/json", R"({"ok":true})");
            return;
        }
    }

    sendHttpResponse(sock, 404, "Not Found", "text/plain", "Not Found");
}

void ServerSkinSyncService::sendHttpResponse(QTcpSocket* sock,
                                             int statusCode,
                                             const QByteArray& reason,
                                             const QByteArray& contentType,
                                             const QByteArray& body,
                                             const QByteArray& extraHeaders) {
    if (!sock || sock->state() != QAbstractSocket::ConnectedState) return;
    QByteArray resp;
    resp.append("HTTP/1.1 ");
    resp.append(QByteArray::number(statusCode));
    resp.append(' ');
    resp.append(reason);
    resp.append("\r\nContent-Type: ");
    resp.append(contentType);
    resp.append("\r\nContent-Length: ");
    resp.append(QByteArray::number(body.size()));
    resp.append("\r\nConnection: close\r\n");
    if (!extraHeaders.isEmpty()) resp.append(extraHeaders);
    resp.append("\r\n");
    resp.append(body);
    sock->write(resp);
    sock->flush();
    sock->disconnectFromHost();
}

static QString baseUrlFromCslRoot(const QString& cslRootUrl) {
    QString base = cslRootUrl.trimmed();
    while (base.endsWith('/')) base.chop(1);
    if (base.endsWith("/csl", Qt::CaseInsensitive)) base.chop(4);
    return base;
}

bool ServerSkinSyncService::publishSkinOverHttp(const QString& cslRootUrl,
                                                const QString& uploadToken,
                                                const QString& ownerAccountId,
                                                const QString& username,
                                                const QByteArray& rawPngBytes,
                                                SkinModel model,
                                                int timeoutMs,
                                                QString* sha256Out,
                                                QString* errorOut) {
    if (!isValidSkinUsername(username.trimmed())) {
        if (errorOut) *errorOut = "Invalid username for skin upload.";
        return false;
    }
    const QString base = baseUrlFromCslRoot(cslRootUrl);
    const QUrl url(base + "/hiko/v1/skins/" + QString::fromLatin1(QUrl::toPercentEncoding(username.trimmed())));
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        if (errorOut) *errorOut = "Invalid skin sync server URL.";
        return false;
    }

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "image/png");
    req.setRawHeader("X-Hiko-Skin-Token", uploadToken.trimmed().toUtf8());
    req.setRawHeader("X-Hiko-Account-Id", ownerAccountId.trimmed().toUtf8());
    req.setRawHeader("X-Hiko-Skin-Model", (model == SkinModel::Slim) ? "slim" : "classic");

    QNetworkReply* reply = nam.put(req, rawPngBytes);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        reply->abort();
        loop.quit();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(qBound(500, timeoutMs, 15000));
    loop.exec();

    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray respBody = reply->readAll();
    const QString netErr = reply->errorString();
    reply->deleteLater();

    if (timedOut) {
        if (errorOut) *errorOut = "Skin sync upload timed out.";
        return false;
    }
    if (httpStatus != 200) {
        const auto doc = QJsonDocument::fromJson(respBody);
        const QString serverErr = doc.object().value("error").toString();
        if (errorOut) {
            *errorOut = serverErr.isEmpty()
                            ? QString("Skin sync upload failed (HTTP %1): %2").arg(httpStatus).arg(netErr)
                            : serverErr;
        }
        return false;
    }
    if (sha256Out) {
        *sha256Out = QJsonDocument::fromJson(respBody).object().value("sha256").toString();
    }
    return true;
}

bool ServerSkinSyncService::removeSkinOverHttp(const QString& cslRootUrl,
                                               const QString& uploadToken,
                                               const QString& ownerAccountId,
                                               const QString& username,
                                               int timeoutMs,
                                               QString* errorOut) {
    if (!isValidSkinUsername(username.trimmed())) {
        if (errorOut) *errorOut = "Invalid username.";
        return false;
    }
    const QString base = baseUrlFromCslRoot(cslRootUrl);
    const QUrl url(base + "/hiko/v1/skins/" + QString::fromLatin1(QUrl::toPercentEncoding(username.trimmed())));
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        if (errorOut) *errorOut = "Invalid skin sync server URL.";
        return false;
    }

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setRawHeader("X-Hiko-Skin-Token", uploadToken.trimmed().toUtf8());
    req.setRawHeader("X-Hiko-Account-Id", ownerAccountId.trimmed().toUtf8());

    QNetworkReply* reply = nam.deleteResource(req);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        reply->abort();
        loop.quit();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(qBound(500, timeoutMs, 15000));
    loop.exec();

    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray respBody = reply->readAll();
    const QString netErr = reply->errorString();
    reply->deleteLater();

    if (timedOut) {
        if (errorOut) *errorOut = "Skin sync delete timed out.";
        return false;
    }
    if (httpStatus != 200) {
        const QString serverErr = QJsonDocument::fromJson(respBody).object().value("error").toString();
        if (errorOut) {
            *errorOut = serverErr.isEmpty()
                            ? QString("Skin sync removal failed (HTTP %1): %2").arg(httpStatus).arg(netErr)
                            : serverErr;
        }
        return false;
    }
    return true;
}

} // namespace hiko
