#pragma once

#include "Models.h"

#include <QFlags>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

// Typed provider identifiers (never scattered string comparisons).
enum class ProviderId {
    Modrinth = 0,
    CurseForge = 1,
    GitHub = 2,
    GitLab = 3,
    DirectUrl = 4,
    LocalFiles = 5,
    FTB = 6,
    ATLauncher = 7,
    Technic = 8,
    Packwiz = 9,
    PlanetMinecraft = 10,
    Hangar = 11
};

inline QString providerIdKey(ProviderId id) {
    switch (id) {
        case ProviderId::Modrinth: return "modrinth";
        case ProviderId::CurseForge: return "curseforge";
        case ProviderId::GitHub: return "github";
        case ProviderId::GitLab: return "gitlab";
        case ProviderId::DirectUrl: return "direct_url";
        case ProviderId::LocalFiles: return "local";
        case ProviderId::FTB: return "ftb";
        case ProviderId::ATLauncher: return "atlauncher";
        case ProviderId::Technic: return "technic";
        case ProviderId::Packwiz: return "packwiz";
        case ProviderId::PlanetMinecraft: return "planetminecraft";
        case ProviderId::Hangar: return "hangar";
    }
    return "local";
}

inline QString providerDisplayName(ProviderId id) {
    switch (id) {
        case ProviderId::Modrinth: return "Modrinth";
        case ProviderId::CurseForge: return "CurseForge";
        case ProviderId::GitHub: return "GitHub";
        case ProviderId::GitLab: return "GitLab";
        case ProviderId::DirectUrl: return "Direct HTTPS URL";
        case ProviderId::LocalFiles: return "Local Files";
        case ProviderId::FTB: return "FTB";
        case ProviderId::ATLauncher: return "ATLauncher";
        case ProviderId::Technic: return "Technic";
        case ProviderId::Packwiz: return "packwiz";
        case ProviderId::PlanetMinecraft: return "Planet Minecraft";
        case ProviderId::Hangar: return "Hangar";
    }
    return "Local Files";
}

inline bool providerIdFromKey(const QString& key, ProviderId* out) {
    const QString k = key.trimmed().toLower();
    if (k == "modrinth") { if (out) *out = ProviderId::Modrinth; return true; }
    if (k == "curseforge" || k == "flame") { if (out) *out = ProviderId::CurseForge; return true; }
    if (k == "github") { if (out) *out = ProviderId::GitHub; return true; }
    if (k == "gitlab") { if (out) *out = ProviderId::GitLab; return true; }
    if (k == "direct_url" || k == "direct") { if (out) *out = ProviderId::DirectUrl; return true; }
    if (k == "local" || k == "local_files") { if (out) *out = ProviderId::LocalFiles; return true; }
    if (k == "ftb") { if (out) *out = ProviderId::FTB; return true; }
    if (k == "atlauncher") { if (out) *out = ProviderId::ATLauncher; return true; }
    if (k == "technic") { if (out) *out = ProviderId::Technic; return true; }
    if (k == "packwiz") { if (out) *out = ProviderId::Packwiz; return true; }
    if (k == "planetminecraft") { if (out) *out = ProviderId::PlanetMinecraft; return true; }
    if (k == "hangar") { if (out) *out = ProviderId::Hangar; return true; }
    return false;
}

enum class ProviderCapability : quint32 {
    None                 = 0,
    Search               = 1u << 0,
    ProjectDetails       = 1u << 1,
    VersionList          = 1u << 2,
    McVersionFilter      = 1u << 3,
    LoaderFilter         = 1u << 4,
    CategoryFilter       = 1u << 5,
    DirectDownload       = 1u << 6,
    Dependencies         = 1u << 7,
    MediaGallery         = 1u << 8,
    HashIdentification   = 1u << 9,
    RepositoryReleases   = 1u << 10,
    DirectUrlImport      = 1u << 11,
    RequiresApiKey       = 1u << 12
};
Q_DECLARE_FLAGS(ProviderCapabilities, ProviderCapability)
Q_DECLARE_OPERATORS_FOR_FLAGS(ProviderCapabilities)

enum class ProviderRuntimeState {
    Enabled = 0,
    Disabled = 1,
    Available = 2,
    RequiresConfiguration = 3,
    TemporarilyUnavailable = 4,
    RateLimited = 5,
    UnsupportedCapability = 6,
    NotImplemented = 7
};

inline QString providerRuntimeStateName(ProviderRuntimeState s) {
    switch (s) {
        case ProviderRuntimeState::Enabled: return "Enabled";
        case ProviderRuntimeState::Disabled: return "Disabled";
        case ProviderRuntimeState::Available: return "Available";
        case ProviderRuntimeState::RequiresConfiguration: return "Requires Configuration";
        case ProviderRuntimeState::TemporarilyUnavailable: return "Temporarily Unavailable";
        case ProviderRuntimeState::RateLimited: return "Rate Limited";
        case ProviderRuntimeState::UnsupportedCapability: return "Unsupported Capability";
        case ProviderRuntimeState::NotImplemented: return "Not Implemented";
    }
    return "Disabled";
}

