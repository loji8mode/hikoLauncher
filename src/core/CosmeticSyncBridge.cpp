#include "CosmeticSyncBridge.h"
#include "DataPaths.h"
#include "LocalSkinService.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace hiko {

CosmeticSyncBridge::CosmeticSyncBridge(const QString& textureCacheDir, QObject* parent)
    : QObject(parent), m_cacheDir(QDir::cleanPath(textureCacheDir)) {}

CosmeticSyncBridge::~CosmeticSyncBridge() {
    stop();
}

bool CosmeticSyncBridge::start(const CosmeticSyncPeerConfig& peerCfg, QString* errorOut) {
    stop();
    if (!peerCfg.enabled || peerCfg.serverBaseUrl.trimmed().isEmpty() ||
        peerCfg.keyId.trimmed().isEmpty() || peerCfg.secretKey.trimmed().isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Incomplete cosmetic sync peer configuration.");
        return false;
    }
    const QUrl u(peerCfg.serverBaseUrl.trimmed());
    if (!u.isValid() || (u.scheme() != QStringLiteral("https") && u.scheme() != QStringLiteral("http"))) {
        if (errorOut) *errorOut = QStringLiteral("Invalid cosmetic sync server URL.");
        return false;
    }
    if (u.scheme() == QStringLiteral("https") && !ServerSkinSyncService::isValidSha256Hex(peerCfg.pinnedCertSha256.trimmed().toLower())) {
        if (errorOut) *errorOut = QStringLiteral("HTTPS cosmetic sync requires a valid 64-hex pinned TLS certificate fingerprint.");
        return false;
    }
    if (!QDir().mkpath(m_cacheDir)) {
        if (errorOut) *errorOut = QStringLiteral("Failed creating local cosmetic texture cache directory.");
        return false;
    }

    m_peerCfg = peerCfg;
    m_bridgeToken = ServerSkinSyncService::generateSecureRandomHex(16);
    m_metaCache.clear();

    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        const QString err = QStringLiteral("Failed starting loopback cosmetic bridge: %1").arg(m_server->errorString());
        delete m_server;
        m_server = nullptr;
        if (errorOut) *errorOut = err;
        return false;
    }
    connect(m_server, &QTcpServer::newConnection, this, &CosmeticSyncBridge::handleNewConnection);
    emit logMessage(LogSeverity::Info, QStringLiteral("CosmeticSync"),
                    QStringLiteral("Started loopback cosmetic bridge on 127.0.0.1:%1 -> %2 (TLS pinned=%3).")
                        .arg(m_server->serverPort())
                        .arg(m_peerCfg.serverBaseUrl,
                             u.scheme() == QStringLiteral("https") ? QStringLiteral("yes") : QStringLiteral("no")));
    return true;
}

void CosmeticSyncBridge::stop() {
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    m_bridgeToken.clear();
    m_metaCache.clear();
    m_peerCfg.secretKey.fill(QChar('0'));
    m_peerCfg.secretKey.clear();
    m_activeConnections = 0;
}

bool CosmeticSyncBridge::syncLocalSkinToPeer(const CosmeticSyncPeerConfig& peerCfg,
                                             const QString& username,
                                             const QString& playerUuid,
                                             const QByteArray& rawPngBytes,
                                             SkinModel model,
                                             QString* sha256Out,
                                             QString* errorOut) {
    if (!peerCfg.enabled || peerCfg.serverBaseUrl.trimmed().isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Cosmetic sync peer is not configured.");
        return false;
    }
    return ServerSkinSyncService::publishSkinSignedOverHttp(
        peerCfg.serverBaseUrl,
        peerCfg.keyId,
        peerCfg.secretKey,
        username,
        rawPngBytes,
        model,
        QString(),
        6000,
        sha256Out,
        errorOut,
        nullptr,
        peerCfg.pinnedCertSha256,
        playerUuid);
}

QString CosmeticSyncBridge::locateCosmeticAgentJar(const QString& applicationDir) {
    const QString appDir = applicationDir.trimmed().isEmpty()
                               ? QCoreApplication::applicationDirPath()
                               : applicationDir.trimmed();
    const QStringList candidates = {
        appDir + "/hiko-cosmetic-agent.jar",
        appDir + "/../share/hikolauncher/hiko-cosmetic-agent.jar",
        QStringLiteral("/app/share/hikolauncher/hiko-cosmetic-agent.jar"),
        QStringLiteral("/usr/share/hikolauncher/hiko-cosmetic-agent.jar"),
        QStringLiteral("/usr/local/share/hikolauncher/hiko-cosmetic-agent.jar")
    };
    for (const QString& c : candidates) {
        const QFileInfo fi(c);
        if (fi.exists() && fi.isFile() && !fi.isSymLink()) {
            return fi.canonicalFilePath();
        }
    }
    return {};
}

