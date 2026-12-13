#include "VanillaSkinSessionService.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

namespace hiko {

namespace {
constexpr qint64 kMaxHttpRequestBytes = 16 * 1024;
constexpr int kMaxPngBytes = 2 * 1024 * 1024;

bool isValidPngHeader(const QByteArray& data) {
    static const QByteArray kSig("\x89PNG\r\n\x1a\n", 8);
    return data.size() >= 24 && data.size() <= kMaxPngBytes && data.startsWith(kSig);
}
} // namespace

VanillaSkinSessionService::VanillaSkinSessionService(QObject* parent)
    : QObject(parent) {}

VanillaSkinSessionService::~VanillaSkinSessionService() {
    stop();
    if (m_rsaKey) {
        EVP_PKEY_free(m_rsaKey);
        m_rsaKey = nullptr;
    }
}

bool VanillaSkinSessionService::ensureRsaKeypair(QString* errorOut) {
    if (m_rsaKey && !m_publicKeySpkiBase64.isEmpty()) return true;

    EVP_PKEY* key = EVP_RSA_gen(2048);
    if (!key) {
        if (errorOut) *errorOut = QStringLiteral("OpenSSL failed to generate ephemeral RSA-2048 keypair.");
        return false;
    }

    unsigned char* derBuf = nullptr;
    const int derLen = i2d_PUBKEY(key, &derBuf);
    if (derLen <= 0 || !derBuf) {
        EVP_PKEY_free(key);
        if (errorOut) *errorOut = QStringLiteral("OpenSSL failed to serialize RSA public key to X.509 SPKI DER.");
        return false;
    }

    QByteArray spkiDer(reinterpret_cast<const char*>(derBuf), derLen);
    OPENSSL_free(derBuf);

    if (m_rsaKey) EVP_PKEY_free(m_rsaKey);
    m_rsaKey = key;
    m_publicKeySpkiBase64 = QString::fromLatin1(spkiDer.toBase64());
    return true;
}

bool VanillaSkinSessionService::ensureStarted(QString* errorOut) {
    if (!ensureRsaKeypair(errorOut)) return false;
    if (isRunning()) return true;

    m_server = std::make_unique<QTcpServer>(this);
    connect(m_server.get(), &QTcpServer::newConnection, this, &VanillaSkinSessionService::onNewConnection);

    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        const QString err = QString("Could not start local loopback Vanilla skin session server: %1")
                                .arg(m_server->errorString());
        if (errorOut) *errorOut = err;
        m_server.reset();
        return false;
    }

    emit logMessage(LogSeverity::Info, "VanillaSkins",
                    QString("Started loopback-only Experimental Vanilla skin session server on %1.")
                        .arg(baseUrl()));
    return true;
}

void VanillaSkinSessionService::stop() {
    if (m_server) {
        m_server->close();
        m_server.reset();
    }
    m_joinedServerByLowerUsername.clear();
}

QString VanillaSkinSessionService::baseUrl() const {
    if (!isRunning()) return {};
    return QString("http://127.0.0.1:%1").arg(port());
}

