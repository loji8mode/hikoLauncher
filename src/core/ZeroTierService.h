#pragma once

#include "ServerModels.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

enum class ZeroTierAvailabilityState {
    NotInstalled = 0,
    ServiceStopped,
    PermissionDenied,   // zerotier-one running, CLI auth token unreadable by unprivileged user; read-only interface discovery still works!
    Offline,
    Online
};

inline QString zeroTierAvailabilityName(ZeroTierAvailabilityState s) {
    switch (s) {
        case ZeroTierAvailabilityState::NotInstalled: return "Not Installed";
        case ZeroTierAvailabilityState::ServiceStopped: return "Service Stopped";
        case ZeroTierAvailabilityState::PermissionDenied: return "Running (CLI Requires Elevation)";
        case ZeroTierAvailabilityState::Offline: return "Offline";
        case ZeroTierAvailabilityState::Online: return "Online";
    }
    return "Unavailable";
}

enum class ZeroTierNetworkAuthState {
    Unknown = 0,
    Joining,
    WaitingForAuthorization, // ACCESS_DENIED / REQUESTING_CONFIGURATION
    Connected,               // OK + assigned managed IP actually exists
    AccessDenied,
    NotFound,
    Offline
};

inline QString zeroTierNetworkAuthStateName(ZeroTierNetworkAuthState s) {
    switch (s) {
        case ZeroTierNetworkAuthState::Unknown: return "Unknown";
        case ZeroTierNetworkAuthState::Joining: return "Joining...";
        case ZeroTierNetworkAuthState::WaitingForAuthorization: return "Waiting for Authorization";
        case ZeroTierNetworkAuthState::Connected: return "Connected";
        case ZeroTierNetworkAuthState::AccessDenied: return "Access Denied";
        case ZeroTierNetworkAuthState::NotFound: return "Not Found";
        case ZeroTierNetworkAuthState::Offline: return "Offline";
    }
    return "Unknown";
}

struct ZeroTierNetworkInfo {
    QString networkId;                  // 16-hex-char ZeroTier network ID (may be empty if discovered only via zt* interface)
    QString name;                       // Network name from CLI when accessible
    QString interfaceName;              // Linux interface name e.g. "zt..."
    QString rawStatus;                  // Raw status string e.g. "OK", "ACCESS_DENIED", "REQUESTING_CONFIGURATION"
    ZeroTierNetworkAuthState authState = ZeroTierNetworkAuthState::Unknown;
    QStringList assignedIpv4;           // Assigned global IPv4 addresses (without CIDR mask)
    QStringList assignedIpv6;           // Assigned global/ULA IPv6 addresses (without CIDR mask)
    bool interfaceUp = false;
    bool fromCliAuthoritative = false;  // True when parsed from `zerotier-cli -j listnetworks`

    QString primaryIp() const {
        if (!assignedIpv4.isEmpty()) return assignedIpv4.first();
        if (!assignedIpv6.isEmpty()) return assignedIpv6.first();
        return {};
    }
    bool hasUsableIp() const { return !assignedIpv4.isEmpty() || !assignedIpv6.isEmpty(); }
};

struct LocalNetworkInterfaceInfo {
    QString interfaceName;
    QString ipAddress;
    bool isIpv6 = false;
    bool isZeroTier = false;
    bool isLoopback = false;
};

struct ZeroTierSystemStatus {
    bool cliInstalled = false;
    bool daemonInstalled = false;
    bool serviceRunning = false;
    bool nodeOnline = false;
    bool cliPermissionDenied = false;
    ZeroTierAvailabilityState availability = ZeroTierAvailabilityState::NotInstalled;
    QString nodeId;                     // Public 10-hex-char node ID (from CLI or 0644 identity.public — NEVER secret!)
    QString version;
    QString statusMessage;
    QString permissionGuidance;
    QVector<ZeroTierNetworkInfo> networks;
    QVector<LocalNetworkInterfaceInfo> ztInterfaces;
    QVector<LocalNetworkInterfaceInfo> lanInterfaces;
};

struct ServerBindValidationResult {
    bool valid = false;
    bool addressDisappeared = false;    // True if a configured ZeroTier/LAN IP no longer exists locally (NEVER silently fallback to 0.0.0.0!)
    bool portConflict = false;
    QString effectiveBindIp;            // Listening IP written to server-ip in server.properties
    QString effectiveConnectHost;       // Address another player should actually connect to
    QString warningMessage;
    QString errorMessage;
};

struct MultiplayerInvitationInput {
    DedicatedServerRecord server;
    bool onlineMode = true;
    QString effectiveConnectHost;
    QStringList requiredClientModNames; // Confirmed ClientAndServerCompatible mods
};

struct MultiplayerInvitationOutput {
    QString connectAddress;             // e.g. "10.x.y.z:25565" or "[fd00::1]:25565"
    QString invitationText;             // Clean shareable text (ZERO tokens, credentials, or local paths!)
    bool hasOfflineModeWarning = false;
};

// Widget-free ZeroTier discovery, network validation, explicit management & multiplayer invitation service
// (Milestone 4.2C, §§16-23). NEVER weakens ZeroTier permissions, NEVER reads/exposes authtoken.secret,
// and NEVER joins/leaves networks without explicit user action.
class ZeroTierService : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kZeroTierCentralUrl = "https://my.zerotier.com/";

    explicit ZeroTierService(QObject* parent = nullptr);

    // Non-destructive live system inspection (never mutates ZeroTier service or networks!)
    ZeroTierSystemStatus inspectSystemStatus(bool runCliProbe = true) const;
    static QVector<LocalNetworkInterfaceInfo> enumerateLocalInterfaces();
    static QString detectPrimaryLanIp();

    // Pure deterministic parsers & validators (unit-tested directly — §28)
    static bool isValidNetworkId(const QString& nwid);
    static bool parsePublicIdentityNodeId(const QByteArray& identityPublicContent, QString* nodeIdOut);
    static bool parseStatusJson(const QByteArray& jsonBytes,
                                QString* nodeIdOut,
                                bool* onlineOut,
                                QString* versionOut,
                                QString* errorOut = nullptr);
    static bool parseNetworksJson(const QByteArray& jsonBytes,
                                  QVector<ZeroTierNetworkInfo>* networksOut,
                                  QString* errorOut = nullptr);
    static bool isPermissionDeniedCliOutput(const QString& stdoutAndStderr);
    static QString stripCidrSuffix(const QString& ipWithMask);
    static QString formatHostPort(const QString& host, int port);

    // Strict local bind validation & ZeroTier address disappearance check (§20, §21)
    static ServerBindValidationResult validateServerNetworkBinding(
        const DedicatedServerRecord& server,
        const QVector<LocalNetworkInterfaceInfo>& liveInterfaces,
        bool checkPortBind = true);

    // Explicit user-approved ZeroTier network operations (§18, §19)
    struct NetworkActionResult {
        bool ok = false;
        bool permissionDenied = false;
        QString message;
        QString manualCommand;
    };
    static NetworkActionResult joinNetwork(const QString& networkId, bool usePkexec = false);
    static NetworkActionResult leaveNetwork(const QString& networkId, bool usePkexec = false);

    // Shareable multiplayer invitation builder with strict secret/path exclusion (§22, §23)
    static MultiplayerInvitationOutput buildMultiplayerInvitation(const MultiplayerInvitationInput& input);
    static QString redactSensitiveIdentifiersForDisplay(const QString& text);
};

} // namespace hiko
