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
    QString ownerAccountId;   // Stable launcher account UUID (anti-hijack ownership)
    SkinModel model = SkinModel::Classic;
    QString sha256;           // 64-char lowercase hex SHA-256 of normalized 64x64 PNG
    QString updatedAt;        // ISO-8601 UTC timestamp
};

struct ServerSkinSyncStatus {
    bool running = false;
    QString bindAddress;
    int port = 0;
    QString rootUrl;          // e.g. "http://127.0.0.1:25665/csl/"
    int skinCount = 0;
    qint64 totalTextureBytes = 0;
};

// Widget-free headless HTTP micro-server implementing CustomSkinLoader's CustomSkinAPI
// (GET /csl/{USERNAME}.json + GET /csl/textures/{SHA256}) plus token-authenticated
// PUT/DELETE /hiko/v1/skins/{USERNAME} and secret-free ExtraList generation.
//
// Runs inside hikoServerSupervisor (or in-process ServerProcessManager) so multiplayer
// local account skin synchronization continues working seamlessly even after the
// hikoLauncher GUI process exits, over Localhost, LAN, and ZeroTier networks without
// requiring any external third-party skin hosting service or Mojang signature forgery.
class ServerSkinSyncService : public QObject {
    Q_OBJECT
public:
    static constexpr qint64 kMaxHttpHeaderBytes = 16 * 1024;
    static constexpr qint64 kMaxHttpBodyBytes = LocalSkinService::kMaxSkinFileBytes; // 2 MiB
    static constexpr int kMaxSkinsPerServer = 512;
    static constexpr qint64 kMaxStorageBytesPerServer = 64LL * 1024 * 1024;          // 64 MiB
    static constexpr int kMaxConcurrentConnections = 32;
    static constexpr int kMaxReadRequestsPerMinutePerIp = 180;
    static constexpr int kMaxWriteRequestsPerMinutePerIp = 30;

    explicit ServerSkinSyncService(QObject* parent = nullptr);
    ~ServerSkinSyncService() override;

    static bool isValidSkinUsername(const QString& username);
    static bool isValidSha256Hex(const QString& sha256);
    static bool isValidOwnerAccountId(const QString& accountId);
    static bool constantTimeEquals(const QByteArray& a, const QByteArray& b);

    // Build a secret-free CustomSkinLoader ExtraList JSON file so players using
    // other compatible launchers (Prism, MultiMC, etc. with CustomSkinLoader) can
    // also view all synchronized skins on this server.
    static QByteArray buildExtraListJson(const QString& serverName, const QString& cslRootUrl);

    // Lifecycle per dedicated server (strictly bound to bindAddress; refuses empty/implicit 0.0.0.0 fallback)
    bool startForServer(const QString& serverId,
                        const QString& serverRootDir,
                        const QString& serverName,
                        const QString& bindAddress,
                        int port,
                        const QString& uploadToken,
                        QString* errorOut = nullptr);
    void stopForServer(const QString& serverId);
    void stopAll();

    ServerSkinSyncStatus statusForServer(const QString& serverId) const;
    bool isRunningForServer(const QString& serverId) const;

    // Direct local/supervisor-side registry mutations (persist atomically to <serverRoot>/skin_sync/)
    bool upsertSkinDirect(const QString& serverId,
                          const QString& username,
                          const QString& ownerAccountId,
                          const QByteArray& rawPngBytes,
                          SkinModel model,
                          bool allowOwnerOverride = false,
                          QString* sha256Out = nullptr,
                          QString* errorOut = nullptr);

    bool removeSkinDirect(const QString& serverId,
                          const QString& username,
                          const QString& ownerAccountId,
                          bool allowOwnerOverride = false,
                          QString* errorOut = nullptr);

    // Cleanly migrate a player's synchronized skin when their local account is renamed
    // (preserves stable ownerAccountId association and clears the previous username entry).
    bool renameOwnerSkinDirect(const QString& serverId,
                               const QString& ownerAccountId,
                               const QString& oldUsername,
                               const QString& newUsername,
                               QString* errorOut = nullptr);

    QVector<SynchronizedSkinRecord> listSkins(const QString& serverId) const;

    // Static persistence helpers usable even when the server is stopped (for inspection/testing)
    static QVector<SynchronizedSkinRecord> loadRegistryFromDisk(const QString& serverRootDir);

    // Synchronous HTTP client helpers for hikoLauncher clients (Localhost, LAN, or ZeroTier)
    static bool publishSkinOverHttp(const QString& cslRootUrl,
                                    const QString& uploadToken,
                                    const QString& ownerAccountId,
                                    const QString& username,
                                    const QByteArray& rawPngBytes,
                                    SkinModel model,
                                    int timeoutMs = 5000,
                                    QString* sha256Out = nullptr,
                                    QString* errorOut = nullptr);

    static bool removeSkinOverHttp(const QString& cslRootUrl,
                                   const QString& uploadToken,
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
        QString rootUrl;
        QByteArray uploadTokenUtf8;
        QTcpServer* tcpServer = nullptr;
        QMap<QString, SynchronizedSkinRecord> recordsByLowerUser;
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

    bool loadEndpointStore(ServerEndpoint& ep) const;
    bool saveEndpointStore(const ServerEndpoint& ep, QString* errorOut = nullptr) const;
    void garbageCollectOrphanTextures(const ServerEndpoint& ep) const;
    qint64 computeTextureStorageBytes(const ServerEndpoint& ep) const;
    bool checkRateLimit(ServerEndpoint& ep, const QString& peerIp, bool isWrite);

    bool upsertSkinInternal(ServerEndpoint& ep,
                            const QString& username,
                            const QString& ownerAccountId,
                            const QByteArray& rawPngBytes,
                            SkinModel model,
                            bool allowOwnerOverride,
                            int* httpStatusOut,
                            QString* sha256Out,
                            QString* errorOut);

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
