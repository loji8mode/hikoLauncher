#pragma once

#include "ContentBrowserManager.h"
#include "DependencyModels.h"
#include "MissingDependencyService.h"
#include "ServerModClassifier.h"
#include "ServerModels.h"
#include "ServerProcessManager.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

// ================= Proposed Action & Dependency Status per Mod (§§9-13) =================

enum class ServerModPlannedAction {
    CopyFromClient = 0,
    ExcludeClientOnly = 1,
    ExcludeDisabled = 2,
    ExcludeIncompatible = 3,
    ExcludeConflict = 4,
    ReviewUnknown = 5,
    ManualInclude = 6,
    ManualExclude = 7
};

inline QString serverModPlannedActionName(ServerModPlannedAction a) {
    switch (a) {
        case ServerModPlannedAction::CopyFromClient:      return "Copy to Server";
        case ServerModPlannedAction::ExcludeClientOnly:   return "Exclude (Client-Only)";
        case ServerModPlannedAction::ExcludeDisabled:     return "Exclude (Disabled)";
        case ServerModPlannedAction::ExcludeIncompatible: return "Exclude (Incompatible)";
        case ServerModPlannedAction::ExcludeConflict:     return "Exclude (Conflict)";
        case ServerModPlannedAction::ReviewUnknown:       return "Review (Excluded)";
        case ServerModPlannedAction::ManualInclude:       return "Include (Manual Override)";
        case ServerModPlannedAction::ManualExclude:       return "Exclude (Manual Override)";
    }
    return "Review";
}

enum class ServerModDepStatus {
    Satisfied = 0,
    NotApplicableExcluded = 1,
    MissingRequiredDeps = 2,
    DisabledDepAvailable = 3,
    BlockedByClientOnlyDep = 4,
    ConflictBlocked = 5
};

inline QString serverModDepStatusName(ServerModDepStatus s) {
    switch (s) {
        case ServerModDepStatus::Satisfied:              return "Satisfied";
        case ServerModDepStatus::NotApplicableExcluded:  return "—";
        case ServerModDepStatus::MissingRequiredDeps:    return "Missing Deps";
        case ServerModDepStatus::DisabledDepAvailable:   return "Disabled Dep";
        case ServerModDepStatus::BlockedByClientOnlyDep: return "Client-Only Dep!";
        case ServerModDepStatus::ConflictBlocked:        return "Conflict";
    }
    return "—";
}

struct ServerModPlanEntry {
    ClassifiedModResult classified;
    ServerModPlannedAction action = ServerModPlannedAction::ReviewUnknown;
    bool included = false;
    bool manualOverride = false;
    QString overrideWarning;
    ServerModDepStatus depStatus = ServerModDepStatus::NotApplicableExcluded;
    QString depDetail;
    QStringList missingDepModIds;
};

struct ServerPlannedFileCopy {
    QString relativePath;     // "mods/..." or "config/..."
    QString sourceAbsolute;
    QString displayName;
    qint64 sizeBytes = 0;
    bool isConfig = false;
    bool enableDisabledJar = false; // If copying a .jar.disabled mod and enabling it on the server
};

struct ServerInstallPlan {
    ServerTargetSpec target;
    QString sourceProfileId;
    QString sourceProfileName;
    QString sourceProfileGameDir;

    QVector<ServerModPlanEntry> entries;
    QVector<ServerPlannedFileCopy> filesToCopy;
    QVector<PlannedContentAction> modsToDownload;       // Resolved via DependencyResolver
    QVector<DisabledLocalEnableAction> disabledToEnable;
    QVector<UnresolvedMissingDependency> unresolvedDependencies;
    QStringList excludedClientOnlyNames;
    QStringList manualOverrideWarnings;
    QStringList blockingConflicts;
    QStringList warnings;

    qint64 estimatedCopyBytes = 0;
    qint64 estimatedDownloadBytes = 0;
    qint64 estimatedTotalStorageBytes = 0;

    int includedModCount() const {
        int n = 0;
        for (const auto& e : entries) if (e.included) ++n;
        return n;
    }
    int excludedModCount() const { return entries.size() - includedModCount(); }
    int clientOnlyCount() const {
        int n = 0;
        for (const auto& e : entries) if (e.classified.classification == ServerModClassification::ConfirmedClientOnly) ++n;
        return n;
    }
    int unknownCount() const {
        int n = 0;
        for (const auto& e : entries) if (e.classified.classification == ServerModClassification::UnknownEnvironment) ++n;
        return n;
    }
    int missingDepEntryCount() const {
        int n = 0;
        for (const auto& e : entries) {
            if (e.depStatus == ServerModDepStatus::MissingRequiredDeps
                || e.depStatus == ServerModDepStatus::DisabledDepAvailable
                || e.depStatus == ServerModDepStatus::BlockedByClientOnlyDep) ++n;
        }
        return n;
    }
    bool hasBlockingIssues() const { return !blockingConflicts.isEmpty(); }
};

