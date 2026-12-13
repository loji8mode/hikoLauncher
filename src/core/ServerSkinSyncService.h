#pragma once

#include "LocalSkinService.h"
#include "Models.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QVector>

namespace hiko {

struct SynchronizedSkinRecord {
    QString username;         // Preserved Minecraft username casing
    QString playerUuid;       // 32-char lowercase hex UUID (official Microsoft UUID or offline UUIDv3)
    QString ownerAccountId;   // Server-authoritative owner ID (derived from authenticated credential, NEVER forged headers)
    SkinModel model = SkinModel::Classic;
    QString sha256;           // 64-char lowercase hex SHA-256 of normalized 64x64 PNG
    QString updatedAt;        // ISO-8601 UTC timestamp
    // Optional explicit-consent genuine Mojang-signed texture pair for Experimental Vanilla Skin Support (§10)
    QString signedTextureValue;
    QString signedTextureSignature;
};

// Narrowly scoped per-player credential (ordinary players NEVER receive a server-wide admin credential!)
struct SkinPlayerCredential {
    QString keyId;            // e.g. "pl_<16-hex>"
    QString boundUsername;    // Exact Minecraft username this credential is authorized to update/delete
    QString ownerAccountId;   // Stable account ID bound on the server side
    QString secretKeyHex;     // 64-char hex HMAC-SHA256 signing key (stored 0600 on server, never transmitted in requests)
    QString createdAt;
    bool revoked = false;
};

// Single-use expiring invite code allowing a friend to claim a narrowly scoped SkinPlayerCredential once
struct SkinInviteCode {
    QString code;             // Single-use random hex code
    QString boundUsername;    // Optional pre-bound username (empty = bind to first valid username on redeem)
    qint64 expiresAtMs = 0;
    bool used = false;
};

struct ServerSkinSyncStatus {
    bool running = false;
    bool tlsEnabled = false;
    QString bindAddress;
    int port = 0;
    QString rootUrl;                // e.g. "http://127.0.0.1:25791/csl/" or "https://10.x.y.z:25791/csl/"
    QString cosmeticBaseUrl;        // e.g. "https://10.x.y.z:25791"
    QString certFingerprintSha256;  // 64-char lowercase hex SHA-256 of server TLS certificate (when tlsEnabled)
    int skinCount = 0;
    int activePlayerCredentials = 0;
    qint64 totalTextureBytes = 0;
};

// Widget-free headless HTTP micro-server implementing:
// - Public read-only CustomSkinLoader CustomSkinAPI scoped to the server's chosen bind interface
//   (GET /csl/{USERNAME}.json, GET /csl/textures/{SHA256}, GET /hiko/v1/extralist, GET /hiko/v1/health)
// - Optional experimental signed Vanilla texture metadata (GET /hiko/v1/vanilla-signed/{USERNAME}.json)
// - Separated-privilege, HMAC-SHA256 replay-resistant skin management:
//   * Scoped per-player credentials (can ONLY modify their own boundUsername; zero cleartext secret on wire)
//   * Single-use expiring invite redemption (POST /hiko/v1/register)
//   * Local host/admin credential (keyId="admin") NEVER shared in invitations; supports rotation & player revocation
//   * Legacy cleartext X-Hiko-Skin-Token auth is explicitly rejected (401)
class ServerSkinSyncService : public QObject {
    Q_OBJECT
public:
    static constexpr qint64 kMaxHttpHeaderBytes = 16 * 1024;
    static constexpr qint64 kMaxHttpBodyBytes = LocalSkinService::kMaxSkinFileBytes; // 2 MiB
    static constexpr int kMaxSkinsPerServer = 512;
    static constexpr int kMaxCredentialsPerServer = 512;
    static constexpr qint64 kMaxStorageBytesPerServer = 64LL * 1024 * 1024;          // 64 MiB
    static constexpr int kMaxConcurrentConnections = 32;
    static constexpr int kMaxReadRequestsPerMinutePerIp = 180;
    static constexpr int kMaxWriteRequestsPerMinutePerIp = 30;
    static constexpr qint64 kMaxClockSkewSeconds = 120;                              // ±2 min replay window
    static constexpr int kMaxNonceCacheEntries = 2048;

