#include "ServerSkinSyncService.h"
#include "DataPaths.h"
#include "MinecraftLaunchBuilder.h"

#include <QCoreApplication>
#include <QCryptographicHash>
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
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslKey>
#include <QSslServer>
#include <QTimer>
#include <QUrl>

#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <sys/stat.h>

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

bool ServerSkinSyncService::isValidPlayerUuid(const QString& uuid) {
    static const QRegularExpression rx(QStringLiteral("^[0-9a-fA-F]{32}$"));
    return rx.match(uuid).hasMatch();
}

bool ServerSkinSyncService::isValidSha256Hex(const QString& sha256) {
    static const QRegularExpression rx(QStringLiteral("^[0-9a-f]{64}$"));
    return rx.match(sha256).hasMatch();
}

bool ServerSkinSyncService::isValidOwnerAccountId(const QString& accountId) {
    static const QRegularExpression rx(QStringLiteral("^[A-Za-z0-9._-]{1,80}$"));
    return rx.match(accountId).hasMatch();
}

bool ServerSkinSyncService::isValidKeyId(const QString& keyId) {
    static const QRegularExpression rx(QStringLiteral("^(admin|pl_[0-9a-f]{16,32})$"));
    return rx.match(keyId).hasMatch();
}

bool ServerSkinSyncService::isValidNonce(const QString& nonce) {
    static const QRegularExpression rx(QStringLiteral("^[0-9a-fA-F]{16,64}$"));
    return rx.match(nonce).hasMatch();
}

bool ServerSkinSyncService::constantTimeEquals(const QByteArray& a, const QByteArray& b) {
    if (a.isEmpty() || b.isEmpty() || a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(static_cast<unsigned char>(a.at(i)) ^ static_cast<unsigned char>(b.at(i)));
    }
    return diff == 0;
}

QString ServerSkinSyncService::generateSecureRandomHex(int byteLength) {
    const int n = qBound(8, byteLength, 64);
    QByteArray raw(n, '\0');
    auto* rng = QRandomGenerator::system();
    for (int i = 0; i < n; i += 4) {
        const quint32 v = rng->generate();
        for (int b = 0; b < 4 && (i + b) < n; ++b) {
            raw[i + b] = static_cast<char>((v >> (24u - static_cast<unsigned>(b) * 8u)) & 0xFFu);
        }
    }
    return QString::fromLatin1(raw.toHex());
}

QByteArray ServerSkinSyncService::computeHmacSha256Hex(const QByteArray& keyBytes, const QByteArray& message) {
    if (keyBytes.isEmpty()) return {};
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digestLen = 0;
    if (!HMAC(EVP_sha256(),
              keyBytes.constData(), static_cast<int>(keyBytes.size()),
              reinterpret_cast<const unsigned char*>(message.constData()),
              static_cast<size_t>(message.size()),
              digest, &digestLen) || digestLen != 32) {
        return {};
    }
    return QByteArray(reinterpret_cast<const char*>(digest), static_cast<int>(digestLen)).toHex();
}

QByteArray ServerSkinSyncService::buildCanonicalSigningPayload(const QString& method,
                                                               const QString& path,
                                                               qint64 timestampSec,
                                                               const QString& nonce,
                                                               const QByteArray& body) {
    const QByteArray bodySha = QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex();
    QByteArray out;
    out.append(method.toUpper().toUtf8());
    out.append('\n');
    out.append(path.toUtf8());
    out.append('\n');
    out.append(QByteArray::number(timestampSec));
    out.append('\n');
    out.append(nonce.toLower().toUtf8());
    out.append('\n');
    out.append(bodySha);
    return out;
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
    const auto doc = QJsonDocument::fromJson(f.read(4 * 1024 * 1024));
    if (!doc.isObject()) return out;
    const QJsonArray arr = doc.object().value("skins").toArray();
    for (const auto& v : arr) {
        const QJsonObject o = v.toObject();
        SynchronizedSkinRecord r;
        r.username = o.value("username").toString();
        r.playerUuid = o.value("playerUuid").toString().trimmed().toLower().remove('-');
        if (!isValidPlayerUuid(r.playerUuid) && isValidSkinUsername(r.username)) {
            r.playerUuid = MinecraftLaunchBuilder::offlineUuidForUsername(r.username);
        }
        r.ownerAccountId = o.value("ownerAccountId").toString();
        r.model = (o.value("model").toString().compare("slim", Qt::CaseInsensitive) == 0)
                      ? SkinModel::Slim
                      : SkinModel::Classic;
        r.sha256 = o.value("sha256").toString().toLower();
        r.updatedAt = o.value("updatedAt").toString();
        r.signedTextureValue = o.value("signedTextureValue").toString();
        r.signedTextureSignature = o.value("signedTextureSignature").toString();
        if (isValidSkinUsername(r.username) && isValidSha256Hex(r.sha256)) {
            const QString texPath = serverRootDir + "/skin_sync/textures/" + r.sha256 + ".png";
            const QFileInfo tfi(texPath);
            if (tfi.exists() && tfi.isFile() && !tfi.isSymLink()) {
                out.push_back(r);
            }
        }
    }
    return out;
}