// ================= Existing Dedicated Server Audit & Repair Plan (§14) =================

enum class ServerRepairActionKind {
    DisableClientOnlyMod = 0,
    RemoveDuplicateMod = 1,
    EnableDisabledDependency = 2,
    DownloadMissingDependency = 3
};

struct ServerRepairAction {
    ServerRepairActionKind kind = ServerRepairActionKind::DisableClientOnlyMod;
    QString relativePath;
    QString displayName;
    QString reason;
    bool selectedByDefault = true;
    PlannedContentAction downloadAction; // Populated for DownloadMissingDependency
};

struct ExistingServerAuditReport {
    QString serverId;
    QString serverName;
    ProfileClassificationReport classificationReport;
    MissingDependencyAnalysis missingDepAnalysis;
    QVector<ServerRepairAction> proposedRepairs;
    QVector<UnresolvedMissingDependency> unresolvedDeps;
    QStringList issuesSummary;
    bool serverLockedRunning = false;

    int clientOnlyOnServerCount() const { return classificationReport.excludedClientOnlyCount(); }
    int incompatibleOrConflictCount() const { return classificationReport.conflictOrIncompatibleCount(); }
    int unknownEnvCount() const { return classificationReport.unknownCount(); }
    int missingDepsCount() const { return missingDepAnalysis.missingCount(); }
    int disabledDepsCount() const { return missingDepAnalysis.disabledCount(); }
    bool isHealthy() const {
        return clientOnlyOnServerCount() == 0 && incompatibleOrConflictCount() == 0
               && missingDepsCount() == 0 && disabledDepsCount() == 0;
    }
};

// ================= Advisory Client-to-Server Connection Compatibility (§15) =================

enum class ClientServerModRelation {
    CommonMatching = 0,
    CommonVersionDifference = 1,
    ClientOnlyOnClientOk = 2,
    ServerOnlyOnServerOk = 3,
    MissingOnClient = 4,
    MissingOnServer = 5,
    UnknownNetworkCompatibility = 6
};

inline QString clientServerModRelationName(ClientServerModRelation r) {
    switch (r) {
        case ClientServerModRelation::CommonMatching:              return "Matching Common Mod";
        case ClientServerModRelation::CommonVersionDifference:     return "Version Difference";
        case ClientServerModRelation::ClientOnlyOnClientOk:        return "Client-Only (OK on client only)";
        case ClientServerModRelation::ServerOnlyOnServerOk:        return "Server-Side / Client-Optional (OK)";
        case ClientServerModRelation::MissingOnClient:             return "Missing on Client";
        case ClientServerModRelation::MissingOnServer:             return "Missing on Server";
        case ClientServerModRelation::UnknownNetworkCompatibility: return "Unknown Network Compatibility";
    }
    return "Unknown";
}

struct ClientServerModComparison {
    QString modId;
    QString displayName;
    QString clientVersion;
    QString serverVersion;
    ClientServerModRelation relation = ClientServerModRelation::UnknownNetworkCompatibility;
    QString detail;
};

struct ClientServerCompatReport {
    QString clientProfileId;
    QString clientProfileName;
    QString serverId;
    QString serverName;
    bool mcVersionMatches = false;
    bool loaderMatches = false;
    QString overallSummary;
    QString advisoryDisclaimer;
    QVector<ClientServerModComparison> comparisons;
    QStringList warnings;
};

// ================= Dedicated Server Startup Failure Diagnostics (§16) =================

enum class ServerFailureCategory {
    Unknown = 0,
    MissingDependency = 1,
    DuplicateModId = 2,
    UnsupportedMcOrLoaderVersion = 3,
    ClientOnlyClassOnServer = 4,
    MixinFailure = 5,
    JavaVersionMismatch = 6,
    InsufficientMemory = 7,
    InvalidConfiguration = 8,
    PortConflict = 9
};

inline QString serverFailureCategoryName(ServerFailureCategory c) {
    switch (c) {
        case ServerFailureCategory::Unknown:                      return "Server Startup Failure";
        case ServerFailureCategory::MissingDependency:            return "Missing Required Dependency";
        case ServerFailureCategory::DuplicateModId:               return "Duplicate Mod ID";
        case ServerFailureCategory::UnsupportedMcOrLoaderVersion: return "Unsupported Minecraft / Loader Version";
        case ServerFailureCategory::ClientOnlyClassOnServer:      return "Client-Only Mod Loaded on Server";
        case ServerFailureCategory::MixinFailure:                 return "Mixin Application Failure";
        case ServerFailureCategory::JavaVersionMismatch:          return "Java Version Incompatibility";
        case ServerFailureCategory::InsufficientMemory:           return "Insufficient Memory (OutOfMemoryError)";
        case ServerFailureCategory::InvalidConfiguration:         return "Invalid Server Configuration";
        case ServerFailureCategory::PortConflict:                 return "Network Port Conflict";
    }
    return "Server Startup Failure";
}