enum class RemoteReleaseChannel {
    Release = 0,
    Beta = 1,
    Alpha = 2,
    Unknown = 3
};

inline QString remoteReleaseChannelName(RemoteReleaseChannel c) {
    switch (c) {
        case RemoteReleaseChannel::Release: return "Release";
        case RemoteReleaseChannel::Beta: return "Beta";
        case RemoteReleaseChannel::Alpha: return "Alpha";
        case RemoteReleaseChannel::Unknown: return "Unknown";
    }
    return "Unknown";
}

enum class RemoteDependencyType {
    Required = 0,
    Optional = 1,
    Incompatible = 2,
    Embedded = 3
};

inline QString remoteDependencyTypeName(RemoteDependencyType t) {
    switch (t) {
        case RemoteDependencyType::Required: return "Required";
        case RemoteDependencyType::Optional: return "Optional";
        case RemoteDependencyType::Incompatible: return "Incompatible";
        case RemoteDependencyType::Embedded: return "Embedded";
    }
    return "Optional";
}

enum class SearchSortMode {
    Relevance = 0,
    Downloads = 1,
    Updated = 2,
    Newest = 3,
    Followers = 4
};

inline QString searchSortModeName(SearchSortMode m) {
    switch (m) {
        case SearchSortMode::Relevance: return "Relevance";
        case SearchSortMode::Downloads: return "Most Downloads";
        case SearchSortMode::Updated: return "Recently Updated";
        case SearchSortMode::Newest: return "Newest";
        case SearchSortMode::Followers: return "Most Followed";
    }
    return "Relevance";
}

struct ProviderDescriptor {
    ProviderId id = ProviderId::Modrinth;
    QString key;
    QString displayName;
    ProviderCapabilities capabilities = ProviderCapability::None;
    ProviderRuntimeState state = ProviderRuntimeState::NotImplemented;
    bool userEnabled = true;
    int priority = 1;
    QString supportedTypesText;
    QString statusMessage;
    QString notes;
    QString apiBaseUrl;
    qint64 rateLimitResetMs = 0;
};

struct RemoteGalleryImage {
    QString url;
    QString title;
    QString description;
    bool featured = false;
};

struct RemoteAlternateSource {
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString websiteUrl;
    QString evidenceType;   // e.g. "source_repo_url", "verified_link", "artifact_hash"
};

struct RemoteProjectSummary {
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;          // Stable provider-specific ID (e.g. Modrinth "gvQqBUqZ", CurseForge "429235")
    QString slug;
    QString name;
    QString summary;
    QStringList authors;
    ContentType contentType = ContentType::Mod;
    QString iconUrl;
    QString websiteUrl;
    QString sourceRepoUrl;      // Normalized git repo URL if published upstream (used conservatively for identity)
    QStringList mcVersions;
    QStringList loaders;        // Normalized: "Fabric", "Forge", "NeoForge", "Quilt", "DataPack", etc.
    QStringList categories;
    qint64 downloads = 0;
    qint64 followers = 0;
    QString updatedAt;
    QString createdAt;
    ModSide side = ModSide::Unknown;
    QString clientSideRaw;      // e.g. "required", "optional", "unsupported"
    QString serverSideRaw;
    bool allowsDirectDownload = true;

    // Conservative verified multi-source links (never merged solely by name)
    QVector<RemoteAlternateSource> alternateSources;
    QString canonicalKey;
};

struct RemoteProjectDetails {
    RemoteProjectSummary summary;
    QString fullDescription;
    QString bodyFormat = "markdown"; // "markdown", "html", "plain"
    QString issuesUrl;
    QString wikiUrl;
    QString licenseId;
    QVector<RemoteGalleryImage> gallery;
    bool loaded = false;
    bool fromCache = false;
    bool cacheExpired = false;
    qint64 fetchedAtMs = 0;
};

struct RemoteDependency {
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString versionId;
    QString fileName;
    QString displayName;        // Populated when known or resolved
    RemoteDependencyType type = RemoteDependencyType::Required;
};

struct RemoteVersionFile {
    QString fileName;
    QString downloadUrl;
    qint64 sizeBytes = -1;
    bool primary = true;
    QString sha1;
    QString sha512;
    QString md5;
    quint32 murmur2Fingerprint = 0;
};

struct RemoteVersionInfo {
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString versionId;
    QString name;
    QString versionNumber;
    RemoteReleaseChannel channel = RemoteReleaseChannel::Release;
    QString publishedAt;
    QString changelog;
    QStringList mcVersions;
    QStringList loaders;
    QVector<RemoteDependency> dependencies;
    QVector<RemoteVersionFile> files;
    bool allowsDirectDownload = true;
    QString officialPageUrl;