bool ServerSkinSyncService::loadEndpointStore(ServerEndpoint& ep) const {
    ep.recordsByLowerUser.clear();
    ep.lowerUserByUuid.clear();
    for (const auto& r : loadRegistryFromDisk(ep.serverRootDir)) {
        const QString lower = r.username.toLower();
        ep.recordsByLowerUser.insert(lower, r);
        if (isValidPlayerUuid(r.playerUuid)) {
            ep.lowerUserByUuid.insert(r.playerUuid, lower);
        }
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
        if (isValidPlayerUuid(r.playerUuid)) {
            o["playerUuid"] = r.playerUuid;
        }
        o["ownerAccountId"] = r.ownerAccountId;
        o["model"] = (r.model == SkinModel::Slim) ? QStringLiteral("slim") : QStringLiteral("default");
        o["sha256"] = r.sha256;
        o["updatedAt"] = r.updatedAt;
        if (!r.signedTextureValue.isEmpty() && !r.signedTextureSignature.isEmpty()) {
            o["signedTextureValue"] = r.signedTextureValue;
            o["signedTextureSignature"] = r.signedTextureSignature;
        }
        arr.append(o);
    }
    QJsonObject root;
    root["version"] = 3;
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

bool ServerSkinSyncService::loadEndpointCredentials(ServerEndpoint& ep) const {
    ep.credentialsByKeyId.clear();
    const QString credPath = ep.storeDir + "/credentials.json";
    const QFileInfo cfi(credPath);
    if (!cfi.exists() || !cfi.isFile() || cfi.isSymLink()) return true;
    QFile f(credPath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const auto doc = QJsonDocument::fromJson(f.read(2 * 1024 * 1024));
    if (!doc.isObject()) return false;
    for (const auto& v : doc.object().value("credentials").toArray()) {
        const auto o = v.toObject();
        SkinPlayerCredential c;
        c.keyId = o.value("keyId").toString();
        c.boundUsername = o.value("boundUsername").toString();
        c.ownerAccountId = o.value("ownerAccountId").toString();
        c.secretKeyHex = o.value("secretKeyHex").toString();
        c.createdAt = o.value("createdAt").toString();
        c.revoked = o.value("revoked").toBool(false);
        if (isValidKeyId(c.keyId) && c.keyId != QStringLiteral("admin")
            && isValidSkinUsername(c.boundUsername)
            && isValidOwnerAccountId(c.ownerAccountId)
            && c.secretKeyHex.size() >= 32) {
            ep.credentialsByKeyId.insert(c.keyId, c);
        }
    }
    return true;
}

bool ServerSkinSyncService::saveEndpointCredentials(const ServerEndpoint& ep, QString* errorOut) const {
    if (!QDir().mkpath(ep.storeDir)) {
        if (errorOut) *errorOut = "Failed creating server skin_sync directory for credentials.";
        return false;
    }
    QJsonArray arr;
    for (auto it = ep.credentialsByKeyId.constBegin(); it != ep.credentialsByKeyId.constEnd(); ++it) {
        const auto& c = it.value();
        QJsonObject o;
        o["keyId"] = c.keyId;
        o["boundUsername"] = c.boundUsername;
        o["ownerAccountId"] = c.ownerAccountId;
        o["secretKeyHex"] = c.secretKeyHex;
        o["createdAt"] = c.createdAt;
        o["revoked"] = c.revoked;
        arr.append(o);
    }
    QJsonObject root;
    root["version"] = 1;
    root["credentials"] = arr;

    const QString credPath = ep.storeDir + "/credentials.json";
    QSaveFile sf(credPath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || sf.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0
        || !sf.commit()) {
        if (errorOut) *errorOut = "Failed saving server skin_sync credentials.";
        return false;
    }
    ::chmod(QFile::encodeName(credPath).constData(), 0600);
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

bool ServerSkinSyncService::ensureServerTlsCertificate(const QString& storeDir,
                                                       const QString& bindAddress,
                                                       QByteArray* certPemOut,
                                                       QByteArray* keyPemOut,
                                                       QString* sha256FingerprintOut,
                                                       QString* errorOut) {
    if (!QDir().mkpath(storeDir)) {
        if (errorOut) *errorOut = QStringLiteral("Failed creating skin_sync directory for TLS certificate.");
        return false;
    }
    const QString certPath = storeDir + "/tls-cert.pem";
    const QString keyPath = storeDir + "/tls-key.pem";

    auto tryLoadExisting = [&]() -> bool {
        const QFileInfo cfi(certPath);
        const QFileInfo kfi(keyPath);
        if (!cfi.exists() || !kfi.exists() || cfi.isSymLink() || kfi.isSymLink()) return false;
        QFile cf(certPath);
        QFile kf(keyPath);
        if (!cf.open(QIODevice::ReadOnly) || !kf.open(QIODevice::ReadOnly)) return false;
        const QByteArray cPem = cf.read(65536);
        const QByteArray kPem = kf.read(65536);
        const QSslCertificate cert(cPem, QSsl::Pem);
        const QSslKey key(kPem, QSsl::Ec, QSsl::Pem);
        if (cert.isNull() || key.isNull() || cert.expiryDate() <= QDateTime::currentDateTimeUtc().addDays(7)) {
            return false;
        }
        if (certPemOut) *certPemOut = cPem;
        if (keyPemOut) *keyPemOut = kPem;
        if (sha256FingerprintOut) {
            *sha256FingerprintOut = QString::fromLatin1(cert.digest(QCryptographicHash::Sha256).toHex()).toLower();
        }
        return true;
    };

    if (tryLoadExisting()) {
        return true;
    }

    // Generate a fresh ECDSA P-256 self-signed X.509 certificate for pinned ZeroTier/LAN TLS transport
    EVP_PKEY* pkey = EVP_EC_gen("prime256v1");
    if (!pkey) {
        if (errorOut) *errorOut = QStringLiteral("OpenSSL failed to generate ECDSA P-256 keypair.");
        return false;
    }
    X509* x509 = X509_new();
    if (!x509) {
        EVP_PKEY_free(pkey);
        if (errorOut) *errorOut = QStringLiteral("OpenSSL failed to allocate X509 certificate.");
        return false;
    }

    X509_set_version(x509, 2); // X.509 v3
    ASN1_INTEGER_set(X509_get_serialNumber(x509), static_cast<long>(QRandomGenerator::system()->generate() & 0x7FFFFFFFu));
    X509_gmtime_adj(X509_getm_notBefore(x509), -300);
    X509_gmtime_adj(X509_getm_notAfter(x509), 60L * 60L * 24L * 365L * 3L); // 3 years
    X509_set_pubkey(x509, pkey);

    X509_NAME* name = X509_NAME_new();
    if (name) {
        const QByteArray cn = QStringLiteral("hikoLauncher-cosmetic-%1").arg(bindAddress.left(40)).toUtf8();
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_UTF8,
                                   reinterpret_cast<const unsigned char*>(cn.constData()), -1, -1, 0);
        X509_set_subject_name(x509, name);
        X509_set_issuer_name(x509, name);
        X509_NAME_free(name);
    }

    // Add SubjectAltName for the explicit bind IP (IP:...) so TLS peer verification matches cleanly
    QHostAddress parsedAddr;
    if (parsedAddr.setAddress(bindAddress)) {
        const QByteArray sanStr = QByteArray("IP:") + bindAddress.toUtf8();
        X509V3_CTX ctx;
        X509V3_set_ctx_nodb(&ctx);
        X509V3_set_ctx(&ctx, x509, x509, nullptr, nullptr, 0);
        X509_EXTENSION* ext = X509V3_EXT_conf_nid(nullptr, &ctx, NID_subject_alt_name,
                                                  const_cast<char*>(sanStr.constData()));
        if (ext) {
            X509_add_ext(x509, ext, -1);
            X509_EXTENSION_free(ext);
        }
    }

    const int signOk = X509_sign(x509, pkey, EVP_sha256());
    QByteArray certPem;
    QByteArray keyPem;
    if (signOk > 0) {
        BIO* cBio = BIO_new(BIO_s_mem());
        BIO* kBio = BIO_new(BIO_s_mem());
        if (cBio && kBio && PEM_write_bio_X509(cBio, x509) == 1 &&
            PEM_write_bio_PrivateKey(kBio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1) {
            char* cData = nullptr;
            const long cLen = BIO_get_mem_data(cBio, &cData);
            if (cData && cLen > 0) certPem = QByteArray(cData, static_cast<int>(cLen));
            char* kData = nullptr;
            const long kLen = BIO_get_mem_data(kBio, &kData);
            if (kData && kLen > 0) keyPem = QByteArray(kData, static_cast<int>(kLen));
        }
        if (cBio) BIO_free(cBio);
        if (kBio) BIO_free(kBio);
    }
    X509_free(x509);
    EVP_PKEY_free(pkey);

    if (certPem.isEmpty() || keyPem.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Failed encoding ECDSA P-256 TLS certificate to PEM.");
        return false;
    }

    {
        QSaveFile sf(certPath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(certPem) != certPem.size() || !sf.commit()) {
            if (errorOut) *errorOut = QStringLiteral("Failed saving server TLS certificate.");
            return false;
        }
        ::chmod(QFile::encodeName(certPath).constData(), 0644);
    }
    {
        QSaveFile sf(keyPath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(keyPem) != keyPem.size() || !sf.commit()) {
            if (errorOut) *errorOut = QStringLiteral("Failed saving server TLS private key.");
            return false;
        }
        ::chmod(QFile::encodeName(keyPath).constData(), 0600);
    }

    const QSslCertificate parsed(certPem, QSsl::Pem);
    if (parsed.isNull()) {
        if (errorOut) *errorOut = QStringLiteral("Generated TLS certificate could not be parsed by Qt SSL.");
        return false;
    }
    if (certPemOut) *certPemOut = certPem;
    if (keyPemOut) *keyPemOut = keyPem;
    if (sha256FingerprintOut) {
        *sha256FingerprintOut = QString::fromLatin1(parsed.digest(QCryptographicHash::Sha256).toHex()).toLower();
    }
    return true;
}

bool ServerSkinSyncService::startForServer(const QString& serverId,
                                           const QString& serverRootDir,
                                           const QString& serverName,
                                           const QString& bindAddress,
                                           int port,
                                           const QString& adminSecretToken,
                                           QString* errorOut,
                                           bool tlsEnabled) {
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
    if (adminSecretToken.trimmed().size() < 16) {
        if (errorOut) *errorOut = "Skin sync service requires a valid local host admin signing secret.";
        return false;
    }

    QHostAddress addr;
    if (!addr.setAddress(trimmedBind) ||
        addr == QHostAddress::Any || addr == QHostAddress::AnyIPv4 || addr == QHostAddress::AnyIPv6) {
        if (errorOut) *errorOut = QString("Refusing wildcard or invalid bind IP address '%1' for skin sync service.").arg(trimmedBind);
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
    ep.tlsEnabled = tlsEnabled;
    const QString hostFmt = trimmedBind.contains(':') ? QString("[%1]").arg(trimmedBind) : trimmedBind;
    const QString scheme = tlsEnabled ? QStringLiteral("https") : QStringLiteral("http");
    ep.cosmeticBaseUrl = QString("%1://%2:%3").arg(scheme, hostFmt).arg(port);
    ep.rootUrl = ep.cosmeticBaseUrl + QStringLiteral("/csl/");
    ep.adminSecretUtf8 = adminSecretToken.trimmed().toUtf8();

    if (!QDir().mkpath(ep.texturesDir)) {
        if (errorOut) *errorOut = "Unable to create server skin_sync storage directory.";
        return false;
    }
    loadEndpointStore(ep);
    loadEndpointCredentials(ep);

    QTcpServer* tcp = nullptr;
    if (tlsEnabled) {
        QByteArray certPem;
        QByteArray keyPem;
        QString fp;
        QString certErr;
        if (!ensureServerTlsCertificate(ep.storeDir, trimmedBind, &certPem, &keyPem, &fp, &certErr)) {
            if (errorOut) *errorOut = certErr;
            return false;
        }
        QSslConfiguration sslCfg = QSslConfiguration::defaultConfiguration();
        sslCfg.setProtocol(QSsl::TlsV1_2OrLater);
        sslCfg.setLocalCertificate(QSslCertificate(certPem, QSsl::Pem));
        sslCfg.setPrivateKey(QSslKey(keyPem, QSsl::Ec, QSsl::Pem));
        sslCfg.setPeerVerifyMode(QSslSocket::VerifyNone); // Clients authenticate via HMAC-SHA256 & pin our cert fingerprint!
        auto* sslServer = new QSslServer(this);
        sslServer->setSslConfiguration(sslCfg);
        ep.certFingerprintSha256 = fp;
        tcp = sslServer;
    } else {
        tcp = new QTcpServer(this);
    }

    if (!tcp->listen(addr, static_cast<quint16>(port))) {
        const QString err = QString("Failed binding skin sync %1 endpoint on %2:%3: %4")
                                .arg(tlsEnabled ? "HTTPS/TLS" : "HTTP", trimmedBind).arg(port).arg(tcp->errorString());
        delete tcp;
        if (errorOut) *errorOut = err;
        return false;
    }
    ep.tcpServer = tcp;
    m_endpoints.insert(serverId, ep);

    if (tlsEnabled) {
        auto* sslServer = static_cast<QSslServer*>(tcp);
        connect(sslServer, &QSslServer::pendingConnectionAvailable, this, [this, serverId]() {
            handleNewConnection(serverId);
        });
    } else {
        connect(tcp, &QTcpServer::newConnection, this, [this, serverId]() {
            handleNewConnection(serverId);
        });
    }

    emit logMessage(LogSeverity::Info, "SkinSync",
                    QString("Started authenticated multiplayer skin sync for '%1' at %2 (%3, %4 stored skin%5, HMAC-SHA256 auth%6).")
                        .arg(serverName, ep.cosmeticBaseUrl, tlsEnabled ? "TLS pinned" : "HTTP local")
                        .arg(ep.recordsByLowerUser.size())
                        .arg(ep.recordsByLowerUser.size() == 1 ? "" : "s",
                             tlsEnabled ? (QStringLiteral(", fp=") + ep.certFingerprintSha256.left(16)) : QString()));
    return true;
}

void ServerSkinSyncService::stopForServer(const QString& serverId) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) return;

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
    st.tlsEnabled = it->tlsEnabled;
    st.bindAddress = it->bindAddress;
    st.port = it->port;
    st.rootUrl = it->rootUrl;
    st.cosmeticBaseUrl = it->cosmeticBaseUrl;
    st.certFingerprintSha256 = it->certFingerprintSha256;
    st.skinCount = it->recordsByLowerUser.size();
    int activeCreds = 0;
    for (auto cit = it->credentialsByKeyId.constBegin(); cit != it->credentialsByKeyId.constEnd(); ++cit) {
        if (!cit.value().revoked) ++activeCreds;
    }
    st.activePlayerCredentials = activeCreds;
    st.totalTextureBytes = computeTextureStorageBytes(*it);
    return st;
}

bool ServerSkinSyncService::isRunningForServer(const QString& serverId) const {
    return statusForServer(serverId).running;
}

SkinPlayerCredential ServerSkinSyncService::issuePlayerCredentialDirect(const QString& serverId,
                                                                        const QString& boundUsername,
                                                                        const QString& ownerAccountId,
                                                                        QString* errorOut) {
    SkinPlayerCredential out;
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return out;
    }
    const QString user = boundUsername.trimmed();
    const QString owner = ownerAccountId.trimmed();
    if (!isValidSkinUsername(user)) {
        if (errorOut) *errorOut = "Invalid Minecraft username for player credential.";
        return out;
    }
    if (!isValidOwnerAccountId(owner)) {
        if (errorOut) *errorOut = "Invalid owner account ID for player credential.";
        return out;
    }
    if (it->credentialsByKeyId.size() >= kMaxCredentialsPerServer) {
        if (errorOut) *errorOut = "Maximum per-server player credentials reached.";
        return out;
    }
    // Block issuing a credential for a username already actively owned by a DIFFERENT account
    const QString lower = user.toLower();
    if (it->recordsByLowerUser.contains(lower)) {
        const auto& existing = it->recordsByLowerUser[lower];
        if (!existing.ownerAccountId.isEmpty() && existing.ownerAccountId != owner) {
            if (errorOut) *errorOut = QString("Username '%1' is already bound to a different account.").arg(user);
            return out;
        }
    }

    out.keyId = QStringLiteral("pl_") + generateSecureRandomHex(8);
    out.boundUsername = user;
    out.ownerAccountId = owner;
    out.secretKeyHex = generateSecureRandomHex(32);
    out.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    out.revoked = false;
    it->credentialsByKeyId.insert(out.keyId, out);
    if (!saveEndpointCredentials(*it, errorOut)) {
        it->credentialsByKeyId.remove(out.keyId);
        return {};
    }
    return out;
}

bool ServerSkinSyncService::revokePlayerCredentialDirect(const QString& serverId,
                                                         const QString& keyId,
                                                         QString* errorOut) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return false;
    }
    auto cit = it->credentialsByKeyId.find(keyId.trimmed());
    if (cit == it->credentialsByKeyId.end()) {
        if (errorOut) *errorOut = "Credential keyId not found.";
        return false;
    }
    cit->revoked = true;
    return saveEndpointCredentials(*it, errorOut);
}