    explicit ServerSkinSyncService(QObject* parent = nullptr);
    ~ServerSkinSyncService() override;

    static bool isValidSkinUsername(const QString& username);
    static bool isValidPlayerUuid(const QString& uuid);
    static bool isValidSha256Hex(const QString& sha256);
    static bool isValidOwnerAccountId(const QString& accountId);
    static bool isValidKeyId(const QString& keyId);
    static bool isValidNonce(const QString& nonce);
    static bool constantTimeEquals(const QByteArray& a, const QByteArray& b);
    static QString generateSecureRandomHex(int byteLength = 32);

    // OpenSSL HMAC-SHA256 request signing helper (zero cleartext secret transmitted over LAN/ZeroTier!)
    static QByteArray computeHmacSha256Hex(const QByteArray& keyBytes, const QByteArray& message);
    static QByteArray buildCanonicalSigningPayload(const QString& method,
                                                   const QString& path,
                                                   qint64 timestampSec,
                                                   const QString& nonce,
                                                   const QByteArray& body);

    // Secret-free CustomSkinLoader ExtraList JSON for friends on compatible launchers (Prism/MultiMC/etc.)
    static QByteArray buildExtraListJson(const QString& serverName, const QString& cslRootUrl);

    // Generate or load persisted per-server ECDSA P-256 TLS certificate (0600 private key) & SHA-256 fingerprint
    static bool ensureServerTlsCertificate(const QString& storeDir,
                                           const QString& bindAddress,
                                           QByteArray* certPemOut,
                                           QByteArray* keyPemOut,
                                           QString* sha256FingerprintOut,
                                           QString* errorOut = nullptr);

    // Lifecycle per dedicated server (strictly bound to bindAddress; refuses empty or wildcard 0.0.0.0/::)
    bool startForServer(const QString& serverId,
                        const QString& serverRootDir,
                        const QString& serverName,
                        const QString& bindAddress,
                        int port,
                        const QString& adminSecretToken,
                        QString* errorOut = nullptr,
                        bool tlsEnabled = false);
    void stopForServer(const QString& serverId);
    void stopAll();

    ServerSkinSyncStatus statusForServer(const QString& serverId) const;
    bool isRunningForServer(const QString& serverId) const;

    // Separated-privilege credential management (host/admin only — never exposed to ordinary players)
    SkinPlayerCredential issuePlayerCredentialDirect(const QString& serverId,
                                                     const QString& boundUsername,
                                                     const QString& ownerAccountId,
                                                     QString* errorOut = nullptr);
    bool revokePlayerCredentialDirect(const QString& serverId,
                                      const QString& keyId,
                                      QString* errorOut = nullptr);
    bool rotateAdminTokenDirect(const QString& serverId,
                                const QString& newAdminSecretToken,
                                QString* errorOut = nullptr);
    QVector<SkinPlayerCredential> listPlayerCredentials(const QString& serverId) const;

    // Single-use expiring invite code for a specific player (cannot touch any other player's skin!)
    SkinInviteCode issuePlayerInviteCodeDirect(const QString& serverId,
                                               const QString& boundUsername = QString(),
                                               int ttlSeconds = 900,
                                               QString* errorOut = nullptr);

    // Direct local/supervisor-side registry mutations (persist atomically to <serverRoot>/skin_sync/)
    bool upsertSkinDirect(const QString& serverId,
                          const QString& username,
                          const QString& ownerAccountId,
                          const QByteArray& rawPngBytes,
                          SkinModel model,
                          bool allowOwnerOverride = false,
                          QString* sha256Out = nullptr,
                          QString* errorOut = nullptr,
                          const QString& playerUuid = QString());

