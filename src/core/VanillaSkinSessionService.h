#pragma once

#include "MinecraftMetadata.h"
#include "Models.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <memory>

struct evp_pkey_st;

namespace hiko {

struct VanillaSkinRegistration {
    QString undashedUuid;      // 32 lowercase hex chars
    QString username;
    QByteArray pngBytes;       // Validated 64x64 or 64x32 PNG
    QString textureSha256;     // 64 lowercase hex chars
    SkinModel model = SkinModel::Classic;
    bool useLocalTextureUrl = true; // true for authlib 10+ (MC 26.x+), false for authlib 6 (MC 1.20-1.21.x)
};

// Local loopback-only session & texture endpoint for Experimental Vanilla Skin Support (v0.5.3).
//
// How it works without modifying Minecraft JARs, without mod loaders, without bytecode injection,
// without forging Mojang keys, and without uploading personal skins externally:
// 1. Generates an ephemeral in-memory RSA-2048 keypair per launcher session via OpenSSL.
// 2. Listens strictly on 127.0.0.1 (ephemeral port) serving Minecraft's official authlib
//    custom-environment endpoints (/discovery, /publickeys, /session/minecraft/profile/{id},
//    /textures/{sha256}, /session/minecraft/join, /session/minecraft/hasJoined).
// 3. For Minecraft 26.x+ (authlib 10+), passes -Dminecraft.api.discovery.host=http://127.0.0.1:<port>/discovery;
//    authlib fetches our local discovery JSON (allowing http://127.0.0.1:<port>/textures/{textureId}),
//    verifies our local public key from /publickeys, and renders the exact Classic or Slim skin + outer layers.
// 4. For Minecraft 1.20-1.21.x (authlib 6), passes -Dminecraft.api.env=custom with local session/services hosts,
//    returns texture URL http://textures.minecraft.net/texture/<sha256>, and pre-populates Minecraft's local
//    skin cache (<assetsDir>/skins/<guavaSha1[0..2]>/<guavaSha1>) so SkinTextureDownloader reads the local PNG
//    directly from disk without contacting Mojang.
class VanillaSkinSessionService : public QObject {
    Q_OBJECT
public:
    explicit VanillaSkinSessionService(QObject* parent = nullptr);
    ~VanillaSkinSessionService() override;

    bool ensureStarted(QString* errorOut = nullptr);
    void stop();

    bool isRunning() const { return m_server && m_server->isListening(); }
    quint16 port() const { return m_server ? m_server->serverPort() : 0; }
    QString baseUrl() const;

    // Security policy: loopback multiplayer join/hasJoined is DISABLED by default (fail-closed §11).
    void setAllowLoopbackMultiplayerJoin(bool allow) { m_allowLoopbackJoin = allow; }
    bool allowLoopbackMultiplayerJoin() const { return m_allowLoopbackJoin; }

    // Register or update a local player's custom skin (Classic or Slim).
    // Returns the texture SHA-256 hex digest (empty on invalid input).
    QString registerPlayerSkin(const QString& offlineUuid,
                               const QString& username,
                               const QByteArray& pngBytes,
                               SkinModel model,
                               bool useLocalTextureUrl);
    void unregisterPlayer(const QString& offlineUuid);
    void clearAllPlayers();
    int registeredPlayerCount() const { return m_playersByUuid.size(); }
    int cachedTextureCount() const { return m_texturesBySha256.size(); }

    // Pure deterministic helpers (unit-tested directly)
    static bool usesAuthlibDiscoveryProtocol(const VersionPackageMetadata& versionMeta);
    static QStringList buildJvmArguments(quint16 loopbackPort, bool useDiscoveryProtocol);
    static QString normalizeUndashedUuid(const QString& uuid);
    static bool isStrictSha256Hex(const QString& s);
    static bool isAllowedLoopbackHostHeader(const QByteArray& hostHeader, quint16 expectedPort);

    // Exact Guava Hashing.sha1().hashUnencodedChars(input).toString() (UTF-16LE SHA-1 lowercase hex),
    // matching Minecraft SkinManager$TextureCache filename hashing across 1.20.2–26.3+.
    static QString guavaSha1UnencodedChars(const QString& input);

    // Atomically pre-populate <assetsRootDir>/skins/<guavaSha1[0..2]>/<guavaSha1> with the user's PNG
    // so Vanilla SkinTextureDownloader loads it directly from local disk without touching Mojang.
    static bool prepopulateAssetSkinCache(const QString& assetsRootDir,
                                          const QString& textureHash,
                                          const QByteArray& pngBytes,
                                          QString* writtenPathOut = nullptr,
                                          QString* errorOut = nullptr);

    // Cryptographic & JSON builders exposed for unit testing
    QString publicKeySpkiBase64() const { return m_publicKeySpkiBase64; }
    QByteArray signBase64PropertySha1Rsa(const QByteArray& base64Value) const;
    bool verifyBase64PropertySha1Rsa(const QByteArray& base64Value, const QByteArray& base64Signature) const;
    QByteArray buildDiscoveryJson() const;
    QByteArray buildPublicKeysJson() const;
    QByteArray buildProfileResponseJson(const VanillaSkinRegistration& reg) const;

signals:
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private slots:
    void onNewConnection();

private:
    struct PendingJoinRecord {
        QString serverId;
        qint64 createdAtMs = 0;
    };

    bool ensureRsaKeypair(QString* errorOut);
    void pruneOrphanedTextures();
    void handleHttpRequest(QTcpSocket* sock, const QByteArray& rawRequest);
    void sendHttpResponse(QTcpSocket* sock,
                          int statusCode,
                          const QByteArray& statusText,
                          const QByteArray& contentType,
                          const QByteArray& body);

    std::unique_ptr<QTcpServer> m_server;
    evp_pkey_st* m_rsaKey = nullptr;
    QString m_publicKeySpkiBase64;
    bool m_allowLoopbackJoin = false;
    int m_activeConnections = 0;

    QHash<QString, VanillaSkinRegistration> m_playersByUuid;     // undashed lowercase uuid -> registration
    QHash<QString, QString> m_uuidByLowerUsername;               // lowercase username -> undashed uuid
    QHash<QString, QByteArray> m_texturesBySha256;               // sha256 -> PNG bytes
    QHash<QString, PendingJoinRecord> m_joinedServerByLowerUsername; // single-use expiring loopback join records
};

} // namespace hiko