bool ServerSkinSyncService::rotateAdminTokenDirect(const QString& serverId,
                                                   const QString& newAdminSecretToken,
                                                   QString* errorOut) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return false;
    }
    if (newAdminSecretToken.trimmed().size() < 16) {
        if (errorOut) *errorOut = "New admin secret must be at least 16 characters.";
        return false;
    }
    it->adminSecretUtf8 = newAdminSecretToken.trimmed().toUtf8();
    it->seenNoncesExpirySec.clear();
    return true;
}

QVector<SkinPlayerCredential> ServerSkinSyncService::listPlayerCredentials(const QString& serverId) const {
    QVector<SkinPlayerCredential> out;
    auto it = m_endpoints.constFind(serverId);
    if (it == m_endpoints.constEnd()) return out;
    for (auto cit = it->credentialsByKeyId.constBegin(); cit != it->credentialsByKeyId.constEnd(); ++cit) {
        out.push_back(cit.value());
    }
    return out;
}

SkinInviteCode ServerSkinSyncService::issuePlayerInviteCodeDirect(const QString& serverId,
                                                                  const QString& boundUsername,
                                                                  int ttlSeconds,
                                                                  QString* errorOut) {
    SkinInviteCode inv;
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return inv;
    }
    const QString user = boundUsername.trimmed();
    if (!user.isEmpty() && !isValidSkinUsername(user)) {
        if (errorOut) *errorOut = "Invalid pre-bound username for invite code.";
        return inv;
    }
    // Prune expired invites
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (auto iit = it->invitesByCode.begin(); iit != it->invitesByCode.end(); ) {
        if (iit.value().used || iit.value().expiresAtMs <= nowMs) iit = it->invitesByCode.erase(iit);
        else ++iit;
    }
    if (it->invitesByCode.size() >= 128) {
        if (errorOut) *errorOut = "Too many active pending invite codes.";
        return inv;
    }
    inv.code = generateSecureRandomHex(16);
    inv.boundUsername = user;
    inv.expiresAtMs = nowMs + static_cast<qint64>(qBound(60, ttlSeconds, 86400)) * 1000LL;
    inv.used = false;
    it->invitesByCode.insert(inv.code, inv);
    return inv;
}