QString VanillaSkinSessionService::normalizeUndashedUuid(const QString& uuid) {
    QString clean = uuid.trimmed().toLower();
    clean.remove('-');
    if (clean.size() != 32) return {};
    for (QChar c : clean) {
        const ushort u = c.unicode();
        const bool isHex = (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f');
        if (!isHex) return {};
    }
    return clean;
}

QString VanillaSkinSessionService::registerPlayerSkin(const QString& offlineUuid,
                                                      const QString& username,
                                                      const QByteArray& pngBytes,
                                                      SkinModel model,
                                                      bool useLocalTextureUrl) {
    const QString normUuid = normalizeUndashedUuid(offlineUuid);
    const QString cleanUser = username.trimmed();
    if (normUuid.isEmpty() || cleanUser.isEmpty() || !isValidPngHeader(pngBytes)) {
        return {};
    }

    const QString sha256 = QString::fromLatin1(
        QCryptographicHash::hash(pngBytes, QCryptographicHash::Sha256).toHex());

    VanillaSkinRegistration reg;
    reg.undashedUuid = normUuid;
    reg.username = cleanUser;
    reg.pngBytes = pngBytes;
    reg.textureSha256 = sha256;
    reg.model = model;
    reg.useLocalTextureUrl = useLocalTextureUrl;

    m_playersByUuid.insert(normUuid, reg);
    m_uuidByLowerUsername.insert(cleanUser.toLower(), normUuid);
    m_texturesBySha256.insert(sha256, pngBytes);
    return sha256;
}

void VanillaSkinSessionService::unregisterPlayer(const QString& offlineUuid) {
    const QString norm = normalizeUndashedUuid(offlineUuid);
    if (norm.isEmpty()) return;
    const auto it = m_playersByUuid.find(norm);
    if (it != m_playersByUuid.end()) {
        m_uuidByLowerUsername.remove(it->username.toLower());
        m_joinedServerByLowerUsername.remove(it->username.toLower());
        m_playersByUuid.erase(it);
    }
}

void VanillaSkinSessionService::clearAllPlayers() {
    m_playersByUuid.clear();
    m_uuidByLowerUsername.clear();
    m_texturesBySha256.clear();
    m_joinedServerByLowerUsername.clear();
}

bool VanillaSkinSessionService::usesAuthlibDiscoveryProtocol(const VersionPackageMetadata& versionMeta) {
    // Inspect resolved authlib version directly from Mojang version metadata:
    // authlib 10+ (MC 26.1+) uses MinecraftServicesDiscoveryService (-Dminecraft.api.discovery.host).
    // authlib 6.x and older (MC 1.20–1.21.x) uses Yggdrasil (-Dminecraft.api.env=custom + host properties).
    for (const auto& lib : versionMeta.libraries) {
        if (lib.name.startsWith("com.mojang:authlib:")) {
            const QString ver = lib.name.section(':', 2, 2);
            bool ok = false;
            const int major = ver.section('.', 0, 0).toInt(&ok);
            if (ok) return major >= 10;
        }
    }
    // Fallback if library list is empty: Minecraft 26.x+ uses YY.x versioning
    bool ok = false;
    const int mcMajor = versionMeta.id.section('.', 0, 0).toInt(&ok);
    return ok && mcMajor >= 26;
}

QStringList VanillaSkinSessionService::buildJvmArguments(quint16 loopbackPort, bool useDiscoveryProtocol) {
    if (loopbackPort == 0) return {};
    const QString root = QString("http://127.0.0.1:%1").arg(loopbackPort);
    if (useDiscoveryProtocol) {
        return {
            QString("-Dminecraft.api.discovery.host=%1/discovery").arg(root)
        };
    }
    return {
        QStringLiteral("-Dminecraft.api.env=custom"),
        QString("-Dminecraft.api.auth.host=%1").arg(root),
        QString("-Dminecraft.api.account.host=%1").arg(root),
        QString("-Dminecraft.api.session.host=%1").arg(root),
        QString("-Dminecraft.api.services.host=%1").arg(root)
    };
}

QString VanillaSkinSessionService::guavaSha1UnencodedChars(const QString& input) {
    // Guava's Hashing.sha1().hashUnencodedChars(CharSequence) feeds each UTF-16 code unit
    // in little-endian byte order (low byte, high byte) into SHA-1.
    QByteArray utf16le;
    utf16le.reserve(input.size() * 2);
    for (QChar ch : input) {
        const ushort u = ch.unicode();
        utf16le.append(static_cast<char>(u & 0xFF));
        utf16le.append(static_cast<char>((u >> 8) & 0xFF));
    }
    return QString::fromLatin1(QCryptographicHash::hash(utf16le, QCryptographicHash::Sha1).toHex());
}

bool VanillaSkinSessionService::prepopulateAssetSkinCache(const QString& assetsRootDir,
                                                          const QString& textureHash,
                                                          const QByteArray& pngBytes,
                                                          QString* writtenPathOut,
                                                          QString* errorOut) {
    if (assetsRootDir.trimmed().isEmpty() || textureHash.trimmed().isEmpty() || !isValidPngHeader(pngBytes)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid skin cache inputs.");
        return false;
    }

    const QString cacheKey = guavaSha1UnencodedChars(textureHash);
    const QString prefix = cacheKey.size() > 2 ? cacheKey.left(2) : QStringLiteral("xx");
    const QString subDir = QDir::cleanPath(assetsRootDir + "/skins/" + prefix);
    if (!QDir().mkpath(subDir)) {
        if (errorOut) *errorOut = QString("Could not create local skin cache directory '%1'.").arg(subDir);
        return false;
    }

    const QString dstPath = subDir + "/" + cacheKey;
    // Skip rewrite if identical file already exists
    {
        QFile existing(dstPath);
        if (existing.exists() && existing.size() == pngBytes.size() && existing.open(QIODevice::ReadOnly)) {
            if (existing.readAll() == pngBytes) {
                if (writtenPathOut) *writtenPathOut = dstPath;
                return true;
            }
        }
    }

    QSaveFile sf(dstPath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = QString("Could not write skin cache file '%1': %2").arg(dstPath, sf.errorString());
        return false;
    }
    if (sf.write(pngBytes) != pngBytes.size() || !sf.commit()) {
        if (errorOut) *errorOut = QString("Failed committing skin cache file '%1'.").arg(dstPath);
        return false;
    }
    if (writtenPathOut) *writtenPathOut = dstPath;
    return true;
}

QByteArray VanillaSkinSessionService::signBase64PropertySha1Rsa(const QByteArray& base64Value) const {
    if (!m_rsaKey) return {};
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) return {};

    QByteArray sigOut;
    size_t sigLen = 0;
    if (EVP_DigestSignInit(ctx, nullptr, EVP_sha1(), nullptr, m_rsaKey) == 1 &&
        EVP_DigestSignUpdate(ctx, base64Value.constData(), static_cast<size_t>(base64Value.size())) == 1 &&
        EVP_DigestSignFinal(ctx, nullptr, &sigLen) == 1 && sigLen > 0) {
        QByteArray rawSig(static_cast<int>(sigLen), '\0');
        if (EVP_DigestSignFinal(ctx, reinterpret_cast<unsigned char*>(rawSig.data()), &sigLen) == 1) {
            rawSig.resize(static_cast<int>(sigLen));
            sigOut = rawSig.toBase64();
        }
    }
    EVP_MD_CTX_free(ctx);
    return sigOut;
}

