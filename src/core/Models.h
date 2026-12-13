#pragma once

#include "TrayVisibilityPolicy.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

enum class LoaderType {
    Vanilla,
    Fabric,
    Forge,
    NeoForge
};

inline QString loaderName(LoaderType type) {
    switch (type) {
        case LoaderType::Vanilla: return "Vanilla";
        case LoaderType::Fabric: return "Fabric";
        case LoaderType::Forge: return "Forge";
        case LoaderType::NeoForge: return "NeoForge";
    }
    return "Vanilla";
}

enum class VersionCategory {
    Release,
    Snapshot,
    Historical,
    Modded
};

inline QString versionCategoryName(VersionCategory c) {
    switch (c) {
        case VersionCategory::Release: return "Release";
        case VersionCategory::Snapshot: return "Snapshot";
        case VersionCategory::Historical: return "Historical";
        case VersionCategory::Modded: return "Modded";
    }
    return "Release";
}

enum class AccountType {
    Local = 0,
    Microsoft = 1
};

inline QString accountTypeName(AccountType t) {
    return t == AccountType::Microsoft ? "Microsoft Account" : "Local Account";
}

enum class SkinModel {
    Classic = 0, // Wide (4px arms)
    Slim = 1     // Slim (3px arms)
};

inline QString skinModelName(SkinModel m) {
    return m == SkinModel::Slim ? "Slim (3px)" : "Classic (4px)";
}

inline QString skinModelApiKey(SkinModel m) {
    return m == SkinModel::Slim ? "slim" : "default";
}

enum class AccountSkinSource {
    AutoDefault = 0,     // Minecraft automatic default skin derived from account offline UUID
    StandardDefault = 1, // Explicitly selected official Minecraft default character (Steve/Alex/Ari/Efe/Kai/Makena/Noor/Sunny/Zuri)
    Custom = 2           // User-imported custom 64x64 (or converted 64x32) PNG skin
};

inline QString accountSkinSourceKey(AccountSkinSource s) {
    switch (s) {
        case AccountSkinSource::AutoDefault:     return QStringLiteral("auto_default");
        case AccountSkinSource::StandardDefault: return QStringLiteral("standard_default");
        case AccountSkinSource::Custom:          return QStringLiteral("custom");
    }
    return QStringLiteral("auto_default");
}

inline AccountSkinSource accountSkinSourceFromKey(const QString& key) {
    const QString low = key.trimmed().toLower();
    if (low == "custom") return AccountSkinSource::Custom;
    if (low == "standard_default") return AccountSkinSource::StandardDefault;
    return AccountSkinSource::AutoDefault;
}

enum class CustomSkinProfileMode {
    Auto = 0,     // Use custom skin when CustomSkinLoader is present (prompt before adding mod)
    Enabled = 1,  // Explicitly enabled for this profile
    Disabled = 2  // Explicitly disabled for this profile
};

enum class MicrosoftAccountAuthState {
    NotApplicable = 0,  // Local offline account
    Authenticated = 1,  // Valid Minecraft Services token & verified Java Edition entitlement
    Expired = 2,        // Access token expired; automatic refresh or reauthentication required
    NoEntitlement = 3,  // Signed into Microsoft/Xbox, but account does not own Minecraft: Java Edition
    NeedsReauth = 4,    // Refresh token revoked/missing; interactive sign-in required
    SessionOnly = 5     // Authenticated in memory only (no system keyring available; clears on exit)
};

inline QString microsoftAuthStateName(MicrosoftAccountAuthState s) {
    switch (s) {
        case MicrosoftAccountAuthState::NotApplicable: return QStringLiteral("Local Offline");
        case MicrosoftAccountAuthState::Authenticated: return QStringLiteral("Authenticated");
        case MicrosoftAccountAuthState::Expired:       return QStringLiteral("Session Expired");
        case MicrosoftAccountAuthState::NoEntitlement: return QStringLiteral("No Java Edition Entitlement");
        case MicrosoftAccountAuthState::NeedsReauth:   return QStringLiteral("Reauthentication Required");
        case MicrosoftAccountAuthState::SessionOnly:   return QStringLiteral("Authenticated (Session-Only)");
    }
    return QStringLiteral("Unknown");
}

struct Account {
    QString id;               // Stable internal UUID (never keyed by display name)
    QString username;
    AccountType type = AccountType::Local;
    bool isDefault = false;
    QString statusText;       // e.g. "Local offline account" or "Microsoft account (Authenticated)"
    QString avatarColor;      // Hex color for avatar emblem
    QString avatarPath;       // Optional managed custom avatar image path
    AccountSkinSource skinSource = AccountSkinSource::AutoDefault;
    QString defaultSkinId;    // Standard Minecraft character key when skinSource == StandardDefault (e.g. "steve", "alex", "ari"...)
    QString skinPath;         // Absolute resolved path to launcher-managed skin PNG (when skinSource == Custom)
    SkinModel skinModel = SkinModel::Classic;
    QString skinSha256;       // SHA-256 of managed skin PNG
    QString skinUpdatedAt;    // ISO-8601 UTC
    QString createdAt;        // ISO-8601 UTC
    QString updatedAt;        // ISO-8601 UTC
    QString lastUsed;