bool ServerSkinSyncService::upsertSkinInternal(ServerEndpoint& ep,
                                               const QString& username,
                                               const QString& ownerAccountId,
                                               const QByteArray& rawPngBytes,
                                               SkinModel model,
                                               bool allowOwnerOverride,
                                               int* httpStatusOut,
                                               QString* sha256Out,
                                               QString* errorOut,
                                               const QString& playerUuid) {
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
        return fail(400, "Invalid or missing server-verified account owner identifier.");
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

    SynchronizedSkinRecord rec = ep.recordsByLowerUser.value(lowerKey);
    const QString prevUuid = rec.playerUuid;
    const bool textureChanged = (rec.sha256 != val.sha256);
    rec.username = user;
    const QString normUuid = playerUuid.trimmed().toLower().remove('-');
    if (isValidPlayerUuid(normUuid)) {
        rec.playerUuid = normUuid;
    } else if (!isValidPlayerUuid(rec.playerUuid)) {
        rec.playerUuid = MinecraftLaunchBuilder::offlineUuidForUsername(user);
    }
    rec.ownerAccountId = owner;
    rec.model = model;
    rec.sha256 = val.sha256;
    rec.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    if (textureChanged) {
        // Clear any stale experimental signed Vanilla property when the PNG changes
        rec.signedTextureValue.clear();
        rec.signedTextureSignature.clear();
    }
    if (!prevUuid.isEmpty() && prevUuid != rec.playerUuid) {
        ep.lowerUserByUuid.remove(prevUuid);
    }
    ep.recordsByLowerUser.insert(lowerKey, rec);
    if (isValidPlayerUuid(rec.playerUuid)) {
        ep.lowerUserByUuid.insert(rec.playerUuid, lowerKey);
    }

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

    if (!existing.playerUuid.isEmpty()) {
        ep.lowerUserByUuid.remove(existing.playerUuid);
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
                                             QString* errorOut,
                                             const QString& playerUuid) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return false;
    }
    int status = 200;
    return upsertSkinInternal(*it, username, ownerAccountId, rawPngBytes, model,
                              allowOwnerOverride, &status, sha256Out, errorOut, playerUuid);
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

    // Update any active per-player credential bound to this owner+oldUsername
    bool credsChanged = false;
    for (auto cit = it->credentialsByKeyId.begin(); cit != it->credentialsByKeyId.end(); ++cit) {
        if (!cit->revoked && cit->ownerAccountId == ownerAccountId.trimmed()
            && cit->boundUsername.compare(oldUsername.trimmed(), Qt::CaseInsensitive) == 0) {
            cit->boundUsername = newTrim;
            credsChanged = true;
        }
    }
    if (credsChanged) saveEndpointCredentials(*it);

    const bool ok = saveEndpointStore(*it, errorOut);
    if (ok) emit skinsChanged(serverId, it->recordsByLowerUser.size());
    return ok;
}

bool ServerSkinSyncService::setVanillaSignedTextureDirect(const QString& serverId,
                                                          const QString& username,
                                                          const QString& signedValue,
                                                          const QString& signedSignature,
                                                          QString* errorOut) {
    auto it = m_endpoints.find(serverId);
    if (it == m_endpoints.end()) {
        if (errorOut) *errorOut = "Skin sync service is not running for this server.";
        return false;
    }
    const QString lowerKey = username.trimmed().toLower();
    if (!it->recordsByLowerUser.contains(lowerKey)) {
        if (errorOut) *errorOut = "No synchronized skin record exists for username.";
        return false;
    }
    it->recordsByLowerUser[lowerKey].signedTextureValue = signedValue.trimmed();
    it->recordsByLowerUser[lowerKey].signedTextureSignature = signedSignature.trimmed();
    return saveEndpointStore(*it, errorOut);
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
    // Evict ONLY expired windows when table grows >256; if still full, evict oldest non-matching window.
    // NEVER wipe the entire table (prevents rate-limit bypass via IP rotation: HIKO-SEC-009)!
    if (ep.rateByIp.size() >= 256 && !ep.rateByIp.contains(peerIp)) {
        for (auto it = ep.rateByIp.begin(); it != ep.rateByIp.end(); ) {
            if ((nowMs - it.value().windowStartMs) >= 60000) it = ep.rateByIp.erase(it);
            else ++it;
        }
        if (ep.rateByIp.size() >= 256) {
            auto oldestIt = ep.rateByIp.begin();
            for (auto it = ep.rateByIp.begin(); it != ep.rateByIp.end(); ++it) {
                if (it.value().windowStartMs < oldestIt.value().windowStartMs) oldestIt = it;
            }
            if (oldestIt != ep.rateByIp.end()) ep.rateByIp.erase(oldestIt);
        }
    }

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
    return true;
}

