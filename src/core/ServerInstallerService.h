#pragma once

#include "DataPaths.h"
#include "DownloadManager.h"
#include "NetworkRetryPolicy.h"
#include "JavaRuntimeService.h"
#include "LoaderMetadataService.h"
#include "MinecraftMetadata.h"
#include "MinecraftVersionService.h"
#include "ServerModels.h"
#include "ServerRepository.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QProcess>

namespace hiko {

// Real official dedicated server installer for Vanilla, Fabric, Forge, and NeoForge
// (Milestone 4.0B, §§12-13, §24).
// Reuses MinecraftVersionService, LoaderMetadataService, JavaRuntimeService, DownloadManager,
// and ProcessSignalGuard without duplicating proven infrastructure.
class ServerInstallerService : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kDefaultFabricInstallerVersion = "1.1.2";

    explicit ServerInstallerService(const DataPaths* paths,
                                    ServerRepository* serverRepo,
                                    MinecraftVersionService* versionService,
                                    LoaderMetadataService* loaderMeta,
                                    JavaRuntimeService* javaService,
                                    const GlobalSettings* settings,
                                    QObject* parent = nullptr);
    ~ServerInstallerService() override;

    bool isInstalling() const { return m_busy; }
    QString installingServerId() const { return m_activeServerId; }

    bool startInstall(const QString& serverId,
                      bool offlineMode,
                      QString* immediateError = nullptr);
    void cancelInstall();

    // Pure deterministic helpers (unit-tested directly)
    static QString fabricServerLauncherUrl(const QString& mcVersion,
                                           const QString& loaderVersion,
                                           const QString& installerVersion = QString::fromLatin1(kDefaultFabricInstallerVersion));
    // Locate generated Forge/NeoForge unix_args.txt relative to serverRuntimeDir.
    static QString findLoaderUnixArgsRelativePath(const QString& serverRuntimeDir,
                                                  LoaderType loader,
                                                  const QString& mcVersion,
                                                  const QString& loaderVersion);
    static bool verifyServerInstallationOnDisk(const DedicatedServerRecord& server,
                                               QString* detailOut = nullptr);

signals:
    void installProgress(const ServerInstallProgress& progress);
    void installFinished(const ServerInstallResult& result);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    void stepFetchMojangVersionJson();
    void stepInstallVanilla();
    void stepInstallFabric();
    void stepInstallForgeOrNeoForge();
    void runForgeNeoForgeServerInstaller(const QString& installerJarPath);
    void finalizeSuccess(const QString& summary);
    void finalizeFailure(const QString& errorMsg, bool cancelled = false);
    void writeInstallJournal(const QString& phase);
    void removeInstallJournal();
    void cleanupPartialInstallArtifacts();
    void emitProgress(int percent, const QString& phaseText, const QString& detail = QString());

    const DataPaths* m_paths = nullptr;
    ServerRepository* m_repo = nullptr;
    MinecraftVersionService* m_versions = nullptr;
    LoaderMetadataService* m_loaderMeta = nullptr;
    JavaRuntimeService* m_javaService = nullptr;
    const GlobalSettings* m_settings = nullptr;

    QNetworkAccessManager m_nam;
    QPointer<RetryingHttpGet> m_metaGet;
    DownloadManager m_downloader;
    QPointer<QProcess> m_installerProc;

    bool m_busy = false;
    bool m_offlineMode = false;
    bool m_cancelled = false;
    QString m_activeServerId;
    DedicatedServerRecord m_activeServer;
    VersionPackageMetadata m_activeVersionMeta;
    QStringList m_createdPartialFiles;
    QString m_installerTail;
};

} // namespace hiko