    // Non-secret Microsoft / Minecraft Java Edition metadata (Schema v13; tokens live ONLY in SecretStore!)
    QString minecraftUuid;          // Official 32-char lowercase hex Mojang UUID (without dashes)
    QString xuid;                   // Xbox User ID (public identifier used for --xuid)
    MicrosoftAccountAuthState authState = MicrosoftAccountAuthState::NotApplicable;
    bool ownsMinecraftJava = false; // True only after verified entitlements/mcstore check
    QString tokenExpiresAt;         // ISO-8601 UTC expiry timestamp (never the token itself!)
    QString officialSkinUrl;        // Official textures.minecraft.net skin URL
    QString officialSkinVariant;    // "classic" or "slim"
    QString officialCapeUrl;        // Active official cape texture URL (if any)
    QString officialCapeAlias;      // Active official cape alias (e.g., "Migrator", "Pan")
    QString credentialStorageMode;  // "keyring" or "session_only"

    bool isMicrosoft() const { return type == AccountType::Microsoft; }
    bool hasCustomSkin() const {
        return skinSource == AccountSkinSource::Custom && !skinPath.trimmed().isEmpty();
    }
    bool hasExplicitSkinSelection() const {
        return hasCustomSkin()
               || (skinSource == AccountSkinSource::StandardDefault && !defaultSkinId.trimmed().isEmpty());
    }
};

enum class ModSide {
    Client,
    Server,
    Both,
    Unknown
};

inline QString modSideName(ModSide s) {
    switch (s) {
        case ModSide::Client: return "Client";
        case ModSide::Server: return "Server";
        case ModSide::Both: return "Both";
        case ModSide::Unknown: return "Unknown";
    }
    return "Unknown";
}

enum class CompatState {
    Compatible,
    UpdateAvailable,
    MissingDependency,
    PotentialIncompatibility,
    UnknownCompatibility
};

struct ModItem {
    QString id;
    QString name;
    QString fileName;
    QString version;
    QString latestVersion;
    QString author;
    QString description;
    QString source;           // Modrinth, CurseForge, Local JAR, GitHub
    bool enabled = true;
    ModSide side = ModSide::Both;
    CompatState compat = CompatState::Compatible;
    QStringList dependencies;
    QString missingDepName;
    QString sizeText;
    QString iconColor;
};

struct WorldItem {
    QString id;
    QString name;
    QString folderName;
    QString mcVersion;
    QString lastModified;
    QString sizeText;
    QString gameMode;
    QString compatibilityNote; // e.g., "Matches instance 1.21.4", "Created on 1.20.4 (upgrade prompt in MC)"
    QString seedPreview;
};

struct PackItem {
    QString id;
    QString name;
    QString version;
    QString latestVersion;
    QString author;
    QString type;             // ResourcePack, ShaderPack, DataPack, TexturePack
    QString source = "Modrinth";
    bool enabled = true;
    CompatState compat = CompatState::Compatible;
    QString sizeText;
    QString compatNote;
};

struct MultiplayerServerEntry {
    QString name;
    QString address;
    QString motd;
    bool resourcePackPrompt = true;
};

enum class ProfileOrigin {
    StandardVersion,
    CustomProfile,
    Modpack
};

inline QString profileOriginName(ProfileOrigin o) {
    switch (o) {
        case ProfileOrigin::StandardVersion: return "Version";
        case ProfileOrigin::CustomProfile: return "Custom";
        case ProfileOrigin::Modpack: return "Modpack";
    }
    return "Version";
}

enum class ProfileInstallState {
    NotInstalled = 0,
    Installing = 1,       // Downloading required Minecraft files
    Installed = 2,
    Corrupted = 3,        // Incomplete / needs repair
    CheckingFiles = 4,
    WaitingForJava = 5,
    Verifying = 6,
    Failed = 7
};

inline QString profileInstallStateName(ProfileInstallState s) {
    switch (s) {
        case ProfileInstallState::NotInstalled: return "Not Installed";
        case ProfileInstallState::Installing: return "Downloading";
        case ProfileInstallState::Installed: return "Installed";
        case ProfileInstallState::Corrupted: return "Incomplete";
        case ProfileInstallState::CheckingFiles: return "Checking Files";
        case ProfileInstallState::WaitingForJava: return "Waiting for Java";
        case ProfileInstallState::Verifying: return "Verifying";
        case ProfileInstallState::Failed: return "Install Failed";
    }
    return "Not Installed";
}

struct MinecraftVersionEntry {
    QString id;                   // Official version ID (e.g., "1.21.4", "25w10a", "b1.7.3")
    QString type;                 // Official Mojang type: "release", "snapshot", "old_beta", "old_alpha"
    VersionCategory category = VersionCategory::Release;
    QString url;                  // Package metadata JSON URL
    QString releaseTime;          // ISO-8601 releaseTime
    QString releaseDateShort;     // YYYY-MM-DD display date
    QString updatedTime;          // ISO-8601 time
    QString sha1;                 // Integrity SHA-1 hash from manifest v2
    int complianceLevel = 0;
};