ServerSkinSyncService::AuthenticatedCaller ServerSkinSyncService::authenticateSignedRequest(
    ServerEndpoint& ep,
    const PendingHttpConn& conn,
    const QByteArray& body) {
    AuthenticatedCaller res;
    // Explicitly reject legacy cleartext X-Hiko-Skin-Token authentication (HIKO-SEC-001)
    if (conn.headers.contains("x-hiko-skin-token") && !conn.headers.contains("x-hiko-signature")) {
        res.httpStatus = 401;
        res.errorMessage = "Cleartext X-Hiko-Skin-Token is disabled; HMAC-SHA256 signed credentials are required.";
        return res;
    }

    const QString keyId = conn.headers.value("x-hiko-key-id").trimmed();
    const QString tsStr = conn.headers.value("x-hiko-timestamp").trimmed();
    const QString nonce = conn.headers.value("x-hiko-nonce").trimmed().toLower();
    const QByteArray sigHex = conn.headers.value("x-hiko-signature").trimmed().toLower().toUtf8();

    if (!isValidKeyId(keyId) || !isValidNonce(nonce) || !isValidSha256Hex(QString::fromLatin1(sigHex))) {
        res.httpStatus = 401;
        res.errorMessage = "Missing or malformed HMAC authentication headers (X-Hiko-Key-Id, Timestamp, Nonce, Signature).";
        return res;
    }

    bool tsOk = false;
    const qint64 tsSec = tsStr.toLongLong(&tsOk);
    const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
    if (!tsOk || qAbs(nowSec - tsSec) > kMaxClockSkewSeconds) {
        res.httpStatus = 401;
        res.errorMessage = "Request timestamp expired or outside allowed clock skew window.";
        return res;
    }

    // Prune expired nonces and block replay
    const QString nonceKey = keyId + ":" + nonce;
    if (ep.seenNoncesExpirySec.contains(nonceKey)) {
        res.httpStatus = 401;
        res.errorMessage = "Replayed request nonce rejected.";
        return res;
    }
    if (ep.seenNoncesExpirySec.size() >= kMaxNonceCacheEntries) {
        for (auto nit = ep.seenNoncesExpirySec.begin(); nit != ep.seenNoncesExpirySec.end(); ) {
            if (nit.value() <= nowSec) nit = ep.seenNoncesExpirySec.erase(nit);
            else ++nit;
        }
        if (ep.seenNoncesExpirySec.size() >= kMaxNonceCacheEntries) {
            res.httpStatus = 503;
            res.errorMessage = "Replay cache saturated; retry shortly.";
            return res;
        }
    }

    QByteArray secretBytes;
    if (keyId == QStringLiteral("admin")) {
        secretBytes = ep.adminSecretUtf8;
        res.isAdmin = true;
        res.keyId = keyId;
        res.ownerAccountId = QStringLiteral("server-admin");
    } else {
        auto cit = ep.credentialsByKeyId.constFind(keyId);
        if (cit == ep.credentialsByKeyId.constEnd() || cit->revoked) {
            res.httpStatus = 401;
            res.errorMessage = "Unknown or revoked player skin credential.";
            return res;
        }
        secretBytes = cit->secretKeyHex.toUtf8();
        res.isAdmin = false;
        res.keyId = cit->keyId;
        res.boundUsername = cit->boundUsername;
        res.ownerAccountId = cit->ownerAccountId;
    }

    const QByteArray canonical = buildCanonicalSigningPayload(conn.method, conn.path, tsSec, nonce, body);
    const QByteArray expectedHex = computeHmacSha256Hex(secretBytes, canonical);
    if (!constantTimeEquals(sigHex, expectedHex)) {
        res.httpStatus = 401;
        res.errorMessage = "Invalid HMAC-SHA256 request signature.";
        return res;
    }

    ep.seenNoncesExpirySec.insert(nonceKey, nowSec + kMaxClockSkewSeconds + 15);
    res.ok = true;
    res.httpStatus = 200;
    return res;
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

    // Strictly bounded read so a single TCP burst cannot spike RAM before cap checks (HIKO-SEC-009)
    const qint64 hardBufCap = kMaxHttpHeaderBytes + kMaxHttpBodyBytes + 16;
    const qint64 maxToRead = hardBufCap - it->buffer.size();
    if (maxToRead <= 0) {
        it->handled = true;
        sendHttpResponse(sock, 413, "Payload Too Large", "text/plain", "Request exceeds safety buffer limit");
        return;
    }
    it->buffer.append(sock->read(maxToRead));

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

        bool sawContentLength = false;
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines[i].trimmed();
            if (line.isEmpty()) continue;
            const int colon = line.indexOf(':');
            if (colon <= 0) {
                it->handled = true;
                sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Malformed HTTP header");
                return;
            }
            const QString key = QString::fromLatin1(line.left(colon)).trimmed().toLower();
            const QString val = QString::fromUtf8(line.mid(colon + 1)).trimmed();
            if (key == QStringLiteral("transfer-encoding")) {
                it->handled = true;
                sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Transfer-Encoding is not supported");
                return;
            }
            if (key == QStringLiteral("content-length")) {
                if (sawContentLength) {
                    it->handled = true;
                    sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Duplicate Content-Length header rejected");
                    return;
                }
                sawContentLength = true;
            }
            it->headers.insert(key, val);
        }

        if (sawContentLength) {
            bool lenOk = false;
            it->contentLength = it->headers.value("content-length").toLongLong(&lenOk);
            if (!lenOk || it->contentLength < 0 || it->contentLength > kMaxHttpBodyBytes) {
                it->handled = true;
                sendHttpResponse(sock, 413, "Payload Too Large", "text/plain", "Invalid or oversized Content-Length");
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
        o["authProtocol"] = "hmac-sha256-v1";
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

    // 3. GET /csl/textures/{sha256}
    if ((conn.method == "GET" || conn.method == "HEAD") && conn.path.startsWith("/csl/textures/")) {
        QString hash = conn.path.mid(QStringLiteral("/csl/textures/").size());
        if (hash.endsWith(".png", Qt::CaseInsensitive)) hash.chop(4);
        hash = hash.toLower();
        if (!isValidSha256Hex(hash)) {
            sendHttpResponse(sock, 400, "Bad Request", "text/plain", "Invalid texture hash");
            return;
        }
        const QString texPath = ep.texturesDir + "/" + hash + ".png";
        const QFileInfo tfi(texPath);
        if (!DataPaths::isPathStrictlyInside(ep.texturesDir, texPath) || !tfi.exists() || !tfi.isFile() || tfi.isSymLink()) {
            sendHttpResponse(sock, 404, "Not Found", "text/plain", "Texture not found");
            return;
        }
        QFile f(texPath);
        if (!f.open(QIODevice::ReadOnly)) {
            sendHttpResponse(sock, 500, "Internal Server Error", "text/plain", "Failed reading texture");
            return;
        }
        const QByteArray pngBytes = f.read(kMaxHttpBodyBytes);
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

    // 5. GET /hiko/v1/vanilla-signed/{username}.json (optional experimental genuine Mojang-signed texture pair)
    if ((conn.method == "GET" || conn.method == "HEAD")
        && conn.path.startsWith("/hiko/v1/vanilla-signed/") && conn.path.endsWith(".json")) {
        const int prefLen = QStringLiteral("/hiko/v1/vanilla-signed/").size();
        const QString rawUser = QUrl::fromPercentEncoding(
            conn.path.mid(prefLen, conn.path.size() - prefLen - 5).toUtf8());
        if (!isValidSkinUsername(rawUser)) {
            sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid username"})");
            return;
        }
        const QString lowerKey = rawUser.toLower();
        if (!ep.recordsByLowerUser.contains(lowerKey)
            || ep.recordsByLowerUser[lowerKey].signedTextureValue.isEmpty()
            || ep.recordsByLowerUser[lowerKey].signedTextureSignature.isEmpty()) {
            sendHttpResponse(sock, 404, "Not Found", "application/json",
                             R"({"error":"No signed Vanilla texture available for this player"})");
            return;
        }
        const auto& rec = ep.recordsByLowerUser[lowerKey];
        QJsonObject o;
        o["username"] = rec.username;
        o["name"] = "textures";
        o["value"] = rec.signedTextureValue;
        o["signature"] = rec.signedTextureSignature;
        const QByteArray payload = QJsonDocument(o).toJson(QJsonDocument::Compact);
        sendHttpResponse(sock, 200, "OK", "application/json",
                         conn.method == "HEAD" ? QByteArray() : payload,
                         "Cache-Control: no-cache, no-store, must-revalidate\r\n");
        return;
    }

    // 6. POST /hiko/v1/register (single-use expiring invite redemption -> narrowly scoped player credential)
    if (conn.method == "POST" && conn.path == "/hiko/v1/register") {
        const QByteArray body = conn.buffer.mid(conn.headerEndPos, static_cast<int>(conn.contentLength));
        const auto doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid JSON registration payload"})");
            return;
        }
        const QString code = doc.object().value("inviteCode").toString().trimmed().toLower();
        const QString reqUser = doc.object().value("username").toString().trimmed();
        if (code.size() < 16 || !isValidSkinUsername(reqUser)) {
            sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid inviteCode or username"})");
            return;
        }
        auto iit = ep.invitesByCode.find(code);
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (iit == ep.invitesByCode.end() || iit->used || iit->expiresAtMs <= nowMs) {
            sendHttpResponse(sock, 401, "Unauthorized", "application/json", R"({"error":"Invalid, used, or expired invite code"})");
            return;
        }
        if (!iit->boundUsername.isEmpty() && iit->boundUsername.compare(reqUser, Qt::CaseInsensitive) != 0) {
            sendHttpResponse(sock, 403, "Forbidden", "application/json", R"({"error":"Invite code is bound to a different username"})");
            return;
        }
        const QString targetUser = iit->boundUsername.isEmpty() ? reqUser : iit->boundUsername;
        const QString derivedOwner = QStringLiteral("invited_") + generateSecureRandomHex(8);
        QString credErr;
        const auto cred = issuePlayerCredentialDirect(ep.serverId, targetUser, derivedOwner, &credErr);
        if (cred.keyId.isEmpty()) {
            QJsonObject e; e["error"] = credErr;
            sendHttpResponse(sock, 409, "Conflict", "application/json", QJsonDocument(e).toJson(QJsonDocument::Compact));
            return;
        }
        iit->used = true;
        ep.invitesByCode.erase(iit);

        QJsonObject ok;
        ok["ok"] = true;
        ok["keyId"] = cred.keyId;
        ok["secretKey"] = cred.secretKeyHex;
        ok["boundUsername"] = cred.boundUsername;
        sendHttpResponse(sock, 200, "OK", "application/json", QJsonDocument(ok).toJson(QJsonDocument::Compact));
        return;
    }

    // 7. PUT / DELETE /hiko/v1/skins/{username} (HMAC-SHA256 replay-resistant, separated-privilege auth!)
    if ((conn.method == "PUT" || conn.method == "DELETE") && conn.path.startsWith("/hiko/v1/skins/")) {
        const QByteArray body = conn.buffer.mid(conn.headerEndPos, static_cast<int>(conn.contentLength));
        const auto caller = authenticateSignedRequest(ep, conn, body);
        if (!caller.ok) {
            QJsonObject e; e["error"] = caller.errorMessage;
            sendHttpResponse(sock, caller.httpStatus, "Unauthorized", "application/json",
                             QJsonDocument(e).toJson(QJsonDocument::Compact));
            return;
        }

        const QString rawUser = QUrl::fromPercentEncoding(
            conn.path.mid(QStringLiteral("/hiko/v1/skins/").size()).toUtf8());
        if (!isValidSkinUsername(rawUser)) {
            sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid username"})");
            return;
        }

        // Enforce strict per-player scope: ordinary player credentials may ONLY modify their own boundUsername!
        if (!caller.isAdmin && rawUser.compare(caller.boundUsername, Qt::CaseInsensitive) != 0) {
            sendHttpResponse(sock, 403, "Forbidden", "application/json",
                             R"({"error":"Player credential is not authorized to modify another player's skin"})");
            return;
        }

        // Derive ownerAccountId strictly from the server-verified credential (never from untrusted player headers!).
        // Only the local host admin role may specify an explicit ownerAccountId when syncing local host accounts.
        QString effectiveOwner = caller.ownerAccountId;
        if (caller.isAdmin) {
            const QString adminOwnerHdr = conn.headers.value("x-hiko-account-id").trimmed();
            if (isValidOwnerAccountId(adminOwnerHdr)) effectiveOwner = adminOwnerHdr;
        }

        int statusCode = 200;
        QString errMsg;
        if (conn.method == "PUT") {
            const QString modelHdr = conn.headers.value("x-hiko-skin-model").trimmed().toLower();
            if (!modelHdr.isEmpty() && modelHdr != "classic" && modelHdr != "default" && modelHdr != "slim") {
                sendHttpResponse(sock, 400, "Bad Request", "application/json",
                                 R"json({"error":"Invalid X-Hiko-Skin-Model (expected classic or slim)"})json");
                return;
            }
            const QString uuidHdr = conn.headers.value("x-hiko-player-uuid").trimmed().toLower().remove('-');
            if (!uuidHdr.isEmpty() && !isValidPlayerUuid(uuidHdr)) {
                sendHttpResponse(sock, 400, "Bad Request", "application/json",
                                 R"json({"error":"Invalid X-Hiko-Player-Uuid (expected 32 hex chars)"})json");
                return;
            }
            const SkinModel model = (modelHdr == "slim") ? SkinModel::Slim : SkinModel::Classic;
            QString shaOut;
            if (!upsertSkinInternal(ep, rawUser, effectiveOwner, body, model, false, &statusCode, &shaOut, &errMsg, uuidHdr)) {
                QJsonObject e;
                e["error"] = errMsg;
                sendHttpResponse(sock, statusCode, "Error", "application/json",
                                 QJsonDocument(e).toJson(QJsonDocument::Compact));
                return;
            }
            QJsonObject ok;
            ok["ok"] = true;
            ok["username"] = rawUser;
            ok["uuid"] = ep.recordsByLowerUser.value(rawUser.toLower()).playerUuid;
            ok["sha256"] = shaOut;
            ok["model"] = (model == SkinModel::Slim) ? "slim" : "default";
            sendHttpResponse(sock, 200, "OK", "application/json",
                             QJsonDocument(ok).toJson(QJsonDocument::Compact));
            return;
        } else {
            if (!removeSkinInternal(ep, rawUser, effectiveOwner, false, &statusCode, &errMsg)) {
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

    // 8. Authenticated ZeroTier/LAN Cosmetic Sync Read Endpoints (v0.6.0, §10):
    //    GET /hiko/v1/cosmetics/by-uuid/{uuid}
    //    GET /hiko/v1/cosmetics/by-name/{username}
    //    GET /hiko/v1/cosmetics/textures/{sha256}
    //    GET /hiko/v1/cosmetics/list
    // Strictly require valid HMAC-SHA256 peer/admin credential (ZeroTier membership alone is NEVER proof of authorization!).
    if ((conn.method == "GET" || conn.method == "HEAD") && conn.path.startsWith("/hiko/v1/cosmetics/")) {
        const AuthenticatedCaller caller = authenticateSignedRequest(ep, conn, QByteArray());
        if (!caller.ok) {
            QJsonObject e;
            e["error"] = caller.errorMessage;
            sendHttpResponse(sock, caller.httpStatus, "Unauthorized", "application/json",
                             QJsonDocument(e).toJson(QJsonDocument::Compact));
            return;
        }

        if (conn.path == "/hiko/v1/cosmetics/list") {
            QJsonArray arr;
            for (auto it = ep.recordsByLowerUser.constBegin(); it != ep.recordsByLowerUser.constEnd(); ++it) {
                const auto& r = it.value();
                QJsonObject o;
                o["username"] = r.username;
                o["uuid"] = r.playerUuid;
                o["model"] = (r.model == SkinModel::Slim) ? "slim" : "default";
                o["sha256"] = r.sha256;
                o["updatedAt"] = r.updatedAt;
                arr.append(o);
            }
            QJsonObject root;
            root["ok"] = true;
            root["cosmetics"] = arr;
            const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
            sendHttpResponse(sock, 200, "OK", "application/json",
                             conn.method == "HEAD" ? QByteArray() : payload,
                             "Cache-Control: no-cache, no-store, must-revalidate\r\n");
            return;
        }

        if (conn.path.startsWith("/hiko/v1/cosmetics/textures/")) {
            QString hash = conn.path.mid(QStringLiteral("/hiko/v1/cosmetics/textures/").size());
            if (hash.endsWith(".png", Qt::CaseInsensitive)) hash.chop(4);
            hash = hash.toLower();
            if (!isValidSha256Hex(hash)) {
                sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid texture hash"})");
                return;
            }
            const QString texPath = ep.texturesDir + "/" + hash + ".png";
            const QFileInfo tfi(texPath);
            if (!DataPaths::isPathStrictlyInside(ep.texturesDir, texPath) || !tfi.exists() || !tfi.isFile() || tfi.isSymLink()) {
                sendHttpResponse(sock, 404, "Not Found", "application/json", R"({"error":"Texture not found"})");
                return;
            }
            QFile f(texPath);
            if (!f.open(QIODevice::ReadOnly)) {
                sendHttpResponse(sock, 500, "Internal Server Error", "application/json", R"({"error":"Failed reading texture"})");
                return;
            }
            const QByteArray pngBytes = f.read(kMaxHttpBodyBytes);
            sendHttpResponse(sock, 200, "OK", "image/png",
                             conn.method == "HEAD" ? QByteArray() : pngBytes,
                             "Cache-Control: private, max-age=31536000, immutable\r\n");
            return;
        }

        const SynchronizedSkinRecord* found = nullptr;
        if (conn.path.startsWith("/hiko/v1/cosmetics/by-uuid/")) {
            const QString uuid = conn.path.mid(QStringLiteral("/hiko/v1/cosmetics/by-uuid/").size()).trimmed().toLower().remove('-');
            if (!isValidPlayerUuid(uuid)) {
                sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid player UUID"})");
                return;
            }
            const QString lowerUser = ep.lowerUserByUuid.value(uuid);
            if (!lowerUser.isEmpty() && ep.recordsByLowerUser.contains(lowerUser)) {
                found = &ep.recordsByLowerUser[lowerUser];
            }
        } else if (conn.path.startsWith("/hiko/v1/cosmetics/by-name/")) {
            const QString rawUser = QUrl::fromPercentEncoding(
                conn.path.mid(QStringLiteral("/hiko/v1/cosmetics/by-name/").size()).toUtf8());
            if (!isValidSkinUsername(rawUser)) {
                sendHttpResponse(sock, 400, "Bad Request", "application/json", R"({"error":"Invalid username"})");
                return;
            }
            const QString lowerUser = rawUser.toLower();
            if (ep.recordsByLowerUser.contains(lowerUser)) {
                found = &ep.recordsByLowerUser[lowerUser];
            }
        }
        if (!found) {
            sendHttpResponse(sock, 404, "Not Found", "application/json", R"({"error":"Cosmetic record not found"})");
            return;
        }
        QJsonObject o;
        o["ok"] = true;
        o["username"] = found->username;
        o["uuid"] = found->playerUuid;
        o["model"] = (found->model == SkinModel::Slim) ? "slim" : "default";
        o["sha256"] = found->sha256;
        o["updatedAt"] = found->updatedAt;
        const QByteArray payload = QJsonDocument(o).toJson(QJsonDocument::Compact);
        sendHttpResponse(sock, 200, "OK", "application/json",
                         conn.method == "HEAD" ? QByteArray() : payload,
                         "Cache-Control: no-cache, no-store, must-revalidate\r\n");
        return;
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
    resp.append("\r\nX-Content-Type-Options: nosniff\r\nContent-Security-Policy: default-src 'none'\r\nConnection: close\r\n");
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

// Strict pinned-certificate verifier for self-signed ZeroTier/LAN ServerSkinSyncService TLS endpoints.
// NEVER blindly ignores SSL errors: ONLY accepts a self-signed peer certificate whose exact SHA-256
// DER digest matches `pinnedCertSha256` in constant time!
static void attachPinnedTlsVerifier(QNetworkReply* reply, const QString& pinnedCertSha256) {
    const QString normPin = pinnedCertSha256.trimmed().toLower();
    if (!reply || !ServerSkinSyncService::isValidSha256Hex(normPin)) return;
    QObject::connect(reply, &QNetworkReply::sslErrors, reply,
                     [reply, normPin](const QList<QSslError>& errors) {
                         QSslCertificate peerCert = reply->sslConfiguration().peerCertificate();
                         if (peerCert.isNull() && !errors.isEmpty()) {
                             peerCert = errors.first().certificate();
                         }
                         if (peerCert.isNull()) return;
                         const QByteArray actualFp = peerCert.digest(QCryptographicHash::Sha256).toHex().toLower();
                         if (!ServerSkinSyncService::constantTimeEquals(actualFp, normPin.toLatin1())) {
                             return; // Fingerprint mismatch -> fail closed!
                         }
                         // Only allow self-signed / untrusted-root / hostname-mismatch errors for the exact pinned cert
                         for (const QSslError& e : errors) {
                             const auto c = e.error();
                             if (c != QSslError::SelfSignedCertificate &&
                                 c != QSslError::SelfSignedCertificateInChain &&
                                 c != QSslError::CertificateUntrusted &&
                                 c != QSslError::HostNameMismatch &&
                                 c != QSslError::UnableToGetLocalIssuerCertificate &&
                                 c != QSslError::UnableToVerifyFirstCertificate) {
                                 return; // Unexpected error (e.g., expired / invalid signature) -> fail closed!
                             }
                         }
                         reply->ignoreSslErrors(errors);
                     });
}

bool ServerSkinSyncService::publishSkinSignedOverHttp(const QString& cslRootUrl,
                                                      const QString& keyId,
                                                      const QString& secretKey,
                                                      const QString& username,
                                                      const QByteArray& rawPngBytes,
                                                      SkinModel model,
                                                      const QString& adminTargetOwnerAccountId,
                                                      int timeoutMs,
                                                      QString* sha256Out,
                                                      QString* errorOut,
                                                      int* httpStatusOut,
                                                      const QString& pinnedCertSha256,
                                                      const QString& playerUuid) {
    if (!isValidSkinUsername(username.trimmed())) {
        if (errorOut) *errorOut = "Invalid username for skin upload.";
        return false;
    }
    const QString base = baseUrlFromCslRoot(cslRootUrl);
    const QString reqPath = "/hiko/v1/skins/" + QString::fromLatin1(QUrl::toPercentEncoding(username.trimmed()));
    const QUrl url(base + reqPath);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        if (errorOut) *errorOut = "Invalid skin sync server URL.";
        return false;
    }

    const qint64 tsSec = QDateTime::currentSecsSinceEpoch();
    const QString nonce = generateSecureRandomHex(16);
    const QByteArray canonical = buildCanonicalSigningPayload("PUT", reqPath, tsSec, nonce, rawPngBytes);
    const QByteArray sigHex = computeHmacSha256Hex(secretKey.trimmed().toUtf8(), canonical);

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "image/png");
    req.setRawHeader("X-Hiko-Key-Id", keyId.trimmed().toUtf8());
    req.setRawHeader("X-Hiko-Timestamp", QByteArray::number(tsSec));
    req.setRawHeader("X-Hiko-Nonce", nonce.toUtf8());
    req.setRawHeader("X-Hiko-Signature", sigHex);
    req.setRawHeader("X-Hiko-Skin-Model", (model == SkinModel::Slim) ? "slim" : "classic");
    if (!adminTargetOwnerAccountId.trimmed().isEmpty()) {
        req.setRawHeader("X-Hiko-Account-Id", adminTargetOwnerAccountId.trimmed().toUtf8());
    }
    const QString normUuid = playerUuid.trimmed().toLower().remove('-');
    if (isValidPlayerUuid(normUuid)) {
        req.setRawHeader("X-Hiko-Player-Uuid", normUuid.toLatin1());
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QNetworkReply* reply = nam.put(req, rawPngBytes);
    attachPinnedTlsVerifier(reply, pinnedCertSha256);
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

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (httpStatusOut) *httpStatusOut = status;
    const QByteArray respBody = reply->isOpen() ? reply->readAll() : QByteArray();
    const auto netErr = reply->error();
    const QString netErrStr = reply->errorString();
    reply->disconnect();
    if (!reply->isFinished()) reply->abort();
    delete reply;

    if (timedOut) {
        if (errorOut) *errorOut = "Timed out publishing skin to server skin sync service.";
        return false;
    }
    if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
        const auto doc = QJsonDocument::fromJson(respBody);
        const QString serverMsg = doc.isObject() ? doc.object().value("error").toString() : QString();
        if (errorOut) {
            *errorOut = !serverMsg.isEmpty() ? serverMsg : QString("HTTP %1: %2").arg(status).arg(netErrStr);
        }
        return false;
    }
    const auto doc = QJsonDocument::fromJson(respBody);
    if (sha256Out && doc.isObject()) {
        *sha256Out = doc.object().value("sha256").toString();
    }
    return true;
}