bool VanillaSkinSessionService::verifyBase64PropertySha1Rsa(const QByteArray& base64Value,
                                                            const QByteArray& base64Signature) const {
    if (!m_rsaKey || base64Signature.isEmpty()) return false;
    const QByteArray rawSig = QByteArray::fromBase64(base64Signature);
    if (rawSig.isEmpty()) return false;

    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) return false;
    const bool ok =
        EVP_DigestVerifyInit(ctx, nullptr, EVP_sha1(), nullptr, m_rsaKey) == 1 &&
        EVP_DigestVerifyUpdate(ctx, base64Value.constData(), static_cast<size_t>(base64Value.size())) == 1 &&
        EVP_DigestVerifyFinal(ctx,
                              reinterpret_cast<const unsigned char*>(rawSig.constData()),
                              static_cast<size_t>(rawSig.size())) == 1;
    EVP_MD_CTX_free(ctx);
    return ok;
}

QByteArray VanillaSkinSessionService::buildDiscoveryJson() const {
    const QString root = baseUrl().isEmpty() ? QStringLiteral("http://127.0.0.1:0") : baseUrl();

    auto mkEp = [](const QString& uri, const QStringList& validUris = {}) {
        QJsonObject o;
        o["uri"] = uri;
        if (!validUris.isEmpty()) {
            QJsonArray arr;
            for (const QString& u : validUris) arr.append(u);
            o["validUris"] = arr;
        }
        return o;
    };

    QJsonObject authEps;
    authEps["getPublicKeys"] = mkEp(root + "/publickeys");

    QJsonObject sessionEps;
    sessionEps["getProfileById"] = mkEp(root + "/session/minecraft/profile/{profileId}");
    sessionEps["join"] = mkEp(root + "/session/minecraft/join");
    sessionEps["hasJoined"] = mkEp(root + "/session/minecraft/hasJoined");
    sessionEps["verify"] = mkEp(root + "/session/minecraft/hasJoined");

    QJsonObject profileEps;
    profileEps["getTexture"] = mkEp(
        root + "/textures/{textureId}",
        {
            root + "/textures/{textureId}",
            QStringLiteral("http://textures.minecraft.net/texture/{textureId}"),
            QStringLiteral("https://textures.minecraft.net/texture/{textureId}")
        });
    profileEps["getProfilesByNames"] = mkEp(root + "/profiles/minecraft");

    QJsonObject discovery;
    discovery["product"] = QStringLiteral("minecraft");
    discovery["authentication"] = QJsonObject{{"endpoints", authEps}};
    discovery["session"] = QJsonObject{{"endpoints", sessionEps}};
    discovery["profiles"] = QJsonObject{{"endpoints", profileEps}};
    discovery["player"] = QJsonObject{{"endpoints", QJsonObject{}}};
    discovery["telemetry"] = QJsonObject{{"endpoints", QJsonObject{}}};

    QJsonObject top;
    top["environment"] = QStringLiteral("local");
    top["product"] = QStringLiteral("minecraft");
    top["discovery"] = discovery;
    return QJsonDocument(top).toJson(QJsonDocument::Compact);
}