enum class MetadataFetchState {
    Idle,
    Loading,
    ReadyLive,
    ReadyCached,
    OfflineCached,
    OfflineNoCache,
    ErrorWithCache,
    ErrorNoCache
};

enum class JavaOverrideMode {
    InheritGlobal = 0,
    AutoForProfile = 1,
    ManualPath = 2
};

struct LaunchTarget {
    QString id;                       // Stable UUID
    QString name;
    bool isInstance = false;          // Derived: origin != StandardVersion
    ProfileOrigin origin = ProfileOrigin::StandardVersion;
    QString mcVersion;
    VersionCategory category = VersionCategory::Release;
    LoaderType loader = LoaderType::Vanilla;
    QString loaderVersion;
    ProfileInstallState installState = ProfileInstallState::NotInstalled;
    bool installed = false;           // Derived: installState == Installed
    bool running = false;
    QString groupName;                // Optional grouping label
    QString iconKey;                  // Fallback emblem key ("emerald", "sakura", "cube", "fabric", "forge", "neoforge", "vanilla")
    QString customIconPath;           // Managed relative or absolute path to custom icon image
    QString coverKey;                 // Curated fallback cover theme key
    QString coverImagePath;           // Managed relative or absolute path to custom cover image
    QString sourceMetadata;           // Optional origin/source metadata
    QString description;
    QString createdAt;                // ISO-8601 UTC
    QString updatedAt;                // ISO-8601 UTC
    QString lastPlayed;               // Empty/unset until actually played
    QString sizeText;
    QString releaseDate;
    QString installPath;              // Resolved absolute profile directory (profiles/<uuid>)
    QString gameDir;                  // Resolved absolute mutable game directory (profiles/<uuid>/game)

    // Per-profile overrides
    bool useGlobalJava = true;
    JavaOverrideMode javaOverrideMode = JavaOverrideMode::InheritGlobal;
    QString javaPath;
    bool useGlobalMemory = true;
    int minRamMb = 1024;
    int maxRamMb = 4096;
    bool useGlobalJvmArgs = true;
    QString customJvmArgs;
    QString accountOverrideId;        // empty = use global active account
    bool useGlobalPerf = true;
    bool enableGameMode = false;
    bool enableMangoHud = false;
    CustomSkinProfileMode customSkinMode = CustomSkinProfileMode::Auto;
    bool useGlobalWindow = true;
    QString windowWidth = "1280";
    QString windowHeight = "720";
    bool startMaximized = false;
    bool fullscreen = false;

    // Nested content (populated from real disk inspection or mock contexts)
    // Optional ZeroTier / LAN cosmetic-only multiplayer synchronization (v0.6.0, Schema v13).
    // Explicitly opt-in per profile; when enabled on Vanilla, labels the profile
    // "Vanilla + hiko Cosmetic Support" and uses the cosmetic-only agent (zero auth modification).
    bool cosmeticSyncEnabled = false;
    QString cosmeticSyncServerUrl;   // e.g. "https://10.x.y.z:25665"
    QString cosmeticSyncCertFp;      // Pinned 64-hex SHA-256 TLS certificate fingerprint
    QString cosmeticSyncKeyId;       // Scoped per-player keyId (HMAC secret lives ONLY in SecretStore!)

    QVector<ModItem> mods;
    QVector<WorldItem> worlds;
    QVector<PackItem> resourcePacks;
    QVector<PackItem> shaderPacks;
    QVector<PackItem> dataPacks;
    QVector<PackItem> texturePacks;
    QVector<MultiplayerServerEntry> multiplayerServers;
};

using GameProfile = LaunchTarget;

enum class ContentType {
    Mod,
    Modpack,
    ResourcePack,
    ShaderPack,
    DataPack,
    WorldMap,
    TexturePack,
    ServerPlugin
};

inline QString contentTypeName(ContentType t) {
    switch (t) {
        case ContentType::Mod: return "Mods";
        case ContentType::Modpack: return "Modpacks";
        case ContentType::ResourcePack: return "Resource Packs";
        case ContentType::ShaderPack: return "Shader Packs";
        case ContentType::DataPack: return "Data Packs";
        case ContentType::WorldMap: return "Worlds & Maps";
        case ContentType::TexturePack: return "Texture Packs";
        case ContentType::ServerPlugin: return "Server Plugins";
    }
    return "Mods";
}

enum class DataFreshness {
    Online,
    Cached,
    Stale,
    Unavailable
};

inline QString freshnessName(DataFreshness f) {
    switch (f) {
        case DataFreshness::Online: return "Online";
        case DataFreshness::Cached: return "Cached";
        case DataFreshness::Stale: return "Stale Cache";
        case DataFreshness::Unavailable: return "Unavailable";
    }
    return "Cached";
}

