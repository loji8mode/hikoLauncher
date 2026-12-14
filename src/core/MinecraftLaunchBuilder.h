#pragma once

#include "DataPaths.h"
#include "MinecraftMetadata.h"
#include "Models.h"

#include <QString>
#include <QStringList>

namespace hiko {

struct LaunchBuildInput {
    VersionPackageMetadata versionMeta;
    EffectiveLaunchConfig effectiveConfig;
    QString gameDirectory;
    QString nativesDirectory;
    QString assetsRootDirectory;
    QString gameAssetsDirectory;    // Virtual/resources dir for legacy versions, else assetsRootDirectory
    QString librariesDirectory;
    QString clientJarPath;
    QString logConfigFilePath;      // Optional resolved path to log4j XML
    QString quickPlayMultiplayer;   // Optional "host:port" for Mojang --quickPlayMultiplayer (MC 1.20+)
    QString quickPlaySingleplayer;  // Optional world folder name for Mojang --quickPlaySingleplayer (MC 1.20+)
    QStringList extraJvmArguments;  // Optional launcher-managed JVM properties (e.g., Experimental Vanilla skin session)
    // Official Microsoft / Minecraft Java Edition credentials (in-memory only for AccountType::Microsoft; NEVER logged!)
    QString microsoftUuid;          // 32-char lowercase hex Mojang UUID
    QString microsoftXuid;          // Xbox User ID
    QString microsoftClientId;      // Public OAuth Client ID (not a secret)
    QByteArray microsoftAccessToken;// Ephemeral Minecraft Services access token (never stored in SQLite/logs)
    bool microsoftOwnsJava = false; // Must be true for Microsoft account launch; never bypassed!
    bool allowVerifiedOfflinePlay = false; // Explicit offline-only play for previously authenticated entitled MSA only
    QString microsoftLastVerifiedAt;       // Non-empty ISO timestamp proving prior genuine Mojang verification
    PlatformRuleContext platform = PlatformRuleContext::currentLinux();
};

struct BuiltLaunchCommand {
    bool ok = false;
    QString program;                // Final executable (java, or gamemoderun/mangohud wrapping java)
    QStringList arguments;          // Structured argument list (zero shell concatenation!)
    QString workingDirectory;
    QString nativesDirectory;
    QString offlinePlayerUuid;      // RFC 4122 UUIDv3 derived from OfflinePlayer:<username>
    QStringList unresolvedPlaceholders;
    QString errorMessage;
    QString redactedDisplaySummary; // Safe log summary with sensitive tokens masked
};

// Real Vanilla Minecraft launch argument builder supporting modern structured
// `arguments` arrays and legacy `minecraftArguments` (informed by Prism Launcher rev 5c7ad67d).
class MinecraftLaunchBuilder {
public:
    // RFC 4122 UUIDv3 MD5("OfflinePlayer:" + username) formatted as 32 lowercase hex chars
    static QString offlineUuidForUsername(const QString& username);

    static BuiltLaunchCommand buildCommand(const LaunchBuildInput& input);
    static QString redactSensitiveArguments(const QStringList& args);
};

} // namespace hiko
