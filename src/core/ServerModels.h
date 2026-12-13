#pragma once

#include "Models.h"

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

enum class ServerInstallState {
    NotInstalled = 0,
    Installing = 1,
    Installed = 2,
    Failed = 3
};

inline QString serverInstallStateName(ServerInstallState s) {
    switch (s) {
        case ServerInstallState::NotInstalled: return "Not Installed";
        case ServerInstallState::Installing: return "Installing";
        case ServerInstallState::Installed: return "Installed";
        case ServerInstallState::Failed: return "Failed";
    }
    return "Not Installed";
}

// Authoritative runtime lifecycle states for a dedicated server (§15).
enum class DedicatedServerState {
    NotInstalled = 0,
    Installing,
    Stopped,
    Starting,
    Running,
    Stopping,
    Failed
};

inline QString dedicatedServerStateName(DedicatedServerState s) {
    switch (s) {
        case DedicatedServerState::NotInstalled: return "Not Installed";
        case DedicatedServerState::Installing: return "Installing";
        case DedicatedServerState::Stopped: return "Stopped";
        case DedicatedServerState::Starting: return "Starting";
        case DedicatedServerState::Running: return "Running";
        case DedicatedServerState::Stopping: return "Stopping";
        case DedicatedServerState::Failed: return "Failed";
    }
    return "Stopped";
}

enum class ServerCreationMode {
    FromScratch = 0,
    FromProfile = 1,
    FromWorld = 2
};

// Dedicated server network binding mode (Milestone 4.2C, §20 — persisted in SQLite Schema v10).
enum class ServerNetworkMode {
    Localhost = 0,  // Safe default: 127.0.0.1 loopback only
    Lan = 1,        // Explicit local LAN interface IP
    ZeroTier = 2,   // Explicit joined ZeroTier network & assigned local IP
    Manual = 3      // Advanced manual bind IP
};

inline QString serverNetworkModeName(ServerNetworkMode m) {
    switch (m) {
        case ServerNetworkMode::Localhost: return "Localhost";
        case ServerNetworkMode::Lan: return "LAN";
        case ServerNetworkMode::ZeroTier: return "ZeroTier";
        case ServerNetworkMode::Manual: return "Manual";
    }
    return "Localhost";
}

// Persistent SQLite dedicated server record (Schema v10).
// Runtime 'Running' state is NEVER persisted to disk.
struct DedicatedServerRecord {
    QString id;                         // Stable UUID (never changes on rename)
    QString name;                       // User-editable display name
    QString mcVersion;
    LoaderType loader = LoaderType::Vanilla;
    QString loaderVersion;
    QString serverDir;                  // Relative path stored in DB ("servers/<uuid>")
    QString rootDir;                    // Resolved absolute "<dataRoot>/servers/<uuid>"
    QString runtimeDir;                 // Resolved absolute "<dataRoot>/servers/<uuid>/server"

    JavaOverrideMode javaOverrideMode = JavaOverrideMode::AutoForProfile;
    QString javaPath;
    int minRamMb = 1024;
    int maxRamMb = 2048;                // Safe default for 16 GB desktop alongside client + OS (§20)
    QString jvmArgs;

    ServerNetworkMode networkMode = ServerNetworkMode::Localhost;
    QString zeroTierNetworkId;
    QString zeroTierInterface;
    QString bindAddress = "127.0.0.1";  // Loopback-only default (§19, §20)
    int port = 25565;

    // Optional multiplayer local-account skin synchronization (Milestone 5.0A, Schema v11).
    // Serves CustomSkinLoader CustomSkinAPI strictly on the server's bound network address.
    bool skinSyncEnabled = false;
    int skinSyncPort = 0;               // 0 = auto (port + 100 clamped into 1024..65535)
    QString skinSyncToken;              // Local capability token authenticating skin updates (never public)
    bool skinSyncTlsEnabled = true;     // v0.6.0: Encrypted TLS transport over ZeroTier/LAN with pinned cert fingerprint
    QString skinSyncCertFp;             // 64-char hex SHA-256 TLS certificate fingerprint for peer pinning

    bool eulaAccepted = false;
    QString eulaAcceptedAt;
    ServerInstallState installState = ServerInstallState::NotInstalled;
    QString worldName = "world";

    QString sourceProfileId;
    QString sourceProfileName;
    QString importedWorldSource;

    QString createdAt;
    QString updatedAt;
    QString lastLaunchedAt;

    QString displayConnectAddress() const {
        if (networkMode == ServerNetworkMode::Localhost) {
            return QString("127.0.0.1:%1").arg(port);
        }
        const QString host = (bindAddress.isEmpty() || bindAddress == "0.0.0.0")
                                 ? QStringLiteral("127.0.0.1 (LAN enabled)")
                                 : bindAddress;
        if (host.contains(':') && !host.startsWith('[')) {
            return QString("[%1]:%2").arg(host).arg(port);
        }
        return QString("%1:%2").arg(host).arg(port);
    }