struct ContentRelease {
    QString versionNumber;
    QString mcVersions;
    QString loader;
    QString releaseDate;
    QString fileSize;
    QString source;
    bool compatibleWithCurrent = true;
};

struct ContentProject {
    QString canonicalId;
    QString name;
    QString author;
    QString summary;
    QString fullDescription;
    ContentType type = ContentType::Mod;
    QStringList sources;              // Multi-source canonical identity (§21)
    QString primarySource;
    bool hasUncertainDuplicate = false;
    QString duplicateHint;
    QStringList supportedMcVersions;
    QStringList supportedLoaders;
    QStringList categories;
    ModSide side = ModSide::Both;
    QString downloadsText;
    QString latestVersion;
    QString installedVersion;
    bool installedInSelected = false;
    bool compatibleWithSelected = true;
    DataFreshness freshness = DataFreshness::Cached;
    QStringList requiredDependencies;
    QStringList optionalDependencies;
    QString conflictNote;
    QString iconColor;
    QString externalUrl;
    QVector<ContentRelease> releases;
};

enum class ProviderState {
    Enabled,
    Disabled,
    Unavailable,
    RequiresConfig,
    NotImplemented
};

inline QString providerStateName(ProviderState s) {
    switch (s) {
        case ProviderState::Enabled: return "Enabled";
        case ProviderState::Disabled: return "Disabled";
        case ProviderState::Unavailable: return "Unavailable";
        case ProviderState::RequiresConfig: return "Requires Configuration";
        case ProviderState::NotImplemented: return "Not Implemented";
    }
    return "Disabled";
}

struct ProviderConfig {
    QString id;
    QString name;
    ProviderState state = ProviderState::Enabled;
    int priority = 1;
    QString supportedTypes;
    QString connectionStatus;
    bool requiresApiKey = false;
    QString apiKeyPlaceholder;
    QString notes;
};

struct TemplateItem {
    QString id;
    QString name;
    QString description;
    QString iconKey;
    QString targetMcVersion;
    LoaderType loader = LoaderType::Fabric;
    QStringList includedMods;
    QStringList resourcePacks;
    QStringList shaderPacks;
    QStringList dataPacks;
    QStringList configFiles;
    QString compatibilitySummary;
    QString updatedAt;
};

enum class ServerStatus {
    Stopped,
    Starting,
    Running,
    Stopping,
    Crashed
};

inline QString serverStatusName(ServerStatus s) {
    switch (s) {
        case ServerStatus::Stopped: return "Stopped";
        case ServerStatus::Starting: return "Starting...";
        case ServerStatus::Running: return "Running";
        case ServerStatus::Stopping: return "Stopping...";
        case ServerStatus::Crashed: return "Crashed";
    }
    return "Stopped";
}

enum class NetworkMode {
    Localhost,
    LAN,
    ZeroTier
};

inline QString networkModeName(NetworkMode m) {
    switch (m) {
        case NetworkMode::Localhost: return "Localhost";
        case NetworkMode::LAN: return "LAN";
        case NetworkMode::ZeroTier: return "ZeroTier";
    }
    return "Localhost";
}

enum class ServerModDecision {
    Include,
    ExcludeClientOnly,
    UnknownNeedsReview,
    RequiredDependency,
    PotentialConflict
};

struct ServerModAnalysisItem {
    QString modName;
    QString fileName;
    QString version;
    ModSide detectedSide = ModSide::Unknown;
    ServerModDecision autoDecision = ServerModDecision::Include;
    bool userInclude = true;
    QString reason;
    QString sourceEvidence;
};

struct ServerPlayer {
    QString username;
    bool online = false;
    bool isOp = false;
    bool whitelisted = true;
    bool banned = false;
    QString pingText;
    QString lastSeen;
};

struct LocalServer {
    QString id;
    QString name;
    QString mcVersion;
    LoaderType loader = LoaderType::Fabric;
    QString loaderVersion;
    ServerStatus status = ServerStatus::Stopped;
    int onlinePlayers = 0;
    int maxPlayers = 10;
    double cpuPercent = 0.0;
    int ramUsedMb = 0;
    int ramAllocatedMb = 4096;
    QString address = "127.0.0.1";
    int port = 25565;
    NetworkMode networkMode = NetworkMode::LAN;
    QString zeroTierNetworkId;
    QString associatedInstanceName;
    QString worldName;
    QString serverPath;
    QString javaPath;
    QString motd = "A hikoLauncher local Minecraft server";
    QString difficulty = "normal";
    QString gameMode = "survival";
    bool onlineMode = true;
    bool whitelistEnabled = true;
    bool pvpEnabled = true;
    bool allowFlight = false;
    int viewDistance = 10;
    int simulationDistance = 8;
    QVector<ServerPlayer> players;
    QVector<ModItem> serverMods;
    QStringList consoleLines;
};

struct ServerResourceSample {
    double cpuPercent = 0.0;      // Combined CPU % used specifically by Minecraft servers
    int ramUsedMb = 0;            // Combined RAM MB used specifically by Minecraft servers
    int ramAllocatedMb = 0;       // Combined RAM MB allocated to running servers
    int runningServers = 0;
};

