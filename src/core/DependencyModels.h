#pragma once

#include "ContentProviderModels.h"
#include "Models.h"

#include <QFlags>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

// ================= Release Channel Preferences (§13 & §16) =================

enum class ReleaseChannelFlag : quint32 {
    None    = 0,
    Release = 1u << 0,
    Beta    = 1u << 1,
    Alpha   = 1u << 2
};
Q_DECLARE_FLAGS(ReleaseChannelMask, ReleaseChannelFlag)
Q_DECLARE_OPERATORS_FOR_FLAGS(ReleaseChannelMask)

inline bool isReleaseChannelAllowed(RemoteReleaseChannel ch, ReleaseChannelMask mask) {
    switch (ch) {
        case RemoteReleaseChannel::Release: return mask.testFlag(ReleaseChannelFlag::Release);
        case RemoteReleaseChannel::Beta:    return mask.testFlag(ReleaseChannelFlag::Beta);
        case RemoteReleaseChannel::Alpha:   return mask.testFlag(ReleaseChannelFlag::Alpha);
        case RemoteReleaseChannel::Unknown: return true; // Conservative for GitHub/Direct where channel is unspecified
    }
    return false;
}

inline QString releaseChannelMaskText(ReleaseChannelMask mask) {
    QStringList parts;
    if (mask.testFlag(ReleaseChannelFlag::Release)) parts << "Release";
    if (mask.testFlag(ReleaseChannelFlag::Beta)) parts << "Beta";
    if (mask.testFlag(ReleaseChannelFlag::Alpha)) parts << "Alpha";
    return parts.isEmpty() ? "Release" : parts.join(" + ");
}

// ================= Persistent Content Pin & Channel Record (SQLite v5) =================

struct ContentPinRecord {
    QString profileId;
    LocalContentType contentType = LocalContentType::Mod;
    QString relativePath;
    QString providerId;             // providerIdKey(ProviderId)
    QString projectId;
    QString pinnedVersionId;        // Empty when not pinned to a specific version
    QString pinnedVersionNumber;
    bool excludeFromBulkUpdates = false;
    ReleaseChannelMask allowedChannels = ReleaseChannelFlag::Release;
    QString updatedAt;

    bool isPinned() const { return !pinnedVersionId.trimmed().isEmpty() || !pinnedVersionNumber.trimmed().isEmpty(); }
};

// ================= Unified Dependency Relationship Model (§6) =================

enum class DependencyRelationType {
    Required = 0,
    Optional = 1,
    Incompatible = 2,
    Embedded = 3,
    Unknown = 4
};

inline QString dependencyRelationTypeName(DependencyRelationType t) {
    switch (t) {
        case DependencyRelationType::Required:     return "Required";
        case DependencyRelationType::Optional:     return "Optional";
        case DependencyRelationType::Incompatible: return "Incompatible";
        case DependencyRelationType::Embedded:     return "Embedded";
        case DependencyRelationType::Unknown:      return "Unknown";
    }
    return "Unknown";
}

inline DependencyRelationType fromRemoteDependencyType(RemoteDependencyType t) {
    switch (t) {
        case RemoteDependencyType::Required:     return DependencyRelationType::Required;
        case RemoteDependencyType::Optional:     return DependencyRelationType::Optional;
        case RemoteDependencyType::Incompatible: return DependencyRelationType::Incompatible;
        case RemoteDependencyType::Embedded:     return DependencyRelationType::Embedded;
    }
    return DependencyRelationType::Unknown;
}

inline QString makeProviderProjectKey(ProviderId provider, const QString& projectId) {
    return providerIdKey(provider) + ":" + projectId.trimmed();
}

inline QString makeProviderProjectKey(const QString& providerKeyStr, const QString& projectId) {
    return providerKeyStr.trimmed().toLower() + ":" + projectId.trimmed();
}

struct NormalizedDependencyEdge {
    ProviderId sourceProvider = ProviderId::Modrinth;
    QString sourceProjectId;
    QString sourceVersionId;
    QString sourceDisplayName;

    ProviderId targetProvider = ProviderId::Modrinth;
    QString targetProjectId;
    QString targetVersionId;        // Exact required version ID when specified upstream
    QString targetFileName;
    QString targetDisplayName;
    QString targetModId;            // Only populated from explicit local JAR metadata (never guessed as provider project ID)
    QString versionConstraint;      // Optional SemVer or Maven range expression
    DependencyRelationType relation = DependencyRelationType::Required;
    QString origin;                 // "modrinth", "curseforge", "fabric_local", "forge_local", "neoforge_local"

    QString targetKey() const {
        return targetProjectId.isEmpty() ? QString() : makeProviderProjectKey(targetProvider, targetProjectId);
    }
};

// ================= Deterministic Solver Catalog Snapshot =================

struct DependencyCatalogEntry {
    RemoteProjectSummary project;
    QVector<RemoteVersionInfo> versions;
    // Optional extra metadata per versionId for strict constraint / duplicate mod ID validation:
    QHash<QString, QString> loaderVersionRequirementByVersionId; // e.g., ">=0.16.0" or "[47.2,)"
    QHash<QString, QString> declaredModIdByVersionId;            // e.g., "fabric-api"
    QHash<QString, QVector<NormalizedDependencyEdge>> extraEdgesByVersionId; // e.g., version-range constraints
};