QByteArray VanillaSkinSessionService::buildPublicKeysJson() const {
    QJsonObject keyObj;
    keyObj["publicKey"] = m_publicKeySpkiBase64;
    QJsonArray propKeys;
    propKeys.append(keyObj);

    QJsonObject root;
    root["profilePropertyKeys"] = propKeys;
    root["playerCertificateKeys"] = QJsonArray{};
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray VanillaSkinSessionService::buildProfileResponseJson(const VanillaSkinRegistration& reg) const {
    const QString texUrl = reg.useLocalTextureUrl && !baseUrl().isEmpty()
                               ? QString("%1/textures/%2").arg(baseUrl(), reg.textureSha256)
                               : QString("http://textures.minecraft.net/texture/%1").arg(reg.textureSha256);

    QJsonObject skinObj;
    skinObj["url"] = texUrl;
    if (reg.model == SkinModel::Slim) {
        skinObj["metadata"] = QJsonObject{{"model", QStringLiteral("slim")}};
    }

    QJsonObject payload;
    payload["timestamp"] = QDateTime::currentMSecsSinceEpoch();
    payload["profileId"] = reg.undashedUuid;
    payload["profileName"] = reg.username;
    payload["signatureRequired"] = true;
    payload["textures"] = QJsonObject{{"SKIN", skinObj}};

    const QByteArray payloadJson = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    const QByteArray valueBase64 = payloadJson.toBase64();
    const QByteArray sigBase64 = signBase64PropertySha1Rsa(valueBase64);

    QJsonObject prop;
    prop["name"] = QStringLiteral("textures");
    prop["value"] = QString::fromLatin1(valueBase64);
    if (!sigBase64.isEmpty()) {
        prop["signature"] = QString::fromLatin1(sigBase64);
    }

    QJsonObject resp;
    resp["id"] = reg.undashedUuid;
    resp["name"] = reg.username;
    resp["properties"] = QJsonArray{prop};
    resp["profileActions"] = QJsonArray{};
    return QJsonDocument(resp).toJson(QJsonDocument::Compact);
}

void VanillaSkinSessionService::onNewConnection() {
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket* sock = m_server->nextPendingConnection();
        if (!sock) continue;

        auto buffer = std::make_shared<QByteArray>();
        auto handled = std::make_shared<bool>(false);

        QPointer<QTcpSocket> sockPtr(sock);
        QTimer::singleShot(4000, sock, [sockPtr]() {
            if (sockPtr && sockPtr->state() == QAbstractSocket::ConnectedState) {
                sockPtr->disconnectFromHost();
            }
        });

        connect(sock, &QTcpSocket::readyRead, this, [this, sock, buffer, handled]() {
            if (*handled) return;
            buffer->append(sock->read(kMaxHttpRequestBytes - buffer->size()));
            if (buffer->size() >= kMaxHttpRequestBytes) {
                *handled = true;
                sendHttpResponse(sock, 413, "Payload Too Large", "text/plain", "Request too large");
                return;
            }
            const int hdrEnd = buffer->indexOf("\r\n\r\n");
            if (hdrEnd < 0) return;

            // Check optional Content-Length for POST bodies
            int contentLen = 0;
            const QByteArray hdrBlock = buffer->left(hdrEnd);
            for (const QByteArray& line : hdrBlock.split('\n')) {
                const QByteArray lower = line.trimmed().toLower();
                if (lower.startsWith("content-length:")) {
                    contentLen = qBound(0, lower.mid(15).trimmed().toInt(), static_cast<int>(kMaxHttpRequestBytes));
                }
            }
            if (buffer->size() < hdrEnd + 4 + contentLen) return;

            *handled = true;
            handleHttpRequest(sock, *buffer);
        });

        connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
    }
}