enum class TaskState {
    Active,
    Pending,
    Paused,
    Completed,
    Failed,
    Cancelled
};

inline QString taskStateName(TaskState s) {
    switch (s) {
        case TaskState::Active: return "Active";
        case TaskState::Pending: return "Pending";
        case TaskState::Paused: return "Paused";
        case TaskState::Completed: return "Completed";
        case TaskState::Failed: return "Failed";
        case TaskState::Cancelled: return "Cancelled";
    }
    return "Pending";
}

struct TaskItem {
    QString id;
    QString title;
    QString targetName;       // Associated instance or content
    QString category;         // Download, Install, Backup, Verify
    TaskState state = TaskState::Active;
    int progress = 0;         // 0..100
    QString speedText;        // e.g. "14.2 MB/s"
    QString downloadedText;   // e.g. "84.2 MB"
    QString totalText;        // e.g. "128.0 MB"
    QString etaText;          // e.g. "00:03"
    QString errorDetails;
};

struct BackupItem {
    QString id;
    QString name;
    QString targetType;       // Instance, World, Local Server, Launcher Config
    QString targetName;
    QString createdAt;
    QString sizeText;
    QString filePath;
    QString notes;
    bool automatic = false;
};

enum class JavaOrigin {
    SystemDetected = 0,
    LauncherManaged = 1,
    Manual = 2
};

inline QString javaOriginName(JavaOrigin o) {
    switch (o) {
        case JavaOrigin::SystemDetected: return "System";
        case JavaOrigin::LauncherManaged: return "Launcher Managed";
        case JavaOrigin::Manual: return "Manual";
    }
    return "System";
}

enum class JavaValidationStatus {
    Valid = 0,
    Missing = 1,
    NotExecutable = 2,
    ProbeFailed = 3,
    ProbeTimeout = 4,
    Unchecked = 5
};

inline QString javaValidationStatusName(JavaValidationStatus s) {
    switch (s) {
        case JavaValidationStatus::Valid: return "Valid";
        case JavaValidationStatus::Missing: return "Missing";
        case JavaValidationStatus::NotExecutable: return "Not Executable";
        case JavaValidationStatus::ProbeFailed: return "Invalid / Failed";
        case JavaValidationStatus::ProbeTimeout: return "Timed Out";
        case JavaValidationStatus::Unchecked: return "Unchecked";
    }
    return "Unchecked";
}

struct JavaRuntime {
    QString id;
    QString version;
    int majorVersion = 0;
    int minorVersion = 0;
    int patchVersion = 0;
    QString vendor;
    QString arch;
    QString path;
    QString canonicalPath;
    JavaOrigin origin = JavaOrigin::SystemDetected;
    JavaValidationStatus validationStatus = JavaValidationStatus::Unchecked;
    QString statusMessage;
    QString lastCheckedAt;
    bool isSystemDetected = true;
    bool isLauncherManaged = false;
    bool isDefault = false;
    bool verified = false;
};

enum class JavaRequirementSource {
    MojangMetadata = 0,
    FallbackRule = 1
};

struct MinecraftJavaRequirement {
    QString mcVersionId;
    int recommendedMajor = 21;
    int minMajor = 21;
    int maxMajor = 25;
    QString component;          // e.g. "java-runtime-delta", "java-runtime-epsilon", "jre-legacy"
    JavaRequirementSource source = JavaRequirementSource::FallbackRule;
    QString summary;            // Human-readable explanation distinguishing authoritative vs fallback
};

struct JavaSelectionResult {
    bool found = false;
    bool compatible = false;
    QString runtimeId;
    QString executablePath;
    QString version;
    int majorVersion = 0;
    QString vendor;
    QString modeLabel;          // e.g. "Global Automatic", "Profile Manual Override"
    QString statusMessage;
    MinecraftJavaRequirement requirement;
};

struct MemoryRecommendation {
    int recommendedMinMb = 1024;
    int recommendedMaxMb = 4096;
    int safeCeilingMb = 6144;
    int reservedOsMb = 2048;
};

struct MemoryValidationResult {
    bool valid = true;
    bool hasWarning = false;
    QString message;
};

struct EffectiveLaunchConfig {
    QString profileId;
    QString profileName;
    QString mcVersion;
    LoaderType loader = LoaderType::Vanilla;

    // Effective Account
    bool hasAccount = false;
    QString accountId;
    QString accountUsername;
    AccountType accountType = AccountType::Local;
    bool accountIsOverride = false;
    QString accountSummary;

    // Effective Java
    JavaSelectionResult javaSelection;

    // Effective Memory
    int minRamMb = 1024;
    int maxRamMb = 4096;
    bool memoryIsAuto = true;
    bool memoryIsOverride = false;
    MemoryValidationResult memoryValidation;

    // Structured JVM arguments (never shell-concatenated)
    QStringList jvmArguments;
    QString rawExtraJvmArgs;
    bool jvmArgsAreOverride = false;

