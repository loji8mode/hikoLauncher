#pragma once

#include "ContentProviderModels.h"
#include "DependencyModels.h"
#include "Models.h"

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

enum class PresetVersionPolicy {
    CompatibleVersions = 0, // Default: resolve newest compatible release for target profile's MC + loader
    ExactVersion = 1,       // Strict: require exact preferredVersionId (never silently substitute)
    Mixed = 2               // Preset-level indicator when entries mix Compatible & Exact policies
};

inline QString presetVersionPolicyName(PresetVersionPolicy p) {
    switch (p) {
        case PresetVersionPolicy::CompatibleVersions: return "Compatible Versions";
        case PresetVersionPolicy::ExactVersion:       return "Exact Version";
        case PresetVersionPolicy::Mixed:              return "Mixed Policy";
    }
    return "Compatible Versions";
}

struct PresetEntry {
    QString id;
    int sortOrder = 0;
    ContentType contentType = ContentType::Mod;
    QString displayName;

    // Reliable provider identity (optional — may be empty for local-only entries)
    ProviderId providerId = ProviderId::LocalFiles;
    bool hasProviderIdentity = false;
    QString projectId;
    QString preferredVersionId;
    QString preferredVersionNumber;

    // File fingerprint / local managed artifact inside <dataRoot>/presets/<presetId>/
    QString fileName;
    QString sha1;
    QString sha512;
    QString managedLocalPath; // Relative to DataPaths::rootDir() (e.g., "presets/<pid>/files/foo.jar")

    PresetVersionPolicy versionPolicy = PresetVersionPolicy::CompatibleVersions;
    bool required = true;
    ReleaseChannelMask allowedChannels = ReleaseChannelFlag::None; // None = inherit preset/global default

    // Optional configuration file entry (never worlds/saves/credentials!)
    bool isConfigFile = false;
    QString configRelativePath; // Relative inside gameDir (e.g., "config/sodium-options.json")

    QString projectKey() const {
        return hasProviderIdentity ? makeProviderProjectKey(providerId, projectId) : QString();
    }
};

struct ContentPreset {
    QString id;
    QString name;
    QString description;
    QString iconKey = "sakura";

    // Optional explicit restrictions (empty / -1 = unrestricted cross-version & cross-loader!)
    QString restrictedMcVersion;
    int restrictedLoader = -1; // -1 = Any loader, otherwise static_cast<int>(LoaderType)

    PresetVersionPolicy defaultPolicy = PresetVersionPolicy::CompatibleVersions;
    ReleaseChannelMask defaultChannels = ReleaseChannelFlag::Release;

    QString createdAt;
    QString updatedAt;

    QVector<PresetEntry> entries;

    int modCount() const {
        int c = 0;
        for (const auto& e : entries) if (!e.isConfigFile && e.contentType == ContentType::Mod) ++c;
        return c;
    }
    int packCount() const {
        int c = 0;
        for (const auto& e : entries) {
            if (!e.isConfigFile && (e.contentType == ContentType::ResourcePack
                                    || e.contentType == ContentType::ShaderPack
                                    || e.contentType == ContentType::DataPack)) ++c;
        }
        return c;
    }
    int configCount() const {
        int c = 0;
        for (const auto& e : entries) if (e.isConfigFile) ++c;
        return c;
    }
};

enum class PresetItemPlanStatus {
    NewCompatible = 0,
    AlreadyInstalled = 1,
    RequiresUpdate = 2,
    UnavailableForTarget = 3,
    PinnedConflict = 4,
    IncompatibleTarget = 5,
    UnknownSource = 6,
    LocalManagedFile = 7,
    ConfigNew = 8,
    ConfigConflict = 9,
    ExcludedByUser = 10
};

inline QString presetItemPlanStatusName(PresetItemPlanStatus s) {
    switch (s) {
        case PresetItemPlanStatus::NewCompatible:        return "New Compatible";
        case PresetItemPlanStatus::AlreadyInstalled:     return "Already Installed";
        case PresetItemPlanStatus::RequiresUpdate:       return "Update Existing";
        case PresetItemPlanStatus::UnavailableForTarget: return "Unavailable";
        case PresetItemPlanStatus::PinnedConflict:       return "Pinned Conflict";
        case PresetItemPlanStatus::IncompatibleTarget:   return "Incompatible";
        case PresetItemPlanStatus::UnknownSource:        return "Unknown Source";
        case PresetItemPlanStatus::LocalManagedFile:     return "Local Preset File";
        case PresetItemPlanStatus::ConfigNew:            return "New Config";
        case PresetItemPlanStatus::ConfigConflict:       return "Config Exists";
        case PresetItemPlanStatus::ExcludedByUser:       return "Excluded";
    }
    return "Unknown";
}

struct PresetResolvedItem {
    PresetEntry entry;
    PresetItemPlanStatus status = PresetItemPlanStatus::UnknownSource;
    QString proposedVersion;
    qint64 estimatedBytes = -1;
    QString explanation;
    bool included = true;
    bool blocksApplication = false;
};

struct PresetConfigPlan {
    QString entryId;
    QString configRelativePath;
    QString managedSourceAbsPath;
    bool targetAlreadyExists = false;
    bool allowOverwrite = false;
    qint64 fileSizeBytes = 0;
};

struct PresetProfilePlan {
    QString profileId;
    QString profileName;
    QString mcVersion;
    LoaderType loader = LoaderType::Vanilla;

    bool resolved = false;
    bool hasBlockingIssues = false;
    QStringList blockingReasons;
    QStringList warnings;

    QVector<PresetResolvedItem> items;
    DependencyResolutionResult dependencyResult;
    QVector<PresetConfigPlan> configPlans;
    QVector<PresetEntry> localFileCopies; // Managed local files to copy into destination mods/packs

    qint64 estimatedDownloadBytes = 0;
};

struct PresetImportResult {
    bool ok = false;
    ContentPreset preset;
    QStringList missingLocalFiles;
    QStringList warnings;
    QString errorMessage;
};

struct PresetApplyResult {
    bool ok = false;
    bool cancelled = false;
    bool rolledBack = false;
    QString profileId;
    QString profileName;
    int installedCount = 0;
    int updatedCount = 0;
    int skippedOptionalCount = 0;
    int configsAppliedCount = 0;
    QStringList notes;
    QString errorMessage;
};

} // namespace hiko