bool ServerSkinSyncService::removeSkinSignedOverHttp(const QString& cslRootUrl,
                                                     const QString& keyId,
                                                     const QString& secretKey,
                                                     const QString& username,
                                                     const QString& adminTargetOwnerAccountId,
                                                     int timeoutMs,
                                                     QString* errorOut,
                                                     int* httpStatusOut,
                                                     const QString& pinnedCertSha256) {
    if (!isValidSkinUsername(username.trimmed())) {
        if (errorOut) *errorOut = "Invalid username.";
        return false;
    }
    const QString base = baseUrlFromCslRoot(cslRootUrl);
    const QString reqPath = "/hiko/v1/skins/" + QString::fromLatin1(QUrl::toPercentEncoding(username.trimmed()));
    const QUrl url(base + reqPath);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        if (errorOut) *errorOut = "Invalid skin sync server URL.";
        return false;
    }

    const qint64 tsSec = QDateTime::currentSecsSinceEpoch();
    const QString nonce = generateSecureRandomHex(16);
    const QByteArray canonical = buildCanonicalSigningPayload("DELETE", reqPath, tsSec, nonce, QByteArray());
    const QByteArray sigHex = computeHmacSha256Hex(secretKey.trimmed().toUtf8(), canonical);

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setRawHeader("X-Hiko-Key-Id", keyId.trimmed().toUtf8());
    req.setRawHeader("X-Hiko-Timestamp", QByteArray::number(tsSec));
    req.setRawHeader("X-Hiko-Nonce", nonce.toUtf8());
    req.setRawHeader("X-Hiko-Signature", sigHex);
    if (!adminTargetOwnerAccountId.trimmed().isEmpty()) {
        req.setRawHeader("X-Hiko-Account-Id", adminTargetOwnerAccountId.trimmed().toUtf8());
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QNetworkReply* reply = nam.deleteResource(req);
    attachPinnedTlsVerifier(reply, pinnedCertSha256);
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

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (httpStatusOut) *httpStatusOut = status;
    const QByteArray respBody = reply->isOpen() ? reply->readAll() : QByteArray();
    const auto netErr = reply->error();
    reply->disconnect();
    if (!reply->isFinished()) reply->abort();
    delete reply;
    if (timedOut || netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
        const auto doc = QJsonDocument::fromJson(respBody);
        const QString serverMsg = doc.isObject() ? doc.object().value("error").toString() : QString();
        if (errorOut) *errorOut = !serverMsg.isEmpty() ? serverMsg : QString("Failed removing skin (HTTP %1)").arg(status);
        return false;
    }
    return true;
}

