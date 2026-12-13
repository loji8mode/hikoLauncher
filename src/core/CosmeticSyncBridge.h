#pragma once

#include "Models.h"
#include "ServerSkinSyncService.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTcpServer>

namespace hiko {

struct CosmeticSyncPeerConfig {
    bool enabled = false;
    QString serverBaseUrl;      // e.g. "https://10.x.y.z:25665"
    QString pinnedCertSha256;   // 64-char hex SHA-256 certificate fingerprint (required for HTTPS self-signed peers)
    QString keyId;              // Narrowly scoped per-player keyId ("pl_...") or host "admin"
    QString secretKey;          // HMAC-SHA256 secret loaded transiently from SecretStore (never written to SQLite/logs!)
};

// Local loopback-only cosmetic-only bridge for "Vanilla + hiko Cosmetic Support" (§9-§11).
//
// Security & Isolation Architecture:
//  - Runs strictly on 127.0.0.1 (ephemeral port), gated by a per-launch random bridge token.
//  - Connects upstream to the chosen ZeroTier/LAN ServerSkinSyncService using TLS + strict SHA-256
//    certificate fingerprint pinning + per-player HMAC-SHA256 credentials (replay protected).
//  - Caches verified peer PNGs in content-addressed local storage (<cacheDir>/<sha256>.png).
//  - NEVER exposes auth/session/join/hasJoined endpoints, NEVER transmits Microsoft tokens or
//    private keys, and NEVER modifies official Minecraft JARs.
class CosmeticSyncBridge : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxConcurrentConnections = 16;
    static constexpr qint64 kMetadataCacheTtlMs = 8000; // Short TTL so peer skin updates propagate quickly on reconnect

    explicit CosmeticSyncBridge(const QString& textureCacheDir, QObject* parent = nullptr);
    ~CosmeticSyncBridge() override;

    bool start(const CosmeticSyncPeerConfig& peerCfg, QString* errorOut = nullptr);
    void stop();
    bool isRunning() const { return m_server && m_server->isListening(); }
    quint16 port() const { return m_server ? m_server->serverPort() : 0; }
    QString bridgeToken() const { return m_bridgeToken; }
    void invalidateMetadataCache() { m_metaCache.clear(); }

    // Upload the active player's cosmetic skin to the configured ZeroTier/LAN ServerSkinSyncService
    // over pinned-TLS + HMAC-SHA256 (never transmits Microsoft tokens!).
    static bool syncLocalSkinToPeer(const CosmeticSyncPeerConfig& peerCfg,
                                    const QString& username,
                                    const QString& playerUuid,
                                    const QByteArray& rawPngBytes,
                                    SkinModel model,
                                    QString* sha256Out = nullptr,
                                    QString* errorOut = nullptr);

    // Discover hiko-cosmetic-agent.jar across build, AppImage, Flatpak, portable, and system install prefixes.
    static QString locateCosmeticAgentJar(const QString& applicationDir = QString());

    // Build JVM arguments for "Vanilla + hiko Cosmetic Support" (purely cosmetic, zero -Dminecraft.api.*!).
    static QStringList buildAgentJvmArguments(const QString& agentJarPath,
                                              quint16 bridgePort,
                                              const QString& bridgeToken);

signals:
    void logMessage(LogSeverity severity, const QString& category, const QString& message);

private:
    struct CachedCosmeticMeta {
        bool found = false;
        SynchronizedSkinRecord record;
        qint64 fetchedAtMs = 0;
    };

    void handleNewConnection();
    void handleHttpRequest(QTcpSocket* sock, const QByteArray& rawRequest);
    bool resolveAndCacheCosmetic(const QString& uuid,
                                 const QString& username,
                                 SynchronizedSkinRecord* recOut);
    void sendResponse(QTcpSocket* sock,
                      int statusCode,
                      const QByteArray& reason,
                      const QByteArray& contentType,
                      const QByteArray& body);

    QString m_cacheDir;
    CosmeticSyncPeerConfig m_peerCfg;
    QString m_bridgeToken;
    QPointer<QTcpServer> m_server;
    int m_activeConnections = 0;
    QHash<QString, CachedCosmeticMeta> m_metaCache;
};

} // namespace hiko
