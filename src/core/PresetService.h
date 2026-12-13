#pragma once

#include "ContentBrowserManager.h"
#include "ContentUpdateService.h"
#include "DependencyResolver.h"
#include "PresetModels.h"
#include "ProfileRepository.h"

#include <QObject>
#include <QQueue>

namespace hiko {

// Widget-free persistent reusable Content Preset service & cross-version resolver (§16-§24).
// Stores presets in SQLite v6 (presets + preset_entries) and retained local files under <dataRoot>/presets/<id>/.
// Never turns presets into launchable Home profiles; always resolves each destination profile independently.
class PresetService : public QObject {
    Q_OBJECT
public:
    PresetService(Database* db,
                  const DataPaths* paths,
                  ProfileRepository* profileRepo,
                  InstalledContentService* contentService,
                  ContentUpdateService* updateService,
                  ContentBrowserManager* browserManager,
                  QObject* parent = nullptr);

    void reloadFromDb();
    const QVector<ContentPreset>& presets() const { return m_presets; }
    const ContentPreset* findPreset(const QString& presetId) const;

    // CRUD (persisted in SQLite v6 + managed preset storage)
    QString createPreset(const ContentPreset& input, QString* errorOut = nullptr);
    bool updatePreset(const ContentPreset& updated, QString* errorOut = nullptr);
    bool renamePreset(const QString& presetId, const QString& newName, QString* errorOut = nullptr);
    QString duplicatePreset(const QString& sourcePresetId, const QString& newName = QString(), QString* errorOut = nullptr);
    bool deletePreset(const QString& presetId, QString* errorOut = nullptr);

    // Create preset from an existing profile or from selected installed items (§17-§18).
    // Never includes worlds, player data, or credentials; copies local files into managed preset storage.
    QString createPresetFromProfile(const QString& profileId,
                                    const QString& presetName,
                                    bool includeConfigs = false,
                                    QString* errorOut = nullptr);
    QString createPresetFromSelectedItems(const QString& profileId,
                                          const QStringList& selectedRelativePaths,
                                          const QString& presetName,
                                          QString* errorOut = nullptr);

    // Copy a local file or config into managed preset storage (<dataRoot>/presets/<presetId>/files/)
    QString storeManagedFileForPreset(const QString& presetId,
                                      const QString& sourceAbsPath,
                                      const QString& desiredRelName,
                                      QString* errorOut = nullptr) const;

    // Export & Import versioned hikoLauncher Preset format (.hikopreset.zip) (§24)
    bool exportPreset(const QString& presetId, const QString& destZipPath, QString* errorOut = nullptr) const;
    PresetImportResult importPreset(const QString& archivePath);

    // Detect opaque Modrinth/CurseForge project IDs stored as displayName and look up cached human-readable titles (§4)
    static bool looksLikeOpaqueProjectId(const QString& displayName, const QString& projectId);
    static QString cachedProjectTitle(const ProviderCache* cache, ProviderId providerId, const QString& projectId);

    // Pure deterministic evaluation of a Preset against a target profile using a pre-fetched candidate catalog
    // (used both by live async resolution and deterministic automated tests!)
    static PresetProfilePlan evaluatePresetForProfile(const ContentPreset& preset,
                                                      const GameProfile& profile,
                                                      const ProfileContentSnapshot& installedSnapshot,
                                                      const QVector<ContentPinRecord>& profilePins,
                                                      const DependencyCandidateCatalog& catalog,
                                                      const DataPaths* paths,
                                                      const QSet<QString>& excludedEntryIds = {},
                                                      const QSet<QString>& selectedOptionalDepKeys = {},
                                                      bool allowConfigOverwrite = false,
                                                      ReleaseChannelMask globalDefaultChannels = ReleaseChannelFlag::Release,
                                                      const QHash<QString, QString>& cachedTitlesByKey = {});

    // Build a DependencyResolutionRequest for all provider-backed entries of a preset targeting a specific profile.
    static DependencyResolutionRequest buildDependencyRequest(const ContentPreset& preset,
                                                              const GameProfile& profile,
                                                              const ProfileContentSnapshot& installedSnapshot,
                                                              const QVector<ContentPinRecord>& profilePins,
                                                              const QSet<QString>& excludedEntryIds = {},
                                                              const QSet<QString>& selectedOptionalDepKeys = {},
                                                              ReleaseChannelMask globalDefaultChannels = ReleaseChannelFlag::Release);

    // Apply local/config portion of a resolved PresetProfilePlan safely (after ContentTransactionService commits remote items,
    // or standalone for local-only presets). Never overwrites existing configs unless allowOverwrite == true; never touches worlds!
    bool applyStagedPresetExtras(const PresetProfilePlan& plan,
                                 bool allowConfigOverwrite,
                                 int* configsAppliedOut = nullptr,
                                 int* localFilesAppliedOut = nullptr,
                                 QString* errorOut = nullptr) const;

signals:
    void presetsChanged();
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    bool savePresetRowAndEntries(const ContentPreset& preset, QString* errorOut);
    static bool isSafePresetConfigPath(const QString& relPath, QString* normOut = nullptr);

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    InstalledContentService* m_contentService = nullptr;
    ContentUpdateService* m_updateService = nullptr;
    ContentBrowserManager* m_browser = nullptr;
    QVector<ContentPreset> m_presets;
};

// Asynchronous multi-profile Preset resolution coordinator (§19-§23).
// Independently resolves the preset for each selected target profile via DependencyResolutionCoordinator.
class PresetApplicationCoordinator : public QObject {
    Q_OBJECT
public:
    explicit PresetApplicationCoordinator(PresetService* presetService,
                                          ProfileRepository* profileRepo,
                                          InstalledContentService* contentService,
                                          ContentUpdateService* updateService,
                                          ContentBrowserManager* browserManager,
                                          const DataPaths* paths,
                                          QObject* parent = nullptr);

    quint64 resolveForProfiles(const ContentPreset& preset,
                               const QStringList& profileIds,
                               const QSet<QString>& excludedEntryIds = {},
                               const QSet<QString>& selectedOptionalDepKeys = {},
                               bool allowConfigOverwrite = false);
    void cancel();
    bool isRunning() const { return m_running; }
    quint64 generation() const { return m_generation; }

signals:
    void resolutionProgress(const QString& statusText);
    void profilePlanReady(const PresetProfilePlan& plan);
    void allPlansFinished(const QVector<PresetProfilePlan>& plans);
    void allPlansFinishedWithGeneration(quint64 generation, const QVector<PresetProfilePlan>& plans);

private slots:
    void onCurrentProfileDepResolved(const DependencyResolutionResult& depRes);

private:
    void startNextProfile();
    void absorbCachedAndCatalogTitles(const DependencyCandidateCatalog* catalog);

    PresetService* m_presetService = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    InstalledContentService* m_contentService = nullptr;
    ContentUpdateService* m_updateService = nullptr;
    ContentBrowserManager* m_browser = nullptr;
    const DataPaths* m_paths = nullptr;
    DependencyResolutionCoordinator* m_depCoord = nullptr;

    bool m_running = false;
    quint64 m_generation = 0;
    ContentPreset m_preset;
    QSet<QString> m_excludedEntryIds;
    QSet<QString> m_selectedOptDepKeys;
    bool m_allowConfigOverwrite = false;

    QStringList m_queue;
    QString m_currentProfileId;
    QVector<PresetProfilePlan> m_completedPlans;
    QHash<QString, QString> m_resolvedTitlesByKey;
};

} // namespace hiko