struct DependencyCandidateCatalog {
    // Keyed by makeProviderProjectKey(providerId, projectId)
    QHash<QString, DependencyCatalogEntry> entries;

    void insert(const RemoteProjectSummary& project, const QVector<RemoteVersionInfo>& versions) {
        DependencyCatalogEntry e;
        e.project = project;
        e.versions = versions;
        entries.insert(makeProviderProjectKey(project.providerId, project.projectId), std::move(e));
    }

    const DependencyCatalogEntry* find(ProviderId provider, const QString& projectId) const {
        const auto it = entries.constFind(makeProviderProjectKey(provider, projectId));
        return it == entries.constEnd() ? nullptr : &it.value();
    }

    const DependencyCatalogEntry* findByKey(const QString& key) const {
        const auto it = entries.constFind(key);
        return it == entries.constEnd() ? nullptr : &it.value();
    }
};

// ================= Solver Request & Plan Output (§7, §8, §10) =================

struct RequestedInstallTarget {
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString preferredVersionId;     // Empty = pick best compatible release
    ContentType contentType = ContentType::Mod;
    QString worldFolder;            // Required only for DataPack
    bool isUpdate = false;          // True when updating an existing installed item
    QString existingRelativePath;   // Populated when updating an existing installed item
    bool preserveDisabledState = false;
};

struct DependencyResolutionRequest {
    GameProfile profile;
    ProfileContentSnapshot installedSnapshot;
    QVector<ContentPinRecord> pins;
    QVector<RequestedInstallTarget> targets;
    QSet<QString> selectedOptionalKeys;     // "provider:projectId" explicitly opted-in by user
    QSet<QString> allowEnableDisabledKeys;  // "provider:projectId" user confirmed enabling
    QSet<QString> allowOverridePinKeys;     // "provider:projectId" user explicitly allowed changing pin
    // Optional extra version-range constraints & requiring mod display names keyed by "provider:projectId"
    // (populated when resolving missing dependencies of already-installed mods)
    QHash<QString, QStringList> extraRequiredRangesByKey;
    QHash<QString, QStringList> extraRequiredByKey;
    QSet<QString> dependencyOnlyTargetKeys;
    ReleaseChannelMask defaultAllowedChannels = ReleaseChannelFlag::Release;
    int maxDepth = 6;
    int maxNodes = 80;
    int maxBacktrackSteps = 2000;
};

enum class PlannedActionKind {
    InstallMain = 0,
    InstallRequiredDependency = 1,
    InstallOptionalDependency = 2,
    UpdateExisting = 3,
    EnableDisabledDependency = 4,
    AlreadySatisfied = 5
};

inline QString plannedActionKindName(PlannedActionKind k) {
    switch (k) {
        case PlannedActionKind::InstallMain:               return "Install Main";
        case PlannedActionKind::InstallRequiredDependency: return "New Required Dependency";
        case PlannedActionKind::InstallOptionalDependency: return "Optional Dependency";
        case PlannedActionKind::UpdateExisting:            return "Update Existing";
        case PlannedActionKind::EnableDisabledDependency:  return "Enable Disabled Dependency";
        case PlannedActionKind::AlreadySatisfied:          return "Already Satisfied";
    }
    return "Install";
}

struct PlannedContentAction {
    PlannedActionKind kind = PlannedActionKind::InstallMain;
    RemoteProjectSummary project;
    RemoteVersionInfo selectedVersion;
    RemoteVersionFile selectedFile;
    QString worldFolder;

    QString existingRelativePath;
    QString existingVersion;
    bool existingWasDisabled = false;
    bool preserveDisabledState = false;

    QStringList requiredBy;
    QString reason;
    bool compatibilityUnknown = false;
    QStringList warnings;

    QString projectKey() const { return makeProviderProjectKey(project.providerId, project.projectId); }
};

struct OptionalDependencyChoice {
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString displayName;
    QString iconUrl;
    QString proposedVersion;
    qint64 downloadSizeBytes = -1;
    bool alreadyInstalled = false;
    bool selected = false;
    bool compatibleAvailable = false;
    QStringList requestedBy;
    QString note;

    QString projectKey() const { return makeProviderProjectKey(providerId, projectId); }
};

enum class DependencyConflictKind {
    VersionRangeConflict = 0,
    ExactVersionConflict = 1,
    ExplicitIncompatibility = 2,
    MissingRequiredDependency = 3,
    NoCompatibleRelease = 4,
    PinnedDependencyConflict = 5,
    DuplicateModId = 6,
    DistributionRestricted = 7,
    UnsupportedLoader = 8,
    IncompatibleMcVersion = 9,
    IncompatibleLoaderVersion = 10,
    DisabledDependencyNeedsConfirmation = 11,
    ModpackDeferred = 12,
    SearchBudgetExceeded = 13
};