QStringList CosmeticSyncBridge::buildAgentJvmArguments(const QString& agentJarPath,
                                                       quint16 bridgePort,
                                                       const QString& bridgeToken) {
    if (agentJarPath.trimmed().isEmpty() || bridgePort == 0 || bridgeToken.trimmed().isEmpty()) {
        return {};
    }
    return {
        QStringLiteral("-javaagent:%1").arg(agentJarPath),
        QStringLiteral("-Dhiko.cosmetic.bridgePort=%1").arg(bridgePort),
        QStringLiteral("-Dhiko.cosmetic.bridgeToken=%1").arg(bridgeToken)
    };
}

void CosmeticSyncBridge::handleNewConnection() {
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket* sock = m_server->nextPendingConnection();
        if (!sock) continue;
        if (!sock->peerAddress().isLoopback() || m_activeConnections >= kMaxConcurrentConnections) {
            sock->abort();
            sock->deleteLater();
            continue;
        }
        ++m_activeConnections;
        auto buf = std::make_shared<QByteArray>();
        auto handled = std::make_shared<bool>(false);
        auto* timer = new QTimer(sock);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, sock, [sock]() { sock->abort(); });
        timer->start(4000);

        connect(sock, &QTcpSocket::readyRead, this, [this, sock, buf, handled]() {
            if (*handled) return;
            buf->append(sock->read(8192 - buf->size()));
            if (buf->size() >= 8192 && !buf->contains("\r\n\r\n")) {
                *handled = true;
                sendResponse(sock, 413, "Payload Too Large", "text/plain", "Headers too large");
                return;
            }
            if (buf->contains("\r\n\r\n")) {
                *handled = true;
                handleHttpRequest(sock, *buf);
            }
        });
        connect(sock, &QTcpSocket::disconnected, this, [this, sock]() {
            if (m_activeConnections > 0) --m_activeConnections;
            sock->deleteLater();
        });
    }
}

void CosmeticSyncBridge::handleHttpRequest(QTcpSocket* sock, const QByteArray& rawRequest) {
    const int hdrEnd = rawRequest.indexOf("\r\n\r\n");
    if (hdrEnd <= 0) {
        sendResponse(sock, 400, "Bad Request", "text/plain", "Malformed request");
        return;
    }
    const QList<QByteArray> lines = rawRequest.left(hdrEnd).split('\n');
    if (lines.isEmpty()) {
        sendResponse(sock, 400, "Bad Request", "text/plain", "Empty request");
        return;
    }
    const QList<QByteArray> parts = lines.first().trimmed().split(' ');
    if (parts.size() < 2 || (parts[0] != "GET" && parts[0] != "HEAD")) {
        sendResponse(sock, 405, "Method Not Allowed", "text/plain", "Only GET/HEAD supported");
        return;
    }

    QHash<QString, QString> headers;
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray l = lines[i].trimmed();
        const int c = l.indexOf(':');
        if (c > 0) {
            headers.insert(QString::fromLatin1(l.left(c)).trimmed().toLower(),
                           QString::fromUtf8(l.mid(c + 1)).trimmed());
        }
    }

    // DNS rebinding protection: allow strictly loopback Host header
    const QString hostHdr = headers.value(QStringLiteral("host")).toLower();
    if (!hostHdr.isEmpty() && !hostHdr.startsWith("127.0.0.1") && !hostHdr.startsWith("localhost") && !hostHdr.startsWith("[::1]")) {
        sendResponse(sock, 403, "Forbidden", "text/plain", "Non-loopback Host header rejected");
        return;
    }

    const QUrl url(QStringLiteral("http://127.0.0.1") + QString::fromUtf8(parts[1]));
    const QString path = url.path();
    if (path.contains("..") || path.contains('\\') || path.contains('\0')) {
        sendResponse(sock, 400, "Bad Request", "text/plain", "Invalid path");
        return;
    }

    // 1. GET /cosmetic/v1/textures/{sha256}.png (content-addressed local verified PNG for Minecraft SkinTextureDownloader)
    if (path.startsWith(QStringLiteral("/cosmetic/v1/textures/"))) {
        QString hash = path.mid(QStringLiteral("/cosmetic/v1/textures/").size());
        if (hash.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) hash.chop(4);
        hash = hash.toLower();
        if (!ServerSkinSyncService::isValidSha256Hex(hash)) {
            sendResponse(sock, 400, "Bad Request", "text/plain", "Invalid texture hash");
            return;
        }
        const QString filePath = m_cacheDir + "/" + hash + ".png";
        const QFileInfo fi(filePath);
        if (!DataPaths::isPathStrictlyInside(m_cacheDir, filePath) || !fi.exists() || !fi.isFile() || fi.isSymLink()) {
            sendResponse(sock, 404, "Not Found", "text/plain", "Texture not cached");
            return;
        }
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly)) {
            sendResponse(sock, 500, "Internal Server Error", "text/plain", "Read error");
            return;
        }
        const QByteArray bytes = f.read(LocalSkinService::kMaxSkinFileBytes);
        sendResponse(sock, 200, "OK", "image/png", parts[0] == "HEAD" ? QByteArray() : bytes);
        return;
    }

    // 2. GET /cosmetic/v1/resolve?uuid=...&name=... (requires per-launch bridge token)
    if (path == QStringLiteral("/cosmetic/v1/resolve")) {
        const QString tok = headers.value(QStringLiteral("x-hiko-bridge-token"));
        if (!ServerSkinSyncService::constantTimeEquals(tok.toUtf8(), m_bridgeToken.toUtf8())) {
            sendResponse(sock, 403, "Forbidden", "application/json", R"({"error":"Invalid bridge token"})");
            return;
        }
        const QUrlQuery q(url);
        const QString uuid = q.queryItemValue(QStringLiteral("uuid"), QUrl::FullyDecoded).trimmed().toLower().remove('-');
        const QString name = q.queryItemValue(QStringLiteral("name"), QUrl::FullyDecoded).trimmed();
        SynchronizedSkinRecord rec;
        if (!resolveAndCacheCosmetic(uuid, name, &rec)) {
            sendResponse(sock, 404, "Not Found", "application/json", R"({"ok":false})");
            return;
        }
        QJsonObject o;
        o["ok"] = true;
        o["username"] = rec.username;
        o["uuid"] = rec.playerUuid;
        o["model"] = (rec.model == SkinModel::Slim) ? QStringLiteral("slim") : QStringLiteral("default");
        o["sha256"] = rec.sha256;
        o["url"] = QStringLiteral("http://127.0.0.1:%1/cosmetic/v1/textures/%2.png").arg(port()).arg(rec.sha256);
        sendResponse(sock, 200, "OK", "application/json", QJsonDocument(o).toJson(QJsonDocument::Compact));
        return;
    }

    sendResponse(sock, 404, "Not Found", "text/plain", "Not Found");
}

