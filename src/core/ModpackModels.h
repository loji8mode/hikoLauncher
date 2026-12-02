#pragma once

#include "ContentProviderModels.h"
#include "Models.h"

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

enum class ModpackFormat {
    Unknown = 0,
    ModrinthMrpack = 1,
    CurseForgeZip = 2,
    HikoProfile = 3,
    UnsupportedPrismMultiMC = 4,
    UnsupportedFTB = 5,
    UnsupportedATLauncher = 6,
    UnsupportedTechnic = 7,
    UnsupportedPackwiz = 8
};

inline QString modpackFormatKey(ModpackFormat fmt) {
    switch (fmt) {
        case ModpackFormat::ModrinthMrpack:         return "modrinth_mrpack";
        case ModpackFormat::CurseForgeZip:          return "curseforge_zip";
        case ModpackFormat::HikoProfile:            return "hiko_profile";
        case ModpackFormat::UnsupportedPrismMultiMC:return "prism_multimc";
        case ModpackFormat::UnsupportedFTB:         return "ftb";
        case ModpackFormat::UnsupportedATLauncher:  return "atlauncher";
        case ModpackFormat::UnsupportedTechnic:     return "technic";
        case ModpackFormat::UnsupportedPackwiz:     return "packwiz";
        case ModpackFormat::Unknown:                return "unknown";
    }
    return "unknown";
}

inline QString modpackFormatDisplayName(ModpackFormat fmt) {
    switch (fmt) {
        case ModpackFormat::ModrinthMrpack:         return "Modrinth Modpack (.mrpack)";
        case ModpackFormat::CurseForgeZip:          return "CurseForge Modpack (.zip)";
        case ModpackFormat::HikoProfile:            return "hikoLauncher Profile (.hikoprofile.zip)";
        case ModpackFormat::UnsupportedPrismMultiMC:return "Prism Launcher / MultiMC Instance (Unsupported)";
        case ModpackFormat::UnsupportedFTB:         return "FTB Modpack (Unsupported)";
        case ModpackFormat::UnsupportedATLauncher:  return "ATLauncher Instance (Unsupported)";
        case ModpackFormat::UnsupportedTechnic:     return "Technic Modpack (Unsupported)";
        case ModpackFormat::UnsupportedPackwiz:     return "packwiz Modpack (Unsupported)";
        case ModpackFormat::Unknown:                return "Unknown / Unsupported Archive";
    }
    return "Unknown";
}

inline bool isModpackFormatSupported(ModpackFormat fmt) {
    return fmt == ModpackFormat::ModrinthMrpack
           || fmt == ModpackFormat::CurseForgeZip
           || fmt == ModpackFormat::HikoProfile;
}

enum class ModpackEnvRequirement {
    Required = 0,
    Optional = 1,
    Unsupported = 2
};

struct ModpackFileEntry {
    QString relativePath;              // Target path inside profile gameDir (e.g., "mods/sodium.jar")
    QString displayName;
    QStringList downloadUrls;          // Validated https:// URLs
    QString sha1;
    QString sha512;
    qint64 fileSizeBytes = -1;         // -1 when unknown
    ModpackEnvRequirement clientEnv = ModpackEnvRequirement::Required;
    ModpackEnvRequirement serverEnv = ModpackEnvRequirement::Required;

    // Provider-specific attribution / resolution fields
    ProviderId providerId = ProviderId::Modrinth;
    bool hasProviderIdentity = false;
    QString projectId;
    QString versionId;
    QString fileId;
    QString sourceUrl;

    // CurseForge / external restriction state
    bool needsMetadataResolution = false; // True for CurseForge manifest entries before API lookup
    bool allowsDirectDownload = true;
    QString officialPageUrl;
    QString restrictionReason;

    // Optional manual user-supplied local file (validated on install)
    QString localManualPath;

    // Whether file already lives inside the archive (for HikoProfile embedded files)
    bool embeddedInArchive = false;
    QString archiveEntryPath;

    bool isExcludedForClient() const { return clientEnv == ModpackEnvRequirement::Unsupported; }
    bool isOptionalForClient() const { return clientEnv == ModpackEnvRequirement::Optional; }
};

struct ModpackOverrideEntry {
    QString archiveEntryPath;          // Raw normalized path inside ZIP
    QString targetRelativePath;        // Relative path inside profile gameDir
    bool isClientSpecific = false;     // true for client-overrides/ (applied AFTER overrides/)
    qint64 uncompressedBytes = 0;
};

struct ModpackManifest {
    bool valid = false;
    ModpackFormat format = ModpackFormat::Unknown;
    int formatVersion = 0;

    QString archivePath;               // Local path to inspected archive
    QString name;
    QString description;
    QString version;
    QString author;

    // Optional embedded icon / cover inside archive (HikoProfile) or remote URLs (Browse)
    QString iconArchiveEntry;
    QString coverArchiveEntry;
    QString iconKey;
    QString coverKey;
    QString remoteIconUrl;
    QString remoteCoverUrl;