    int effectiveSkinSyncPort() const {
        if (skinSyncPort >= 1024 && skinSyncPort <= 65535 && skinSyncPort != port) {
            return skinSyncPort;
        }
        int candidate = port + 100;
        if (candidate > 65535) candidate = port - 100;
        if (candidate < 1024) candidate = 25665;
        if (candidate == port) candidate = (port < 65535) ? (port + 1) : (port - 1);
        return candidate;
    }

    QString displaySkinSyncRootUrl(const QString& resolvedBindHost = QString()) const {
        QString host = resolvedBindHost.trimmed();
        if (host.isEmpty()) {
            host = (networkMode == ServerNetworkMode::Localhost || bindAddress.isEmpty() || bindAddress == "0.0.0.0")
                       ? QStringLiteral("127.0.0.1")
                       : bindAddress.trimmed();
        }
        if (host.contains(':') && !host.startsWith('[')) {
            host = QString("[%1]").arg(host);
        }
        return QString("http://%1:%2/csl/").arg(host).arg(effectiveSkinSyncPort());
    }
};

// Structured common server.properties fields (§18) paired with raw line preservation.
struct ServerPropertiesConfig {
    QString motd = "A hikoLauncher local Minecraft server";
    int serverPort = 25565;
    int maxPlayers = 10;
    QString difficulty = "normal";      // peaceful, easy, normal, hard
    QString gameMode = "survival";      // survival, creative, adventure, spectator
    bool hardcore = false;
    bool pvp = true;
    int spawnProtection = 16;
    int viewDistance = 10;
    int simulationDistance = 8;
    bool whiteList = false;
    bool onlineMode = true;             // Online authentication enabled by default (§19)
    QString serverIp = "127.0.0.1";     // Loopback-only default (§19)
    QString levelName = "world";
    QString levelSeed;
    QString levelType = "minecraft:normal";
    bool allowFlight = false;
};

struct ServerPropertiesLine {
    bool isKeyValue = false;
    QString rawLine;
    QString key;
    QString value;
};

// Round-trip server.properties document preserving comments, ordering, and unknown keys (§18).
struct ServerPropertiesDocument {
    QVector<ServerPropertiesLine> lines;
    QMap<QString, QString> values;

    bool hasKey(const QString& key) const { return values.contains(key); }
    QString value(const QString& key, const QString& fallback = QString()) const {
        return values.value(key, fallback);
    }
    void setValue(const QString& key, const QString& val);
    ServerPropertiesConfig toConfig() const;
    void applyConfig(const ServerPropertiesConfig& cfg);
    QByteArray serialize() const;
};

struct ServerWorldInspection {
    bool valid = false;
    bool isArchive = false;
    QString sourcePath;
    QString levelName;
    QString mcVersionName;
    int dataVersion = 0;
    QString gameMode;
    QString seedText;
    bool hasOverworld = false;
    bool hasNether = false;
    bool hasEnd = false;
    QStringList customDimensions;
    qint64 totalSizeBytes = 0;
    QStringList warnings;
    bool isUnsafeDowngrade = false;
    QString errorMessage;
};

enum class ProfileModServerSideHint {
    RecommendedServer = 0,
    UnknownReview = 1,
    LikelyClientOnly = 2
};

struct ProfileModCopyCandidate {
    QString relativePath;           // e.g. "mods/waystones.jar"
    QString absolutePath;
    QString displayName;
    QString modId;
    QString version;
    bool enabled = true;
    ProfileModServerSideHint hint = ProfileModServerSideHint::UnknownReview;
    QString reason;
    bool selectedByDefault = true;
};

struct ServerConsoleLine {
    QString timestamp;
    LogSeverity severity = LogSeverity::Info;
    QString text;
    bool isStderr = false;
};

struct ServerLaunchCommand {
    bool ok = false;
    QString errorMessage;
    QString program;                // Selected Java executable
    QStringList arguments;          // Structured arguments (ZERO shell strings!)
    QString workingDirectory;       // <serverRoot>/server
    QString launchDescription;      // Human-readable summary (e.g. "Forge @unix_args.txt")
    QString javaVersion;
    QStringList warnings;           // e.g., RAM headroom warnings
};

struct ServerInstallProgress {
    QString serverId;
    int percent = 0;                // 0..100
    QString phaseText;
    QString detailText;
};

struct ServerInstallResult {
    bool ok = false;
    bool cancelled = false;
    QString serverId;
    QString errorMessage;
    QString summary;
};

} // namespace hiko
