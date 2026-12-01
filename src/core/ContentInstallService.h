#pragma once

#include "ContentProviderModels.h"
#include "DataPaths.h"
#include "Database.h"
#include "DownloadManager.h"
#include "InstalledContentService.h"
#include "ProfileRepository.h"

#include <QObject>

namespace hiko {

// Real online content installation pipeline (§17 & §18) reusing DownloadManager,
// InstalledContentService, and ContentMetadataParser.
// Supports Mods, Resource Packs, Shader Packs, and World-Specific Data Packs.
// Never silently overwrites existing files, never modifies running profiles,
// never pretends an .mrpack download installs a modpack (deferred to Milestone 3.2),
// and always cleans up staging files on failure or cancellation.
class ContentInstallService : public QObject {
    Q_OBJECT
public:
    ContentInstallService(Database* db,
                          const DataPaths* paths,
                          ProfileRepository* profileRepo,
                          InstalledContentService* contentService,
                          QObject* parent = nullptr);

    bool isInstalling() const { return m_active; }

    // Inspect destination compatibility, filename collisions, and declared dependencies BEFORE downloading.
    ContentInstallPreview buildInstallPreview(const QString& profileId,
                                              const RemoteProjectSummary& project,
                                              const RemoteVersionInfo& version,
                                              const QString& worldFolder = QString(),
                                              const RemoteVersionFile* explicitFile = nullptr) const;

    // Start async download -> checksum validation -> local metadata inspection -> atomic publish -> SQLite attribution.
    bool startInstall(const ContentInstallPreview& preview,
                      bool replaceExisting = false,
                      bool offlineMode = false,
                      const QList<QPair<QByteArray, QByteArray>>& extraHeaders = {},
                      QString* immediateErrorOut = nullptr);

    void cancelInstall();

    // Persist verified provider attribution for an already-installed file (used by both install & hash identification).
    bool recordProviderAttribution(const QString& profileId,
                                   LocalContentType type,
                                   const QString& relativePath,
                                   ProviderId providerId,
                                   const QString& projectId,
                                   const QString& versionId,
                                   const QString& sourceUrl,
                                   const QString& sha1 = QString(),
                                   const QString& sha512 = QString());

signals:
    void installProgress(const QString& label, const DownloadBatchProgress& progress);
    void installFinished(const ContentInstallResult& result);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    void finalizeStagedDownload(const DownloadBatchResult& dlRes);

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    InstalledContentService* m_contentService = nullptr;
    DownloadManager m_downloader;

    bool m_active = false;
    ContentInstallPreview m_activePreview;
    bool m_activeReplaceExisting = false;
    QString m_activeStagePath;
};

} // namespace hiko