    // Effective Window
    int windowWidth = 1280;
    int windowHeight = 720;
    bool startMaximized = false;
    bool fullscreen = false;
    bool windowIsOverride = false;

    // Effective Linux Wrappers
    bool useGameMode = false;
    bool gameModeAvailable = false;
    bool useMangoHud = false;
    bool mangoHudAvailable = false;
    bool perfIsOverride = false;
};

enum class LogSeverity {
    Debug,
    Info,
    Warning,
    Error
};

struct LogEntry {
    QString timestamp;
    LogSeverity severity = LogSeverity::Info;
    QString source;           // Launcher, Minecraft, Server, Downloader, Diagnostics
    QString message;
};

enum class ThemeMode {
    Dark,
    Light,
    System
};

enum class AccentPreset {
    BalancedMintSakura = 0,
    GreenPrimary = 1,
    PinkPrimary = 2
};

enum class ResourcePolicy {
    Automatic,
    MaxOneServer,
    MaxTwoServers,
    Unlimited
};

enum class CloseBehavior {
    AskEveryTime,
    KeepInBackground,
    CloseCompletely
};

enum class BackgroundHostingExitPolicy {
    AskEveryTime = 0,
    KeepServersRunning = 1,
    StopServersGracefully = 2
};

// Persistent background dedicated server hosting preferences (Milestone 4.2B, §15).
struct BackgroundHostingPreferences {
    bool enabled = true;                         // Route dedicated servers through hikoServerSupervisor
    BackgroundHostingExitPolicy exitPolicy = BackgroundHostingExitPolicy::AskEveryTime;
    bool startSupervisorOnDemand = true;         // Spawn detached supervisor when starting a server
    bool stopUnusedSupervisorWhenIdle = true;    // Exit supervisor cleanly when 0 servers & 0 GUI clients remain
};

// Persistent native backup & recovery preferences (Milestone 5.0B, §14).
struct BackupPreferences {
    QString destinationDir;                      // Empty = default <dataRoot>/backups; supports external HDD
    bool autoBackupEnabled = false;              // Strictly opt-in (§14)
    int frequencyHours = 24;                     // 1, 6, 12, 24, 168
    int retentionCount = 5;                      // Keep newest N backups per target
    int maxStorageMb = 2048;                     // Cap total managed backup storage
    bool backupBeforeContentUpdates = true;
    bool backupBeforeWorldReplace = true;
    bool backupBeforeDbMigration = true;
    bool backupBeforeServerUpdates = true;
    int compressionLevel = 6;                    // 0..9
};

// Persistent secure launcher update preferences (Milestone 5.0C, §21).
struct UpdatePreferences {
    QString channel = "Stable";                  // "Stable", "Beta", "Development"
    bool autoCheckBeforeGui = true;              // Check before opening main GUI
    bool autoInstallUpdates = false;             // Explicit opt-in automatic apply & relaunch
    QString skippedVersion;                      // Version user explicitly chose to skip
    QString customManifestUrl;                   // Optional test/isolated mirror override
};

struct SystemProbeInfo {
    int totalRamMb = 16384;
    int availableRamMb = 8192;
    QString cpuModel = "AMD Ryzen 3 3200G";
    int cpuCores = 4;
    bool hasGameMode = false;
    bool hasMangoHud = false;
    bool hasZeroTier = false;
    QString localLanIp = "192.168.1.42";
};

struct GlobalSettings {
    // General
    QString language = "English (US)";
    bool checkUpdatesOnStartup = true;
    bool rememberSelectedAccount = true;
    bool rememberSelectedTarget = true;
    bool enableCustomLocalSkins = true;
    bool experimentalVanillaSkins = false; // Opt-in Experimental Vanilla Skin Support (§10; default OFF)
    QString defaultLaunchBehavior = "Remember last selected";
    CloseBehavior closeBehavior = CloseBehavior::AskEveryTime;
    bool backgroundModeEnabled = true;
    TrayPreferences tray;

    // Appearance
    ThemeMode themeMode = ThemeMode::Dark;
    AccentPreset accentPreset = AccentPreset::BalancedMintSakura;
    int uiScalePercent = 100;
    int iconSizePx = 40;
    bool compactLayout = false;

    // Minecraft
    QString defaultGameWidth = "1280";
    QString defaultGameHeight = "720";
    bool defaultMaximized = false;
    bool defaultFullscreen = false;
    QString globalJvmArgs = "-XX:+UseG1GC -XX:+UnlockExperimentalVMOptions";
    QString defaultInstanceGroup = "General";

    // Java & Performance
    bool autoSelectJava = true;
    bool autoInstallJava = true;
    QString defaultJavaPath;
    bool autoRamAllocation = true;
    int globalMinRamMb = 1024;
    int globalMaxRamMb = 4096;
    bool useGameMode = false;
    bool useMangoHud = false;

    // Downloads
    int maxConcurrentDownloads = 4;
    QString downloadDir = "~/.local/share/hikoLauncher-dev/downloads";
    int retryCount = 3;
    int cacheLimitMb = 1024;