struct ServerStartupDiagnostic {
    bool detected = false;
    ServerFailureCategory category = ServerFailureCategory::Unknown;
    QString title;
    QString explanation;
    QStringList implicatedModIds;
    QStringList matchingLogLines;
    QString suggestedActionLabel; // e.g. "Analyze Server Compatibility", "Open Java & Memory", "Open Configuration"
    int suggestedTabIndex = -1;   // LocalServersPage tab index (1=Config, 2=Java, 4=Mods)
};

// ================= Transactional Server Content Execution Result (§18) =================

struct ServerTransactionResult {
    bool ok = false;
    bool cancelled = false;
    bool rolledBack = false;
    int copiedFiles = 0;
    int downloadedFiles = 0;
    int enabledMods = 0;
    int disabledMods = 0;
    int removedMods = 0;
    QString summary;
    QString errorMessage;
};

// Widget-free core service for server dependency planning, installation planning,
// existing-server compatibility audits, client-server diagnostics, startup log diagnostics,
// and journaled transactional server content execution (Milestone 4.1B, §§9-18).
class ServerCompatibilityService : public QObject {
    Q_OBJECT
public:
    explicit ServerCompatibilityService(const DataPaths* paths,
                                        ContentBrowserManager* browserManager,
                                        InstalledContentService* contentService,
                                        ServerProcessManager* processManager,
                                        QObject* parent = nullptr);

    // 1. Build a deterministic, environment-aware ServerInstallPlan from classification results + user overrides (§§9-13).
    static ServerInstallPlan buildServerInstallPlan(
        const ProfileClassificationReport& classification,
        const QString& sourceProfileId,
        const QString& sourceProfileName,
        const QString& sourceProfileGameDir,
        const QHash<QString, bool>& manualIncludeOverrides,
        const QStringList& selectedConfigRelPaths,
        const QVector<ContentPinRecord>& pins = {},
        const MissingDependencyPlan* resolvedDeps = nullptr);

    // Select safe default config files associated with included mods (never options.txt/client-only/credentials, §17).
    static QStringList recommendConfigFilesForIncludedMods(
        const QString& sourceProfileGameDir,
        const QVector<ServerModPlanEntry>& entries);

    // 2. Analyze an already-existing dedicated server for compatibility problems & build a proposed repair plan (§14).
    static ExistingServerAuditReport analyzeExistingServer(
        const DedicatedServerRecord& server,
        const ProfileClassificationReport& serverClassification,
        bool isServerLockedRunning,
        const MissingDependencyPlan* resolvedDeps = nullptr);

    // 3. Advisory diagnostic comparing client profile vs dedicated server mods (§15).
    static ClientServerCompatReport analyzeClientServerCompatibility(
        const GameProfile& clientProfile,
        const ProfileClassificationReport& clientClassification,
        const DedicatedServerRecord& server,
        const ProfileClassificationReport& serverClassification);

    // 4. Deterministic startup failure log analyzer (§16).
    static ServerStartupDiagnostic analyzeStartupFailure(
        const DedicatedServerRecord& server,
        const QVector<ServerConsoleLine>& consoleLines,
        const QVector<InstalledContentItem>& installedServerMods = {});

    // 5. Journaled transactional execution of a confirmed ServerInstallPlan (§18).
    // Verifies running-server lock, disk space, SHA-512/SHA-1 + ZIP/JAR integrity, and rolls back completely on failure.
    ServerTransactionResult executeServerInstallPlanSync(
        const DedicatedServerRecord& targetServer,
        const ServerInstallPlan& plan,
        bool offlineMode,
        const std::function<bool()>& isCancelled = {});

    // 6. Journaled transactional execution of confirmed ExistingServerAuditReport repair actions (§14, §18).
    ServerTransactionResult executeServerRepairPlanSync(
        const DedicatedServerRecord& targetServer,
        const QVector<ServerRepairAction>& confirmedActions,
        bool offlineMode,
        const std::function<bool()>& isCancelled = {});

    // 7. Startup crash recovery for interrupted server content journals (§18).
    static int recoverInterruptedServerTransactions(const DataPaths& paths, QStringList* messagesOut = nullptr);

private:
    const DataPaths* m_paths = nullptr;
    ContentBrowserManager* m_browser = nullptr;
    InstalledContentService* m_contentService = nullptr;
    ServerProcessManager* m_processManager = nullptr;
};

} // namespace hiko