    // Provider provenance (when installed from Browse or recorded in HikoProfile)
    ProviderId providerId = ProviderId::LocalFiles;
    bool hasProviderIdentity = false;
    QString projectId;
    QString releaseId;
    QString sourceUrl;

    // Minecraft & Loader requirements (never invented when missing!)
    QString mcVersion;
    LoaderType loader = LoaderType::Vanilla;
    QString loaderVersion;
    QString rawLoaderIdentifier;       // Preserved when unsupported (e.g., "quilt-loader 0.26.0")
    int recommendedJavaMajor = 21;
    int recommendedRamMb = 0;

    QVector<ModpackFileEntry> files;           // Client-applicable files (Required + Optional)
    int excludedServerOnlyFileCount = 0;       // Server-only files excluded from client install
    QVector<ModpackOverrideEntry> overrides;   // Ordered: general overrides first, then client-overrides
    int excludedServerOverrideCount = 0;       // server-overrides/ entries excluded from client install

    bool hasWorldsIncluded = false;            // True for HikoProfile exports containing worlds
    QStringList includedWorldFolders;

    QString rawManifestJson;
    QString manifestSha256;

    QStringList warnings;
    QString errorMessage;

    int requiredFileCount() const {
        int c = 0;
        for (const auto& f : files) {
            if (!f.isExcludedForClient() && !f.isOptionalForClient()) ++c;
        }
        return c;
    }

    int optionalFileCount() const {
        int c = 0;
        for (const auto& f : files) {
            if (!f.isExcludedForClient() && f.isOptionalForClient()) ++c;
        }
        return c;
    }

    bool hasUnknownFileSizes() const {
        for (const auto& f : files) {
            if (!f.isExcludedForClient() && !f.embeddedInArchive && f.fileSizeBytes < 0) return true;
        }
        return false;
    }

    qint64 knownDownloadBytes(const QSet<QString>& selectedOptionalPaths = {}) const {
        qint64 total = 0;
        for (const auto& f : files) {
            if (f.isExcludedForClient() || f.embeddedInArchive) continue;
            if (f.isOptionalForClient() && !selectedOptionalPaths.contains(f.relativePath)) continue;
            if (f.fileSizeBytes > 0) total += f.fileSizeBytes;
        }
        return total;
    }

    qint64 totalOverrideBytes() const {
        qint64 total = 0;
        for (const auto& o : overrides) {
            if (o.uncompressedBytes > 0) total += o.uncompressedBytes;
        }
        return total;
    }
};

struct ModpackInstallOptions {
    QString profileName;
    QSet<QString> selectedOptionalRelativePaths;
    QHash<QString, QString> manualFileOverridesByRelPath; // relPath -> local downloaded file path (for CurseForge restricted files)
    bool selectNewProfileOnHome = false;                  // Default false to preserve current Home launch selection (§10)
    QString customIconLocalPath;
    QString customCoverLocalPath;
};

struct ModpackInstallResult {
    bool ok = false;
    bool cancelled = false;
    bool rolledBack = false;
    QString createdProfileId;
    QString profileName;
    int downloadedFilesCount = 0;
    int extractedOverridesCount = 0;
    int skippedOptionalCount = 0;
    qint64 downloadedBytes = 0;
    qint64 elapsedMs = 0;
    QStringList notes;
    QString errorMessage;
};

struct ModpackRecoveryReport {
    QString journalId;
    QString stagedProfileId;
    QString previousPhase;
    bool cleanedStaging = false;
    bool removedIncompleteProfile = false;
    QString message;
};

struct ModpackProvenanceRecord {
    QString profileId;
    ModpackFormat format = ModpackFormat::Unknown;
    QString providerId;
    QString projectId;
    QString releaseId;
    QString versionName;
    QString manifestSha256;
    QString manifestJson;
    QStringList managedRelativePaths;
    QString installedAt;

    bool isValid() const { return !profileId.isEmpty() && format != ModpackFormat::Unknown; }
};

enum class ProfileExportFormat {
    HikoProfileNative = 0,
    ModrinthMrpack = 1
};

struct ProfileExportOptions {
    ProfileExportFormat format = ProfileExportFormat::HikoProfileNative;
    QString destinationPath;
    QString packName;
    QString packVersion = "1.0.0";
    QString summary;

    bool includeMods = true;
    bool includeResourcePacks = true;
    bool includeShaderPacks = true;
    bool includeDataPacks = true;
    bool includeConfigs = true;
    bool includeIconAndCover = true;
    bool includeWorlds = false;             // Explicitly optional & excluded by default (§14)
    QStringList selectedWorldFolders;       // Empty = all worlds when includeWorlds is true

    // For Modrinth .mrpack export: whether to include non-Modrinth/local files inside overrides/
    // (false = strictly reference-only and warn/refuse unattributed required files honestly)
    bool includeUnattributedInOverrides = false;
};

struct ProfileExportResult {
    bool ok = false;
    QString outputPath;
    int manifestReferencedCount = 0;
    int embeddedFilesCount = 0;
    int skippedUnexportableCount = 0;
    QStringList warnings;
    QStringList skippedItems;
    QString errorMessage;
};

} // namespace hiko
