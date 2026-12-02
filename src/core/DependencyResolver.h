#pragma once

#include "ContentBrowserManager.h"
#include "DependencyModels.h"

#include <QObject>
#include <QSet>

namespace hiko {

// Pure deterministic dependency graph & backtracking solver inside hiko_core (zero Qt6::Widgets).
// Never mutates profile MC version or loader, never matches dependencies solely by display name,
// handles transitive chains, diamond graphs, cycles, version ranges, exact version pins,
// explicit incompatibilities, disabled deps, embedded deps, and pinned versions cleanly.
class DependencyResolver {
public:
    // Pure deterministic solve against a supplied DependencyCandidateCatalog snapshot.
    static DependencyResolutionResult solve(const DependencyResolutionRequest& request,
                                            const DependencyCandidateCatalog& catalog);

    // Evaluate whether an actual version string satisfies a SemVer (Fabric) or Maven (Forge/NeoForge) constraint.
    static bool satisfiesVersionConstraint(const QString& actualVersion,
                                           const QString& constraintExpr,
                                           LoaderType loaderHint = LoaderType::Fabric);

    // Check whether a single RemoteVersionInfo is compatible with the profile's immutable MC/loader configuration.
    static bool isVersionCompatibleWithProfile(const DependencyCatalogEntry* entry,
                                               const RemoteVersionInfo& version,
                                               const GameProfile& profile,
                                               ContentType contentType,
                                               ReleaseChannelMask allowedChannels,
                                               bool* compatibilityUnknownOut = nullptr,
                                               DependencyConflictKind* rejectKindOut = nullptr,
                                               QString* rejectReasonOut = nullptr);

    // Normalize upstream provider dependencies + any extra edges for a specific version.
    static QVector<NormalizedDependencyEdge> normalizedEdgesForVersion(const DependencyCatalogEntry* entry,
                                                                       const RemoteVersionInfo& version);

    // Removal / disable impact check (§17): identify installed enabled mods declaring a required dependency on target.
    static QVector<DependentModWarning> findDependentInstalledMods(const ProfileContentSnapshot& snapshot,
                                                                   const QString& targetRelativePath);
};

// Asynchronous dependency metadata collector + solver coordinator using ContentBrowserManager.
// Fetches required and optional dependency details & compatible versions via ProviderCache/IContentProvider
// in bounded BFS waves, supports cancellation and offline cache fallback, and runs DependencyResolver::solve().
class DependencyResolutionCoordinator : public QObject {
    Q_OBJECT
public:
    explicit DependencyResolutionCoordinator(ContentBrowserManager* browserManager,
                                             QObject* parent = nullptr);

    // Start asynchronous graph fetch + deterministic solve. Cancels any prior in-flight resolution.
    void startResolution(const DependencyResolutionRequest& request);
    void cancel();
    bool isRunning() const { return m_running; }
    const DependencyCandidateCatalog& catalog() const { return m_catalog; }

signals:
    void progressMessage(const QString& statusText);
    void resolutionFinished(const DependencyResolutionResult& result);

private slots:
    void onProjectDetailsFinished(ProviderId providerId,
                                  const QString& projectId,
                                  const RemoteProjectDetails& details,
                                  const QString& errorMessage);
    void onVersionsFinished(ProviderId providerId,
                            const QString& projectId,
                            const QVector<RemoteVersionInfo>& versions,
                            bool fromCache,
                            bool cacheExpired,
                            const QString& errorMessage);

private:
    void enqueueNode(ProviderId providerId, const QString& projectId, int depth);
    void pumpFetches();
    void checkDoneAndSolve();

    ContentBrowserManager* m_browser = nullptr;
    bool m_running = false;
    quint64 m_runId = 0;

    DependencyResolutionRequest m_request;
    DependencyCandidateCatalog m_catalog;

    struct PendingNode {
        ProviderId providerId = ProviderId::Modrinth;
        QString projectId;
        int depth = 0;
    };
    QVector<PendingNode> m_queue;
    QSet<QString> m_discoveredKeys;
    QHash<QString, int> m_nodeDepth;
    QSet<QString> m_pendingDetails;
    QSet<QString> m_pendingVersions;
    QSet<QString> m_fetchedVersions;
    QHash<QString, RemoteProjectSummary> m_summaries;
    QHash<QString, QVector<RemoteVersionInfo>> m_versionsByKey;
};

} // namespace hiko
