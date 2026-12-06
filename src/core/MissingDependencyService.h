#pragma once

#include "ContentBrowserManager.h"
#include "DependencyModels.h"
#include "DependencyResolver.h"
#include "Models.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

namespace hiko {

enum class MissingDepStatus {
    Missing = 0,             // No installed mod provides this required modId
    DisabledInstalled = 1,   // Compatible installed mod provides this modId but is disabled (.jar.disabled)
    IncompatibleVersion = 2  // Installed mod provides this modId, but its version does not satisfy declared range(s)
};

struct MissingDependencyRequirement {
    QString depModId;               // Lowercased canonical modId
    QString originalDepModId;       // Display casing as declared
    MissingDepStatus status = MissingDepStatus::Missing;
    QStringList requiredRanges;     // All non-empty version ranges declared by requiring mods
    QStringList requiredByDisplayNames;
    QStringList requiredByRelPaths;

    // Populated when DisabledInstalled or IncompatibleVersion
    QString existingRelativePath;
    QString existingDisplayName;
    QString existingVersion;
    bool existingWasDisabled = false;
    QString existingProviderId;
    QString existingProjectId;
    bool existingPinned = false;
    QString existingPinVersion;

    // Optional authoritative identity resolved from provider metadata or canonical library registry
    bool hasResolvedIdentity = false;
    ProviderId resolvedProviderId = ProviderId::Modrinth;
    QString resolvedProjectId;
    QString resolvedExactVersionId;
    QString identitySource; // "provider_version_metadata", "installed_attribution", "canonical_library"
};

struct MissingDependencyAnalysis {
    QString profileId;
    QString singleModRelativePath; // Empty = entire profile (all enabled mods)
    QVector<MissingDependencyRequirement> requirements;
    int enabledModsScanned = 0;
    int alreadySatisfiedDepCount = 0;

    int missingCount() const {
        int n = 0;
        for (const auto& r : requirements) {
            if (r.status == MissingDepStatus::Missing || r.status == MissingDepStatus::IncompatibleVersion) ++n;
        }
        return n;
    }
    int disabledCount() const {
        int n = 0;
        for (const auto& r : requirements) {
            if (r.status == MissingDepStatus::DisabledInstalled) ++n;
        }
        return n;
    }
    bool hasAnyIssues() const { return !requirements.isEmpty(); }
};

struct UnresolvedMissingDependency {
    QString depModId;
    QStringList requiredRanges;
    QStringList requiredByMods;
    QString reason;
};

struct DisabledLocalEnableAction {
    QString depModId;
    QString relativePath;
    QString displayName;
    QString version;
    QStringList requiredByMods;
    QStringList requiredRanges;
    bool selected = true; // User explicitly confirms before executing
};

struct MissingDependencyPlan {
    bool completed = false;
    bool cancelled = false;
    bool nothingMissing = false;
    bool offlineLimited = false;

    MissingDependencyAnalysis analysis;
    DependencyResolutionResult solverResult;               // Unified DependencyResolver::solve() result for remote installs/updates + transitive deps
    QVector<DisabledLocalEnableAction> localEnableActions; // Compatible disabled local mods that can be enabled without downloading
    QVector<UnresolvedMissingDependency> unresolved;       // Dependencies that could NOT be confidently identified
    QStringList warnings;

    bool hasExecutableActions() const {
        if (!solverResult.actions.isEmpty()) return true;
        for (const auto& e : localEnableActions) {
            if (e.selected) return true;
        }
        return false;
    }
};

// Pure deterministic missing-dependency analyzer & builder inside hiko_core (zero Qt6::Widgets).
// Reuses ContentMetadataParser version matching & DependencyResolver::solve() — never implements
// a competing dependency solver and never guesses projects by fuzzy display-name search.
class MissingDependencyService {
public:
    // Built-in loader/runtime identifiers that must NEVER be downloaded as ordinary mods.
    static bool isBuiltInOrPlatformModId(const QString& depModId, LoaderType loader);

    // Pure deterministic scan of enabled installed mods (or one specific mod) for unsatisfied required deps.
    static MissingDependencyAnalysis analyzeProfileMissingDependencies(
        const GameProfile& profile,
        const ProfileContentSnapshot& snapshot,
        const QVector<ContentPinRecord>& pins = {},
        const QString& singleModRelativePath = QString());

    // Audited canonical Modrinth projectId lookup for standard Minecraft library mod IDs (zero fuzzy search).
    static QString canonicalLibraryModrinthProjectId(const QString& depModId, LoaderType loader);