bool ServerSkinSyncService::redeemInviteCodeOverHttp(const QString& cslRootUrl,
                                                     const QString& inviteCode,
                                                     const QString& requestedUsername,
                                                     SkinPlayerCredential* credOut,
                                                     int timeoutMs,
                                                     QString* errorOut,
                                                     const QString& pinnedCertSha256) {
    const QString base = baseUrlFromCslRoot(cslRootUrl);
    const QUrl url(base + "/hiko/v1/register");
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        if (errorOut) *errorOut = "Invalid skin sync URL.";
        return false;
    }
    QJsonObject reqObj;
    reqObj["inviteCode"] = inviteCode.trimmed();
    reqObj["username"] = requestedUsername.trimmed();
    const QByteArray body = QJsonDocument(reqObj).toJson(QJsonDocument::Compact);

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QNetworkReply* reply = nam.post(req, body);
    attachPinnedTlsVerifier(reply, pinnedCertSha256);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() { timedOut = true; reply->abort(); loop.quit(); });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(qBound(500, timeoutMs, 15000));
    loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray respBody = reply->isOpen() ? reply->readAll() : QByteArray();
    const auto netErr = reply->error();
    reply->disconnect();
    if (!reply->isFinished()) reply->abort();
    delete reply;
    if (timedOut || netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
        const auto doc = QJsonDocument::fromJson(respBody);
        if (errorOut) *errorOut = doc.isObject() ? doc.object().value("error").toString("Invite redemption failed.") : "Invite redemption failed.";
        return false;
    }
    const auto obj = QJsonDocument::fromJson(respBody).object();
    if (credOut) {
        credOut->keyId = obj.value("keyId").toString();
        credOut->secretKeyHex = obj.value("secretKey").toString();
        credOut->boundUsername = obj.value("boundUsername").toString();
        credOut->revoked = false;
    }
    return true;
}