    const RemoteVersionFile* primaryFile() const {
        for (const auto& f : files) if (f.primary) return &f;
        return files.isEmpty() ? nullptr : &files.first();
    }
};

struct ProviderSearchQuery {
    QVector<ProviderId> providers; // Empty = all enabled search-capable providers
    ContentType contentType = ContentType::Mod;
    QString queryText;
    QString mcVersion;             // Empty = any MC version
    QString loader;                // Empty = any loader ("Fabric", "Forge", "NeoForge")
    QString category;              // Empty = all categories
    SearchSortMode sortMode = SearchSortMode::Relevance;
    int offset = 0;
    int limit = 20;
    bool bypassCache = false;
    quint64 requestId = 0;
};

struct ProviderSearchPage {
    ProviderId providerId = ProviderId::Modrinth;
    QVector<RemoteProjectSummary> items;
    int totalHits = 0;
    int offset = 0;
    int limit = 20;
    bool ok = false;
    bool cancelled = false;
    bool fromCache = false;
    bool cacheExpired = false;
    bool rateLimited = false;
    bool timedOut = false;
    bool unsupported = false;
    int retryAfterSeconds = 0;
    QString errorMessage;
    quint64 requestId = 0;
};

enum class SearchTerminalState {
    Success = 0,
    Empty = 1,
    Failed = 2,
    TimedOut = 3,
    Cancelled = 4,
    Unsupported = 5
};

struct ProviderConnectionTestResult {
    ProviderId providerId = ProviderId::Modrinth;
    bool ok = false;
    ProviderRuntimeState resultingState = ProviderRuntimeState::Available;
    QString message;
    qint64 latencyMs = 0;
};

struct IdentifiedFileMatch {
    QString relativePath;
    QString sha1;
    QString sha512;
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString versionId;
    QString projectName;
    QString versionNumber;
    QString sourceUrl;
};

// Dependency inspection breakdown for Milestone 3.0 (honest reporting, no speculative auto-solver yet)
enum class DependencyCheckState {
    Satisfied = 0,
    MissingRequired = 1,
    MissingOptional = 2,
    IncompatiblePresent = 3,
    Embedded = 4,
    Unknown = 5
};

struct DependencyCheckItem {
    RemoteDependency dep;
    DependencyCheckState state = DependencyCheckState::Unknown;
    QString explanation;
};

struct ContentInstallPreview {
    QString profileId;
    QString worldFolder;            // Required when contentType == DataPack
    RemoteProjectSummary project;
    RemoteVersionInfo version;
    RemoteVersionFile selectedFile;
    bool profileRunning = false;
    bool directDownloadAllowed = true;
    bool matchesProfileMcVersion = true;
    bool matchesProfileLoader = true;
    bool compatibilityUnknown = false;
    bool filenameCollision = false;
    QString targetDirectory;
    QString targetFilePath;
    QStringList warnings;
    QVector<DependencyCheckItem> dependencyChecks;

    bool hasMissingRequiredDependencies() const {
        for (const auto& d : dependencyChecks) {
            if (d.state == DependencyCheckState::MissingRequired) return true;
        }
        return false;
    }
    bool hasIncompatibleDependencies() const {
        for (const auto& d : dependencyChecks) {
            if (d.state == DependencyCheckState::IncompatiblePresent) return true;
        }
        return false;
    }
};

struct ContentInstallResult {
    bool ok = false;
    bool cancelled = false;
    QString profileId;
    LocalContentType localType = LocalContentType::Mod;
    QString installedRelativePath;
    QString installedAbsolutePath;
    QString fileName;
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString versionId;
    QString errorMessage;
    QStringList postInstallNotes;
};

inline QString formatCompactDownloads(qint64 count) {
    if (count < 1000) return QString::number(count);
    if (count < 1000000) return QString("%1K").arg(count / 1000.0, 0, 'f', 1);
    return QString("%1M").arg(count / 1000000.0, 0, 'f', 1);
}

inline LocalContentType toLocalContentType(ContentType t, bool* supportedOut = nullptr) {
    if (supportedOut) *supportedOut = true;
    switch (t) {
        case ContentType::Mod: return LocalContentType::Mod;
        case ContentType::ResourcePack: return LocalContentType::ResourcePack;
        case ContentType::ShaderPack: return LocalContentType::ShaderPack;
        case ContentType::DataPack: return LocalContentType::DataPack;
        case ContentType::WorldMap: return LocalContentType::World;
        case ContentType::TexturePack: return LocalContentType::TexturePack;
        default:
            if (supportedOut) *supportedOut = false;
            return LocalContentType::Mod;
    }
}

} // namespace hiko