    // Local Servers
    ResourcePolicy serverResourcePolicy = ResourcePolicy::Automatic;
    QString serversDir = "~/.local/share/hikoLauncher-dev/servers";
    int defaultServerPort = 25565;
    int defaultServerRamMb = 4096;
    bool keepServersInTray = true;
    BackgroundHostingPreferences backgroundHosting;

    // Network
    bool lanDiscoveryEnabled = true;
    bool zeroTierEnabled = false;
    QString preferredZeroTierNetwork;

    // Backups
    QString backupDir = "~/.local/share/hikoLauncher-dev/backups";
    bool autoBackupBeforeUpdate = true;
    bool autoBackupWorlds = false;
    int backupRetentionCount = 10;
    BackupPreferences backups;

    // Updates
    QString updateChannel = "Stable";
    bool autoCheckUpdates = true;
    UpdatePreferences updates;

    // Storage
    QString dataDir = "~/.local/share/hikoLauncher-dev";
    QString instancesDir = "~/.local/share/hikoLauncher-dev/instances";

    // Advanced
    QString logLevel = "Info";
    bool developerOverlay = false;
};

// ================= Milestone 2.4: Real Installed Content Models =================

enum class LocalContentType {
    Mod = 0,
    ResourcePack = 1,
    ShaderPack = 2,
    DataPack = 3,
    World = 4,
    TexturePack = 5
};

inline QString localContentTypeName(LocalContentType t) {
    switch (t) {
        case LocalContentType::Mod: return "Mods";
        case LocalContentType::ResourcePack: return "Resource Packs";
        case LocalContentType::ShaderPack: return "Shader Packs";
        case LocalContentType::DataPack: return "Data Packs";
        case LocalContentType::World: return "Worlds";
        case LocalContentType::TexturePack: return "Texture Packs";
    }
    return "Mods";
}

inline QString localContentSubdir(LocalContentType t) {
    switch (t) {
        case LocalContentType::Mod: return "mods";
        case LocalContentType::ResourcePack: return "resourcepacks";
        case LocalContentType::ShaderPack: return "shaderpacks";
        case LocalContentType::DataPack: return "datapacks";
        case LocalContentType::World: return "saves";
        case LocalContentType::TexturePack: return "texturepacks";
    }
    return "mods";
}

enum class LocalCompatStatus {
    Compatible = 0,
    Incompatible = 1,
    MissingDependency = 2,
    DisabledDependency = 3,
    DuplicateModId = 4,
    UnknownCompatibility = 5
};

inline QString localCompatStatusName(LocalCompatStatus s) {
    switch (s) {
        case LocalCompatStatus::Compatible: return "Compatible";
        case LocalCompatStatus::Incompatible: return "Incompatible";
        case LocalCompatStatus::MissingDependency: return "Missing Dependency";
        case LocalCompatStatus::DisabledDependency: return "Disabled Dependency";
        case LocalCompatStatus::DuplicateModId: return "Duplicate Mod ID";
        case LocalCompatStatus::UnknownCompatibility: return "Unknown Compatibility";
    }
    return "Unknown Compatibility";
}

struct DeclaredDependency {
    QString modId;
    QString versionRange;
    bool required = true;
    ModSide side = ModSide::Both;
    bool isPlatformConstraint = false; // minecraft, fabricloader, forge, neoforge, java
};

// Rich static environment metadata extracted from JAR manifests (Milestone 4.1A, §§5-6).
// Never executes mod bytecode; cached alongside InstalledContentItem in SQLite (parserVersion=3).
struct LocalModEnvironmentMetadata {
    // Fabric (fabric.mod.json)
    bool hasExplicitFabricEnvironment = false; // True when "environment" key was explicitly declared
    QString fabricEnvironmentRaw;              // "client", "server", "*", or ""
    bool hasMainEntrypoint = false;            // entrypoints.main or preLaunch non-empty
    bool hasServerEntrypoint = false;          // entrypoints.server non-empty
    bool hasClientEntrypoint = false;          // entrypoints.client non-empty
    bool hasClientOnlyMixinConfig = false;     // mixin entry environment=="client" or mixin JSON only has "client"
    bool hasCommonOrServerMixinConfig = false; // mixin entry "*"/"server" or mixin JSON has "mixins"/"server"
    QStringList mixinEnvironments;             // Distinct normalized mixin environments seen

    // Forge / NeoForge (META-INF/mods.toml / META-INF/neoforge.mods.toml)
    bool hasTomlClientSideOnlyFlag = false;    // Root clientSideOnly = true
    QString tomlDisplayTest;                   // Advisory only — never sole proof of physical side
    bool hasClientSideRequiredDeps = false;
    bool hasServerSideRequiredDeps = false;

    // Provenance of additional provided IDs
    QStringList embeddedModIds;                // Lowercased mod IDs from nested Jar-in-Jar
    QStringList providedAliasIds;              // Lowercased Fabric "provides" aliases