inline QString dependencyConflictKindName(DependencyConflictKind k) {
    switch (k) {
        case DependencyConflictKind::VersionRangeConflict:                return "Version Range Conflict";
        case DependencyConflictKind::ExactVersionConflict:                return "Exact Version Conflict";
        case DependencyConflictKind::ExplicitIncompatibility:             return "Explicit Incompatibility";
        case DependencyConflictKind::MissingRequiredDependency:           return "Missing Required Dependency";
        case DependencyConflictKind::NoCompatibleRelease:                 return "No Compatible Release";
        case DependencyConflictKind::PinnedDependencyConflict:            return "Pinned Version Conflict";
        case DependencyConflictKind::DuplicateModId:                      return "Duplicate Mod ID";
        case DependencyConflictKind::DistributionRestricted:              return "Distribution Restricted";
        case DependencyConflictKind::UnsupportedLoader:                   return "Unsupported Loader";
        case DependencyConflictKind::IncompatibleMcVersion:               return "Incompatible Minecraft Version";
        case DependencyConflictKind::IncompatibleLoaderVersion:           return "Incompatible Loader Version";
        case DependencyConflictKind::DisabledDependencyNeedsConfirmation: return "Disabled Dependency";
        case DependencyConflictKind::ModpackDeferred:                     return "Modpack Install Deferred (M3.2)";
        case DependencyConflictKind::SearchBudgetExceeded:                return "Resolution Budget Exceeded";
    }
    return "Conflict";
}

struct DependencyConflict {
    DependencyConflictKind kind = DependencyConflictKind::MissingRequiredDependency;
    bool blocking = true;
    QString projectKey;
    QString displayName;
    QString explanation;
    QStringList involvedItems;
    QString officialPageUrl;
};

struct DependencyResolutionResult {
    bool solved = false;
    bool hasBlockingConflicts = false;
    bool cancelled = false;

    QVector<PlannedContentAction> actions;               // Files to download/install/update/enable (topological order)
    QVector<PlannedContentAction> satisfiedDependencies; // Compatible already-installed deps reused without re-downloading
    QVector<OptionalDependencyChoice> optionalChoices;
    QVector<DependencyConflict> conflicts;
    QStringList unresolvedRelationships;
    QStringList warnings;

    qint64 estimatedDownloadBytes = 0;
    int visitedNodes = 0;
    int backtrackSteps = 0;
};

// Pure v0.5.2 §6 policy: determine whether an install plan requires an interactive confirmation dialog.
// Ordinary compatible installations (including automatic required dependencies) proceed immediately
// without a redundant confirmation dialog. Confirmation is retained ONLY when a genuine user decision
// is required (conflicts, replacing existing files, changing pinned versions, unverified/incompatible
// artifacts, external-only downloads, or enabling previously disabled dependencies).
inline bool requiresInstallConfirmation(const DependencyResolutionResult& result,
                                        bool replacingExistingItem = false,
                                        QString* reasonOut = nullptr) {
    if (replacingExistingItem) {
        if (reasonOut) *reasonOut = QStringLiteral("Replacing or reinstalling existing content requires confirmation.");
        return true;
    }
    if (!result.solved || result.hasBlockingConflicts || !result.conflicts.isEmpty()) {
        if (reasonOut) {
            *reasonOut = !result.conflicts.isEmpty()
                             ? result.conflicts.first().explanation
                             : QStringLiteral("Dependency resolution encountered a conflict or incompatible release.");
        }
        return true;
    }
    if (!result.unresolvedRelationships.isEmpty()) {
        if (reasonOut) *reasonOut = QStringLiteral("Some dependency relationships could not be verified automatically.");
        return true;
    }
    if (result.actions.isEmpty()) {
        if (reasonOut) *reasonOut = QStringLiteral("No downloadable action was resolved.");
        return true;
    }
    for (const auto& a : result.actions) {
        if (a.kind == PlannedActionKind::UpdateExisting) {
            if (reasonOut) *reasonOut = QStringLiteral("Replacing an existing installed file requires confirmation.");
            return true;
        }
        if (a.kind == PlannedActionKind::EnableDisabledDependency) {
            if (reasonOut) *reasonOut = QStringLiteral("Re-enabling a previously disabled dependency requires confirmation.");
            return true;
        }
        if (a.kind == PlannedActionKind::InstallOptionalDependency) {
            if (reasonOut) *reasonOut = QStringLiteral("Optional dependencies are never installed without explicit selection.");
            return true;
        }
        if (a.compatibilityUnknown) {
            if (reasonOut) *reasonOut = QStringLiteral("Artifact compatibility could not be verified automatically.");
            return true;
        }
        if (a.selectedFile.downloadUrl.trimmed().isEmpty()) {
            if (reasonOut) *reasonOut = QStringLiteral("Artifact does not offer a direct verified download URL.");
            return true;
        }
    }
    return false;
}

// ================= Removal / Disable Impact Analysis (§17) =================

struct DependentModWarning {
    QString dependentRelativePath;
    QString dependentDisplayName;
    QString dependentModId;
    QString declaredRequirement;
};

} // namespace hiko