bool ServerSkinSyncService::publishSkinOverHttp(const QString& cslRootUrl,
                                                const QString& adminSecretToken,
                                                const QString& ownerAccountId,
                                                const QString& username,
                                                const QByteArray& rawPngBytes,
                                                SkinModel model,
                                                int timeoutMs,
                                                QString* sha256Out,
                                                QString* errorOut) {
    return publishSkinSignedOverHttp(cslRootUrl, QStringLiteral("admin"), adminSecretToken,
                                     username, rawPngBytes, model, ownerAccountId,
                                     timeoutMs, sha256Out, errorOut);
}

bool ServerSkinSyncService::removeSkinOverHttp(const QString& cslRootUrl,
                                               const QString& adminSecretToken,
                                               const QString& ownerAccountId,
                                               const QString& username,
                                               int timeoutMs,
                                               QString* errorOut) {
    return removeSkinSignedOverHttp(cslRootUrl, QStringLiteral("admin"), adminSecretToken,
                                    username, ownerAccountId, timeoutMs, errorOut);
}

bool ServerSkinSyncService::fetchCosmeticRecordOverHttp(const QString& serverBaseUrl,
                                                        const QString& keyId,
                                                        const QString& secretKey,
                                                        const QString& uuidOrEmpty,
                                                        const QString& usernameOrEmpty,
                                                        SynchronizedSkinRecord* recordOut,
                                                        int timeoutMs,
                                                        QString* errorOut,
                                                        int* httpStatusOut,
                                                        const QString& pinnedCertSha256) {
    const QString base = baseUrlFromCslRoot(serverBaseUrl);
    QString reqPath;
    const QString normUuid = uuidOrEmpty.trimmed().toLower().remove('-');
    if (isValidPlayerUuid(normUuid)) {
        reqPath = QStringLiteral("/hiko/v1/cosmetics/by-uuid/") + normUuid;
    } else if (isValidSkinUsername(usernameOrEmpty.trimmed())) {
        reqPath = QStringLiteral("/hiko/v1/cosmetics/by-name/") +
                  QString::fromLatin1(QUrl::toPercentEncoding(usernameOrEmpty.trimmed()));
    } else {
        if (errorOut) *errorOut = QStringLiteral("Invalid UUID and username for cosmetic lookup.");
        return false;
    }

    const QUrl url(base + reqPath);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        if (errorOut) *errorOut = QStringLiteral("Invalid cosmetic sync server URL.");
        return false;
    }

    const qint64 tsSec = QDateTime::currentSecsSinceEpoch();
    const QString nonce = generateSecureRandomHex(16);
    const QByteArray canonical = buildCanonicalSigningPayload("GET", reqPath, tsSec, nonce, QByteArray());
    const QByteArray sigHex = computeHmacSha256Hex(secretKey.trimmed().toUtf8(), canonical);

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setRawHeader("X-Hiko-Key-Id", keyId.trimmed().toUtf8());
    req.setRawHeader("X-Hiko-Timestamp", QByteArray::number(tsSec));
    req.setRawHeader("X-Hiko-Nonce", nonce.toUtf8());
    req.setRawHeader("X-Hiko-Signature", sigHex);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QNetworkReply* reply = nam.get(req);
    attachPinnedTlsVerifier(reply, pinnedCertSha256);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() { timedOut = true; reply->abort(); loop.quit(); });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(qBound(500, timeoutMs, 15000));
    loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (httpStatusOut) *httpStatusOut = status;
    const QByteArray respBody = reply->isOpen() ? reply->readAll() : QByteArray();
    const auto netErr = reply->error();
    const QString netErrStr = reply->errorString();
    reply->disconnect();
    if (!reply->isFinished()) reply->abort();
    delete reply;

    if (timedOut || netErr != QNetworkReply::NoError || status != 200) {
        if (errorOut) *errorOut = timedOut ? QStringLiteral("Cosmetic lookup timed out.") : netErrStr;
        return false;
    }
    const QJsonObject obj = QJsonDocument::fromJson(respBody).object();
    if (recordOut) {
        recordOut->username = obj.value("username").toString();
        recordOut->playerUuid = obj.value("uuid").toString().toLower();
        recordOut->model = (obj.value("model").toString().compare("slim", Qt::CaseInsensitive) == 0)
                               ? SkinModel::Slim
                               : SkinModel::Classic;
        recordOut->sha256 = obj.value("sha256").toString().toLower();
        recordOut->updatedAt = obj.value("updatedAt").toString();
    }
    return true;
}

bool ServerSkinSyncService::downloadCosmeticTextureOverHttp(const QString& serverBaseUrl,
                                                            const QString& keyId,
                                                            const QString& secretKey,
                                                            const QString& sha256,
                                                            QByteArray* pngBytesOut,
                                                            int timeoutMs,
                                                            QString* errorOut,
                                                            int* httpStatusOut,
                                                            const QString& pinnedCertSha256) {
    if (pngBytesOut) pngBytesOut->clear();
    const QString normHash = sha256.trimmed().toLower();
    if (!isValidSha256Hex(normHash)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid texture SHA-256.");
        return false;
    }
    const QString base = baseUrlFromCslRoot(serverBaseUrl);
    const QString reqPath = QStringLiteral("/hiko/v1/cosmetics/textures/") + normHash;
    const QUrl url(base + reqPath);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https")) {
        if (errorOut) *errorOut = QStringLiteral("Invalid cosmetic sync server URL.");
        return false;
    }

    const qint64 tsSec = QDateTime::currentSecsSinceEpoch();
    const QString nonce = generateSecureRandomHex(16);
    const QByteArray canonical = buildCanonicalSigningPayload("GET", reqPath, tsSec, nonce, QByteArray());
    const QByteArray sigHex = computeHmacSha256Hex(secretKey.trimmed().toUtf8(), canonical);

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setRawHeader("X-Hiko-Key-Id", keyId.trimmed().toUtf8());
    req.setRawHeader("X-Hiko-Timestamp", QByteArray::number(tsSec));
    req.setRawHeader("X-Hiko-Nonce", nonce.toUtf8());
    req.setRawHeader("X-Hiko-Signature", sigHex);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QNetworkReply* reply = nam.get(req);
    attachPinnedTlsVerifier(reply, pinnedCertSha256);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() { timedOut = true; reply->abort(); loop.quit(); });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(qBound(500, timeoutMs, 15000));
    loop.exec();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (httpStatusOut) *httpStatusOut = status;
    const QByteArray respBody = reply->isOpen() ? reply->readAll() : QByteArray();
    const auto netErr = reply->error();
    const QString netErrStr = reply->errorString();
    reply->disconnect();
    if (!reply->isFinished()) reply->abort();
    delete reply;

    if (timedOut || netErr != QNetworkReply::NoError || status != 200) {
        if (errorOut) *errorOut = timedOut ? QStringLiteral("Cosmetic texture download timed out.") : netErrStr;
        return false;
    }
    // Verify integrity of downloaded PNG against requested content-addressed SHA-256!
    const QString actualSha = QString::fromLatin1(QCryptographicHash::hash(respBody, QCryptographicHash::Sha256).toHex()).toLower();
    if (actualSha != normHash) {
        if (errorOut) *errorOut = QStringLiteral("Downloaded cosmetic texture SHA-256 mismatch.");
        return false;
    }
    if (pngBytesOut) *pngBytesOut = respBody;
    return true;
}

} // namespace hiko