    // Build a standard DependencyResolutionRequest from a MissingDependencyAnalysis with resolved identities
    // so the existing DependencyResolver::solve() handles all version constraints, transitive deps, pins & conflicts.
    static DependencyResolutionRequest buildResolutionRequest(
        const GameProfile& profile,
        const ProfileContentSnapshot& snapshot,
        const QVector<ContentPinRecord>& pins,
        const MissingDependencyAnalysis& analysis,
        const QSet<QString>& selectedOptionalKeys,
        const QSet<QString>& allowEnableDisabledKeys,
        const QSet<QString>& allowOverridePinKeys,
        ReleaseChannelMask defaultAllowedChannels,
        QVector<DisabledLocalEnableAction>* localEnablesOut = nullptr,
        QVector<UnresolvedMissingDependency>* unresolvedOut = nullptr);
};

// Asynchronous missing-dependency resolution coordinator using ContentBrowserManager + DependencyResolutionCoordinator.
// Pipeline:
//  1. Local analysis (skips built-ins, embedded JARs, provided aliases, already satisfied, optional deps)
//  2. Hash identification for unattributed requiring mods (Modrinth SHA-512 / CurseForge Murmur2 when configured)
//  3. Authoritative provider dependency graph fetch for requiring mods' installed versions
//  4. Canonical library registry lookup for remaining standard libraries
//  5. Honest unresolved reporting for any remaining unidentified mod IDs
//  6. Unified recursive transitive solve via existing DependencyResolutionCoordinator & DependencyResolver::solve()
class MissingDependencyCoordinator : public QObject {
    Q_OBJECT
public:
    explicit MissingDependencyCoordinator(ContentBrowserManager* browserManager,
                                          InstalledContentService* contentService,
                                          QObject* parent = nullptr);

    void startResolution(const GameProfile& profile,
                         const ProfileContentSnapshot& snapshot,
                         const QVector<ContentPinRecord>& pins,
                         const QString& singleModRelativePath,
                         const QSet<QString>& selectedOptionalKeys,
                         const QSet<QString>& allowEnableDisabledKeys,
                         const QSet<QString>& allowOverridePinKeys,
                         ReleaseChannelMask defaultAllowedChannels,
                         bool offlineMode);
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void progressMessage(const QString& statusText);
    void resolutionFinished(const MissingDependencyPlan& plan);

private slots:
    void onAttributionUpdated(const QString& profileId, int matchedCount);
    void onRequiringVersionsFinished(ProviderId pid,
                                     const QString& projectId,
                                     const QVector<RemoteVersionInfo>& versions,
                                     bool fromCache,
                                     bool cacheExpired,
                                     const QString& errorMessage);
    void onDepProjectDetailsFinished(ProviderId pid,
                                     const QString& projectId,
                                     const RemoteProjectDetails& details,
                                     const QString& errorMessage);
    void onSolverFinished(const DependencyResolutionResult& result);

private:
    void advanceToRequiringVersionFetches();
    void checkRequiringFetchesDone();
    void checkDepDetailsDoneAndSolve();
    void finishImmediately();

    ContentBrowserManager* m_browser = nullptr;
    InstalledContentService* m_contentService = nullptr;
    DependencyResolutionCoordinator* m_solverCoord = nullptr;

    bool m_running = false;
    bool m_offlineMode = false;
    bool m_waitingForAttribution = false;
    QTimer m_attribTimeout;

    GameProfile m_profile;
    ProfileContentSnapshot m_snapshot;
    QVector<ContentPinRecord> m_pins;
    QString m_singleModRelPath;
    QSet<QString> m_selectedOptionalKeys;
    QSet<QString> m_allowEnableDisabledKeys;
    QSet<QString> m_allowOverridePinKeys;
    ReleaseChannelMask m_defaultAllowedChannels = ReleaseChannelFlag::Release;

    MissingDependencyAnalysis m_analysis;

    // Step 3: Requiring mod version fetches -> authoritative required dependency edges
    struct RequiringModFetch {
        QString relPath;
        QString displayName;
        ProviderId providerId = ProviderId::Modrinth;
        QString projectId;
        QString versionId;
    };
    QHash<QString, RequiringModFetch> m_pendingRequiringFetches; // "provider:projectId" -> fetch info

    struct AuthoritativeDepEdge {
        ProviderId providerId = ProviderId::Modrinth;
        QString projectId;
        QString exactVersionId;
        QString requiringModRelPath;
        QString requiringModDisplayName;
    };
    QVector<AuthoritativeDepEdge> m_authDepEdges;
    QSet<QString> m_pendingDepDetails; // "provider:projectId"
    QHash<QString, RemoteProjectSummary> m_depProjectSummaries;

    QVector<DisabledLocalEnableAction> m_localEnables;
    QVector<UnresolvedMissingDependency> m_unresolved;
};

} // namespace hiko