    bool removeSkinDirect(const QString& serverId,
                          const QString& username,
                          const QString& ownerAccountId,
                          bool allowOwnerOverride = false,
                          QString* errorOut = nullptr);

    bool renameOwnerSkinDirect(const QString& serverId,
                               const QString& ownerAccountId,
                               const QString& oldUsername,
                               const QString& newUsername,
                               QString* errorOut = nullptr);

    // Attach an explicitly consented genuine Mojang-signed texture pair (Experimental Vanilla Skin Support)
    bool setVanillaSignedTextureDirect(const QString& serverId,
                                       const QString& username,
                                       const QString& signedValue,
                                       const QString& signedSignature,
                                       QString* errorOut = nullptr);

    QVector<SynchronizedSkinRecord> listSkins(const QString& serverId) const;
    static QVector<SynchronizedSkinRecord> loadRegistryFromDisk(const QString& serverRootDir);

    // Replay-resistant HMAC-SHA256 signed HTTP/HTTPS (pinned-TLS) client helpers (ZERO cleartext secret on wire!)
    static bool publishSkinSignedOverHttp(const QString& cslRootUrl,
                                          const QString& keyId,
                                          const QString& secretKey,
                                          const QString& username,
                                          const QByteArray& rawPngBytes,
                                          SkinModel model,
                                          const QString& adminTargetOwnerAccountId = QString(),
                                          int timeoutMs = 5000,
                                          QString* sha256Out = nullptr,
                                          QString* errorOut = nullptr,
                                          int* httpStatusOut = nullptr,
                                          const QString& pinnedCertSha256 = QString(),
                                          const QString& playerUuid = QString());

    static bool removeSkinSignedOverHttp(const QString& cslRootUrl,
                                         const QString& keyId,
                                         const QString& secretKey,
                                         const QString& username,
                                         const QString& adminTargetOwnerAccountId = QString(),
                                         int timeoutMs = 5000,
                                         QString* errorOut = nullptr,
                                         int* httpStatusOut = nullptr,
                                         const QString& pinnedCertSha256 = QString());

    static bool redeemInviteCodeOverHttp(const QString& cslRootUrl,
                                         const QString& inviteCode,
                                         const QString& requestedUsername,
                                         SkinPlayerCredential* credOut,
                                         int timeoutMs = 5000,
                                         QString* errorOut = nullptr,
                                         const QString& pinnedCertSha256 = QString());

    // Authenticated HTTPS/pinned-TLS cosmetic peer queries (ZeroTier cosmetic sync §10)
    static bool fetchCosmeticRecordOverHttp(const QString& serverBaseUrl,
                                            const QString& keyId,
                                            const QString& secretKey,
                                            const QString& uuidOrEmpty,
                                            const QString& usernameOrEmpty,
                                            SynchronizedSkinRecord* recordOut,
                                            int timeoutMs = 5000,
                                            QString* errorOut = nullptr,
                                            int* httpStatusOut = nullptr,
                                            const QString& pinnedCertSha256 = QString());

    static bool downloadCosmeticTextureOverHttp(const QString& serverBaseUrl,
                                                const QString& keyId,
                                                const QString& secretKey,
                                                const QString& sha256,
                                                QByteArray* pngBytesOut,
                                                int timeoutMs = 5000,
                                                QString* errorOut = nullptr,
                                                int* httpStatusOut = nullptr,
                                                const QString& pinnedCertSha256 = QString());

    // Host-side convenience wrappers (now authenticate via HMAC-SHA256 with keyId="admin" — never cleartext!)
    static bool publishSkinOverHttp(const QString& cslRootUrl,
                                    const QString& adminSecretToken,
                                    const QString& ownerAccountId,
                                    const QString& username,
                                    const QByteArray& rawPngBytes,
                                    SkinModel model,
                                    int timeoutMs = 5000,
                                    QString* sha256Out = nullptr,
                                    QString* errorOut = nullptr);