void VanillaSkinSessionService::handleHttpRequest(QTcpSocket* sock, const QByteArray& rawRequest) {
    const int hdrEnd = rawRequest.indexOf("\r\n\r\n");
    const QByteArray hdrBlock = hdrEnd >= 0 ? rawRequest.left(hdrEnd) : rawRequest;
    const QByteArray body = hdrEnd >= 0 ? rawRequest.mid(hdrEnd + 4) : QByteArray();

    const int firstLineEnd = hdrBlock.indexOf('\n');
    const QByteArray reqLine = (firstLineEnd >= 0 ? hdrBlock.left(firstLineEnd) : hdrBlock).trimmed();
    const QList<QByteArray> parts = reqLine.split(' ');
    if (parts.size() < 2) {
        sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Malformed request");
        return;
    }

    const QString method = QString::fromLatin1(parts[0]).toUpper();
    const QUrl url(QString::fromLatin1(parts[1]));
    const QString path = url.path();
    const QUrlQuery query(url);
    emit logMessage(LogSeverity::Info, "VanillaSkins",
                    QString("HTTP %1 %2").arg(method, path));

    // 1. Discovery endpoint (authlib 10+ / Minecraft 26.x+)
    if (method == "GET" && (path == "/discovery" || path == "/")) {
        sendHttpResponse(sock, 200, "OK", "application/json", buildDiscoveryJson());
        return;
    }

    // 2. Local session public keys (authlib 6 & authlib 10+)
    if (method == "GET" && path == "/publickeys") {
        sendHttpResponse(sock, 200, "OK", "application/json", buildPublicKeysJson());
        return;
    }

    // 3. Profile by UUID (/session/minecraft/profile/<uuid>)
    if (method == "GET" && path.startsWith("/session/minecraft/profile/")) {
        const QString rawId = path.mid(QStringLiteral("/session/minecraft/profile/").size());
        const QString normUuid = normalizeUndashedUuid(rawId);
        const auto it = m_playersByUuid.constFind(normUuid);
        if (it != m_playersByUuid.constEnd()) {
            sendHttpResponse(sock, 200, "OK", "application/json", buildProfileResponseJson(it.value()));
        } else {
            sendHttpResponse(sock, 204, "No Content", "application/json", {});
        }
        return;
    }

    // 4. Local texture PNG (/textures/<sha256>)
    if (method == "GET" && path.startsWith("/textures/")) {
        const QString hash = path.mid(QStringLiteral("/textures/").size()).trimmed().toLower();
        const auto it = m_texturesBySha256.constFind(hash);
        if (it != m_texturesBySha256.constEnd()) {
            sendHttpResponse(sock, 200, "OK", "image/png", it.value());
        } else {
            sendHttpResponse(sock, 404, "Not Found", "text/plain", "Texture not found");
        }
        return;
    }

    // 5. Local join/hasJoined for local Vanilla dedicated server testing
    if (method == "POST" && path == "/session/minecraft/join") {
        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        const QString selProf = normalizeUndashedUuid(obj.value("selectedProfile").toString());
        const QString serverId = obj.value("serverId").toString();
        const auto it = m_playersByUuid.constFind(selProf);
        if (it != m_playersByUuid.constEnd() && !serverId.isEmpty()) {
            m_joinedServerByLowerUsername.insert(it->username.toLower(), serverId);
        }
        sendHttpResponse(sock, 204, "No Content", "application/json", {});
        return;
    }

    if (method == "GET" && path == "/session/minecraft/hasJoined") {
        const QString uname = query.queryItemValue("username").trimmed().toLower();
        const QString sid = query.queryItemValue("serverId").trimmed();
        const auto uIt = m_uuidByLowerUsername.constFind(uname);
        if (uIt != m_uuidByLowerUsername.constEnd() &&
            m_joinedServerByLowerUsername.value(uname) == sid) {
            const auto pIt = m_playersByUuid.constFind(uIt.value());
            if (pIt != m_playersByUuid.constEnd()) {
                sendHttpResponse(sock, 200, "OK", "application/json", buildProfileResponseJson(pIt.value()));
                return;
            }
        }
        sendHttpResponse(sock, 204, "No Content", "application/json", {});
        return;
    }

    // 6. Bulk profile lookup by username (POST /profiles/minecraft)
    if (method == "POST" && path == "/profiles/minecraft") {
        const QJsonArray reqNames = QJsonDocument::fromJson(body).array();
        QJsonArray out;
        for (const QJsonValue& v : reqNames) {
            const QString key = v.toString().trimmed().toLower();
            const auto uIt = m_uuidByLowerUsername.constFind(key);
            if (uIt != m_uuidByLowerUsername.constEnd()) {
                const auto pIt = m_playersByUuid.constFind(uIt.value());
                if (pIt != m_playersByUuid.constEnd()) {
                    out.append(QJsonObject{{"id", pIt->undashedUuid}, {"name", pIt->username}});
                }
            }
        }
        sendHttpResponse(sock, 200, "OK", "application/json", QJsonDocument(out).toJson(QJsonDocument::Compact));
        return;
    }

    sendHttpResponse(sock, 404, "Not Found", "text/plain", "Not found");
}

void VanillaSkinSessionService::sendHttpResponse(QTcpSocket* sock,
                                                 int statusCode,
                                                 const QByteArray& statusText,
                                                 const QByteArray& contentType,
                                                 const QByteArray& body) {
    if (!sock || sock->state() != QAbstractSocket::ConnectedState) return;
    QByteArray resp;
    resp.reserve(256 + body.size());
    resp.append("HTTP/1.1 ");
    resp.append(QByteArray::number(statusCode));
    resp.append(' ');
    resp.append(statusText);
    resp.append("\r\n");
    if (statusCode != 204) {
        resp.append("Content-Type: ");
        resp.append(contentType);
        resp.append("\r\nContent-Length: ");
        resp.append(QByteArray::number(body.size()));
        resp.append("\r\n");
    }
    resp.append("Cache-Control: no-store\r\n");
    resp.append("X-Content-Type-Options: nosniff\r\n");
    resp.append("Connection: close\r\n\r\n");
    if (statusCode != 204 && !body.isEmpty()) {
        resp.append(body);
    }
    sock->write(resp);
    sock->flush();
    sock->disconnectFromHost();
}

} // namespace hiko