bool CosmeticSyncBridge::resolveAndCacheCosmetic(const QString& uuid,
                                                 const QString& username,
                                                 SynchronizedSkinRecord* recOut) {
    const QString cacheKey = (!uuid.isEmpty() ? uuid : QStringLiteral("_")) + "|" + username.toLower();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    auto cit = m_metaCache.constFind(cacheKey);
    if (cit != m_metaCache.constEnd() && (nowMs - cit->fetchedAtMs) < kMetadataCacheTtlMs) {
        if (!cit->found) return false;
        if (recOut) *recOut = cit->record;
        return true;
    }

    SynchronizedSkinRecord rec;
    bool ok = false;
    // Try UUID lookup first (primary identity association), then fall back to username lookup
    if (ServerSkinSyncService::isValidPlayerUuid(uuid)) {
        ok = ServerSkinSyncService::fetchCosmeticRecordOverHttp(
            m_peerCfg.serverBaseUrl, m_peerCfg.keyId, m_peerCfg.secretKey,
            uuid, QString(), &rec, 3500, nullptr, nullptr, m_peerCfg.pinnedCertSha256);
    }
    if (!ok && ServerSkinSyncService::isValidSkinUsername(username)) {
        ok = ServerSkinSyncService::fetchCosmeticRecordOverHttp(
            m_peerCfg.serverBaseUrl, m_peerCfg.keyId, m_peerCfg.secretKey,
            QString(), username, &rec, 3500, nullptr, nullptr, m_peerCfg.pinnedCertSha256);
    }

    if (!ok || !ServerSkinSyncService::isValidSha256Hex(rec.sha256)) {
        m_metaCache.insert(cacheKey, CachedCosmeticMeta{false, {}, nowMs});
        return false;
    }

    // Ensure content-addressed PNG is cached and validated locally
    const QString texPath = m_cacheDir + "/" + rec.sha256 + ".png";
    const QFileInfo fi(texPath);
    if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
        QByteArray pngBytes;
        if (!ServerSkinSyncService::downloadCosmeticTextureOverHttp(
                m_peerCfg.serverBaseUrl, m_peerCfg.keyId, m_peerCfg.secretKey,
                rec.sha256, &pngBytes, 5000, nullptr, nullptr, m_peerCfg.pinnedCertSha256)) {
            return false;
        }
        const auto val = LocalSkinService::validateAndNormalizeSkinPngBytes(pngBytes);
        if (!val.ok || !DataPaths::isPathStrictlyInside(m_cacheDir, texPath)) {
            return false;
        }
        QSaveFile sf(texPath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(pngBytes) != pngBytes.size() || !sf.commit()) {
            return false;
        }
    }

    m_metaCache.insert(cacheKey, CachedCosmeticMeta{true, rec, nowMs});
    if (recOut) *recOut = rec;
    return true;
}

void CosmeticSyncBridge::sendResponse(QTcpSocket* sock,
                                      int statusCode,
                                      const QByteArray& reason,
                                      const QByteArray& contentType,
                                      const QByteArray& body) {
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
    resp.append("\r\nX-Content-Type-Options: nosniff\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    resp.append(body);
    sock->write(resp);
    sock->flush();
    sock->disconnectFromHost();
}

} // namespace hiko
