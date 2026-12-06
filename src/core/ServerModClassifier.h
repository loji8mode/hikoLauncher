#pragma once

#include "ContentBrowserManager.h"
#include "Models.h"
#include "ServerModels.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

// Evidence-based server environment classification outcomes (Milestone 4.1A, §4).
enum class ServerModClassification {
    ConfirmedClientOnly = 0,
    ConfirmedServerOnly = 1,
    ClientAndServerCompatible = 2,
    ServerCompatibleClientOptional = 3,
    EmbeddedDependency = 4,
    UnknownEnvironment = 5,
    Incompatible = 6,
    Conflicting = 7
};

inline QString serverModClassificationName(ServerModClassification c) {
    switch (c) {
        case ServerModClassification::ConfirmedClientOnly:            return "Client-Only";
        case ServerModClassification::ConfirmedServerOnly:            return "Server-Only";
        case ServerModClassification::ClientAndServerCompatible:      return "Client & Server";
        case ServerModClassification::ServerCompatibleClientOptional: return "Server (Client Optional)";
        case ServerModClassification::EmbeddedDependency:             return "Embedded Dependency";
        case ServerModClassification::UnknownEnvironment:             return "Unknown Environment";
        case ServerModClassification::Incompatible:                   return "Incompatible";
        case ServerModClassification::Conflicting:                    return "Conflicting";
    }
    return "Unknown Environment";
}

inline bool isServerCompatibleClassification(ServerModClassification c) {
    return c == ServerModClassification::ConfirmedServerOnly
           || c == ServerModClassification::ClientAndServerCompatible
           || c == ServerModClassification::ServerCompatibleClientOptional
           || c == ServerModClassification::EmbeddedDependency;
}

enum class ClassificationConfidence {
    Low = 0,
    Medium = 1,
    High = 2
};

inline QString classificationConfidenceName(ClassificationConfidence c) {
    switch (c) {
        case ClassificationConfidence::Low:    return "Low";
        case ClassificationConfidence::Medium: return "Medium";
        case ClassificationConfidence::High:   return "High";
    }
    return "Low";
}

enum class ModEvidenceStrength {
    Advisory = 0,      // Weak or non-definitive hint (e.g. displayTest, single entrypoint)
    Corroborating = 1, // Supports an authoritative claim
    Authoritative = 2  // Explicit loader restriction or verified provider environment
};

struct ModClassificationEvidence {
    QString source;  // e.g. "fabric.mod.json", "mods.toml", "modrinth_project", "modrinth_version", "local_compat"
    QString claim;   // Short tag, e.g. "environment=client", "server_side=unsupported"
    ModEvidenceStrength strength = ModEvidenceStrength::Advisory;
    QString detail;  // Human-readable explanation shown in tooltips/reason column
};

// Verified provider metadata bound strictly by exact artifact hash or existing verified attribution (§7).
struct ModProviderEnvInfo {
    bool hasProjectMetadata = false;
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString projectName;
    QString clientSideRaw;         // "required", "optional", "unsupported", "unknown", ""
    QString serverSideRaw;         // "required", "optional", "unsupported", "unknown", ""
    QStringList supportedLoaders;
    QStringList supportedMcVersions;
    bool fromCache = false;

    bool hasReleaseMetadata = false;
    QString versionId;
    QString versionNumber;
    QStringList releaseLoaders;
    QStringList releaseMcVersions;
    QVector<RemoteDependency> releaseDependencies;
};

struct ServerTargetSpec {
    QString mcVersion;
    LoaderType loader = LoaderType::Fabric;
    QString loaderVersion;
};

struct ClassifiedModResult {
    InstalledContentItem item;
    ModProviderEnvInfo providerInfo;

    ServerModClassification classification = ServerModClassification::UnknownEnvironment;
    ClassificationConfidence confidence = ClassificationConfidence::Low;
    bool hasConflictingEvidence = false;
    bool recommendedInclude = false; // Default selection policy (§9)
    QString summaryReason;
    QVector<ModClassificationEvidence> evidence;

    // Optional conflict/incompatibility details populated during whole-set classification
    QStringList conflictingWithModIds;
    QStringList embeddedInDisplayNames;
};

struct ProfileClassificationReport {
    ServerTargetSpec target;
    QVector<ClassifiedModResult> results;
    int networkRequestsMade = 0;
    bool usedProviderCache = false;
    bool offlineMode = false;
    qint64 analysisDurationMs = 0;
    QStringList notices;

    int countByClassification(ServerModClassification c) const {
        int n = 0;
        for (const auto& r : results) if (r.classification == c) ++n;
        return n;
    }
    int recommendedIncludeCount() const {
        int n = 0;
        for (const auto& r : results) if (r.recommendedInclude) ++n;
        return n;
    }
    int excludedClientOnlyCount() const { return countByClassification(ServerModClassification::ConfirmedClientOnly); }
    int unknownCount() const { return countByClassification(ServerModClassification::UnknownEnvironment); }
    int conflictOrIncompatibleCount() const {
        return countByClassification(ServerModClassification::Conflicting)
               + countByClassification(ServerModClassification::Incompatible);
    }
};

// Pure, deterministic, evidence-based mod environment classifier inside hiko_core (zero Qt6::Widgets).
// Never relies on hardcoded popular-mod lists and never executes mod bytecode (§§4-8).
class ServerModClassifier {
public:
    // Classify a single mod given its local JAR metadata, optional verified provider metadata, and target server.
    static ClassifiedModResult classifyMod(const InstalledContentItem& item,
                                           const ServerTargetSpec& target,
                                           const ModProviderEnvInfo& providerInfo = ModProviderEnvInfo{},
                                           bool isEmbeddedEntry = false);

    // Classify an entire mod list, additionally detecting duplicate mod IDs, breaks/conflicts, and embedded providers.
    static ProfileClassificationReport classifyModSet(
        const QVector<InstalledContentItem>& mods,
        const ServerTargetSpec& target,
        const QHash<QString, ModProviderEnvInfo>& providerByRelPath = {});
};

// Asynchronous batched enrichment + classification coordinator (§7, §21).
// Uses Modrinth SHA-512 batch hash lookup (<=100/req) + batch project lookup (<=100/req) + ProviderCache.
// Supports cancellation, progress reporting, and zero-network offline/warm cached analysis.
class ServerModClassificationCoordinator : public QObject {
    Q_OBJECT
public:
    explicit ServerModClassificationCoordinator(ContentBrowserManager* browserManager,
                                                QObject* parent = nullptr);

    void startClassification(const QVector<InstalledContentItem>& mods,
                             const ServerTargetSpec& target,
                             bool offlineMode,
                             bool bypassCache = false);
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void progressUpdated(int percent, const QString& statusText);
    void classificationFinished(const ProfileClassificationReport& report);

private:
    void finishWithProviderData();

    ContentBrowserManager* m_browser = nullptr;
    bool m_running = false;
    bool m_cancelled = false;
    bool m_offlineMode = false;
    bool m_bypassCache = false;
    qint64 m_startedMs = 0;

    ServerTargetSpec m_target;
    QVector<InstalledContentItem> m_mods;
    QHash<QString, QString> m_sha512ByRelPath; // relativePath -> sha512
    QHash<QString, RemoteVersionInfo> m_versionsBySha512;
    QHash<QString, RemoteProjectSummary> m_projectsById;
    int m_networkRequests = 0;
    bool m_usedCache = false;
    QStringList m_notices;
};

} // namespace hiko