    // Declared incompatibilities / breaks / conflicts (lowercased modId -> versionRange)
    QHash<QString, QString> breaksConstraints;
    QHash<QString, QString> conflictsConstraints;
};

struct InstalledContentItem {
    QString id;                   // Stable key within profile: relativePath
    QString profileId;
    LocalContentType type = LocalContentType::Mod;
    QString worldFolder;          // Non-empty for LocalContentType::DataPack

    QString fileName;
    QString relativePath;         // Relative to profile gameDir (e.g. "mods/lithium.jar")
    QString absolutePath;
    bool isDirectory = false;
    bool enabled = true;
    bool supportsEnableToggle = false;

    qint64 fileSizeBytes = 0;
    qint64 mtimeMs = 0;
    QString sizeText;
    QString lastModifiedText;

    // Parsed local metadata (never executes mod code)
    QString modId;
    QStringList additionalModIds; // Multi-mod JARs, Fabric "provides", & bundled Jar-in-Jar IDs
    QHash<QString, QString> providedModVersions; // lowercased modId / alias / nested ID -> version string
    QString displayName;
    QString version;
    QStringList authors;
    QString description;
    QString homepageUrl;
    QString license;
    QString detectedLoader;       // "Fabric", "Forge", "NeoForge", "Legacy Forge", "Library", ""
    bool isLibraryOnly = false;
    bool hasMetadata = false;
    QString metadataSource;       // "fabric.mod.json", "META-INF/neoforge.mods.toml", "pack.mcmeta", etc.
    ModSide side = ModSide::Unknown;
    QString declaredMcVersionRange;
    QString declaredLoaderRange;
    QVector<DeclaredDependency> dependencies;
    LocalModEnvironmentMetadata envMeta;

    // Resource / Data pack format metadata
    int packFormat = -1;
    int supportedFormatMin = -1;
    int supportedFormatMax = -1;
    QString packFormatSummary;

    // Cached icon & fallback color
    QString iconEntryPath;
    QString iconCachePath;
    QString iconColor;

    // Conservative local compatibility analysis
    LocalCompatStatus compatStatus = LocalCompatStatus::UnknownCompatibility;
    QString compatSummary;
    QStringList compatDetails;
    QStringList missingDepIds;
    QStringList disabledDepIds;
    QString duplicateConflictFile;

    // Future online provider readiness (empty for local files; never fabricated)
    QString sourceLabel = "Local file";
    QString providerId;
    QString projectId;
    QString versionId;
    QString sourceUrl;
    QString sha1;
    QString sha512;
};

struct InstalledWorldItem {
    QString id;                   // Stable key: "saves/<folderName>"
    QString profileId;
    QString folderName;
    QString relativePath;
    QString absolutePath;
    bool hasValidLevelDat = false;

    QString displayName;          // LevelName from level.dat (fallback folderName)
    QString mcVersionName;        // Version.Name from level.dat
    int dataVersion = 0;
    QString gameMode;             // Survival, Creative, Adventure, Spectator, Hardcore, Unknown
    bool hardcore = false;
    QString seedText;
    qint64 lastPlayedMs = 0;
    QString lastPlayedText;
    qint64 sizeBytes = 0;
    QString sizeText;
    QString iconPath;             // <world>/icon.png if present

    // Read-only datapack lists inspected from level.dat (never silently rewritten)
    QStringList nbtEnabledDataPacks;
    QStringList nbtDisabledDataPacks;
    QVector<InstalledContentItem> dataPacks;

    QString compatibilityNote;
    bool versionMismatchWarning = false;
};

struct ProfileContentSnapshot {
    QString profileId;
    qint64 scannedAtMs = 0;
    qint64 scanDurationMs = 0;
    bool loaded = false;

    QVector<InstalledContentItem> mods;
    QVector<InstalledContentItem> resourcePacks;
    QVector<InstalledContentItem> shaderPacks;
    QVector<InstalledContentItem> texturePacks;
    QVector<InstalledWorldItem> worlds;

    int enabledModCount() const {
        int n = 0;
        for (const auto& m : mods) if (m.enabled) ++n;
        return n;
    }
    int disabledModCount() const {
        int n = 0;
        for (const auto& m : mods) if (!m.enabled) ++n;
        return n;
    }
    int totalDataPackCount() const {
        int n = 0;
        for (const auto& w : worlds) n += w.dataPacks.size();
        return n;
    }
    const InstalledWorldItem* findWorld(const QString& folderName) const {
        for (const auto& w : worlds) if (w.folderName == folderName) return &w;
        return nullptr;
    }
};

struct ContentCopyPreview {
    QString sourceProfileId;
    QString targetProfileId;
    LocalContentType type = LocalContentType::Mod;
    QStringList itemRelativePaths;
    QStringList conflictingFileNames;
    QStringList compatibilityWarnings;
    bool targetProfileRunning = false;
};

struct ContentCopyResult {
    bool ok = false;
    int copiedCount = 0;
    int skippedCount = 0;
    int replacedCount = 0;
    QStringList copiedNames;
    QStringList skippedNames;
    QString errorMessage;
};

} // namespace hiko