    static bool removeSkinOverHttp(const QString& cslRootUrl,
                                   const QString& adminSecretToken,
                                   const QString& ownerAccountId,
                                   const QString& username,
                                   int timeoutMs = 5000,
                                   QString* errorOut = nullptr);

signals:
    void skinsChanged(const QString& serverId, int skinCount);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    struct RateWindow {
        qint64 windowStartMs = 0;
        int readCount = 0;
        int writeCount = 0;
    };

    struct ServerEndpoint {
        QString serverId;
        QString serverRootDir;
        QString storeDir;       // <serverRootDir>/skin_sync
        QString texturesDir;    // <serverRootDir>/skin_sync/textures
        QString serverName;
        QString bindAddress;
        int port = 0;
        bool tlsEnabled = false;
        QString certFingerprintSha256;
        QString cosmeticBaseUrl;
        QString rootUrl;
        QByteArray adminSecretUtf8;
        QTcpServer* tcpServer = nullptr;
        QMap<QString, SynchronizedSkinRecord> recordsByLowerUser;
        QMap<QString, QString> lowerUserByUuid; // 32-hex lowercase UUID -> lower username
        QMap<QString, SkinPlayerCredential> credentialsByKeyId;
        QMap<QString, SkinInviteCode> invitesByCode;
        QHash<QString, qint64> seenNoncesExpirySec;
        QHash<QString, RateWindow> rateByIp;
        int activeConnections = 0;
    };

    struct PendingHttpConn {
        QString serverId;
        QByteArray buffer;
        bool headersComplete = false;
        int headerEndPos = -1;
        qint64 contentLength = 0;
        QString method;
        QString path;
        QHash<QString, QString> headers;
        QString peerIp;
        bool handled = false;
    };

    struct AuthenticatedCaller {
        bool ok = false;
        bool isAdmin = false;
        QString keyId;
        QString boundUsername;
        QString ownerAccountId;
        int httpStatus = 401;
        QString errorMessage;
    };

    bool loadEndpointStore(ServerEndpoint& ep) const;
    bool saveEndpointStore(const ServerEndpoint& ep, QString* errorOut = nullptr) const;
    bool loadEndpointCredentials(ServerEndpoint& ep) const;
    bool saveEndpointCredentials(const ServerEndpoint& ep, QString* errorOut = nullptr) const;
    void garbageCollectOrphanTextures(const ServerEndpoint& ep) const;
    qint64 computeTextureStorageBytes(const ServerEndpoint& ep) const;
    bool checkRateLimit(ServerEndpoint& ep, const QString& peerIp, bool isWrite);
    AuthenticatedCaller authenticateSignedRequest(ServerEndpoint& ep,
                                                  const PendingHttpConn& conn,
                                                  const QByteArray& body);

    bool upsertSkinInternal(ServerEndpoint& ep,
                            const QString& username,
                            const QString& ownerAccountId,
                            const QByteArray& rawPngBytes,
                            SkinModel model,
                            bool allowOwnerOverride,
                            int* httpStatusOut,
                            QString* sha256Out,
                            QString* errorOut,
                            const QString& playerUuid = QString());

    bool removeSkinInternal(ServerEndpoint& ep,
                            const QString& username,
                            const QString& ownerAccountId,
                            bool allowOwnerOverride,
                            int* httpStatusOut,
                            QString* errorOut);

    void handleNewConnection(const QString& serverId);
    void handleSocketData(QTcpSocket* sock);
    void dispatchHttpRequest(QTcpSocket* sock, PendingHttpConn& conn);
    void sendHttpResponse(QTcpSocket* sock,
                          int statusCode,
                          const QByteArray& reason,
                          const QByteArray& contentType,
                          const QByteArray& body,
                          const QByteArray& extraHeaders = QByteArray());

    QHash<QString, ServerEndpoint> m_endpoints;
    QHash<QTcpSocket*, PendingHttpConn> m_conns;
};

} // namespace hiko
