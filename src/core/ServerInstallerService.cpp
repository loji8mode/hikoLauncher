#include "ServerInstallerService.h"

#include "ContentArchiveReader.h"
#include "LaunchConfig.h"
#include "ProcessSignalGuard.h"
#include "ServerConfigService.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>

namespace hiko {

static constexpr qint64 kMinFreeBytesForServerInstall = 256LL * 1024 * 1024; // 256 MiB headroom

ServerInstallerService::ServerInstallerService(const DataPaths* paths,
                                               ServerRepository* serverRepo,
                                               MinecraftVersionService* versionService,
                                               LoaderMetadataService* loaderMeta,
                                               JavaRuntimeService* javaService,
                                               const GlobalSettings* settings,
                                               QObject* parent)
    : QObject(parent),
      m_paths(paths),
      m_repo(serverRepo),
      m_versions(versionService),
      m_loaderMeta(loaderMeta),
      m_javaService(javaService),
      m_settings(settings),
      m_downloader(this) {
    connect(&m_downloader, &DownloadManager::progressUpdated, this, [this](const DownloadBatchProgress& p) {
        if (!m_busy) return;
        const int pct = p.totalBytes > 0
                            ? qBound(10, 10 + static_cast<int>((p.downloadedBytes * 65) / p.totalBytes), 75)
                            : 35;
        emitProgress(pct, "Downloading official server files...",
                     QString("%1 / %2 MB").arg(p.downloadedBytes / (1024.0 * 1024.0), 0, 'f', 1)
                         .arg(p.totalBytes > 0 ? QString::number(p.totalBytes / (1024.0 * 1024.0), 'f', 1) : QStringLiteral("?")));
    });
}

ServerInstallerService::~ServerInstallerService() {
    cancelInstall();
}

QString ServerInstallerService::fabricServerLauncherUrl(const QString& mcVersion,
                                                        const QString& loaderVersion,
                                                        const QString& installerVersion) {
    return QString("https://meta.fabricmc.net/v2/versions/loader/%1/%2/%3/server/jar")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(mcVersion)),
             QString::fromUtf8(QUrl::toPercentEncoding(loaderVersion)),
             QString::fromUtf8(QUrl::toPercentEncoding(installerVersion.isEmpty()
                                                           ? QString::fromLatin1(kDefaultFabricInstallerVersion)
                                                           : installerVersion)));
}

QString ServerInstallerService::findLoaderUnixArgsRelativePath(const QString& serverRuntimeDir,
                                                               LoaderType loader,
                                                               const QString& mcVersion,
                                                               const QString& loaderVersion) {
    const QDir root(serverRuntimeDir);
    if (!root.exists()) return {};

    // Check exact canonical locations first
    if (loader == LoaderType::Forge) {
        const QString exact1 = QString("libraries/net/minecraftforge/forge/%1-%2/unix_args.txt").arg(mcVersion, loaderVersion);
        if (QFileInfo::exists(root.filePath(exact1))) return exact1;
        const QString exact2 = QString("libraries/net/minecraftforge/forge/%1/unix_args.txt").arg(loaderVersion);
        if (QFileInfo::exists(root.filePath(exact2))) return exact2;
    } else if (loader == LoaderType::NeoForge) {
        const QString exact = QString("libraries/net/neoforged/neoforge/%1/unix_args.txt").arg(loaderVersion);
        if (QFileInfo::exists(root.filePath(exact))) return exact;
    }

    // Fallback scan inside libraries/net/(minecraftforge|neoforged)
    const QString subBase = (loader == LoaderType::Forge)
                                ? "libraries/net/minecraftforge/forge"
                                : "libraries/net/neoforged/neoforge";
    if (QDir(root.filePath(subBase)).exists()) {
        QDirIterator it(root.filePath(subBase), {"unix_args.txt"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString found = it.next();
            const QString rel = root.relativeFilePath(found);
            if (DataPaths::isSafeRelativePath(rel)) return rel;
        }
    }
    return {};
}

bool ServerInstallerService::verifyServerInstallationOnDisk(const DedicatedServerRecord& server,
                                                            QString* detailOut) {
    if (server.runtimeDir.isEmpty() || !QDir(server.runtimeDir).exists()) {
        if (detailOut) *detailOut = "Server directory does not exist.";
        return false;
    }
    if (server.loader == LoaderType::Vanilla) {
        const QString jar = server.runtimeDir + "/server.jar";
        QString zErr;
        if (!QFileInfo::exists(jar) || !ContentArchiveReader::isValidZipFile(jar, &zErr)) {
            if (detailOut) *detailOut = "Missing or invalid Vanilla server.jar (" + zErr + ").";
            return false;
        }
        return true;
    }
    if (server.loader == LoaderType::Fabric) {
        const QString fjar = server.runtimeDir + "/fabric-server-launch.jar";
        const QString vjar = server.runtimeDir + "/server.jar";
        QString zErr;
        if (!QFileInfo::exists(fjar) || !ContentArchiveReader::isValidZipFile(fjar, &zErr)) {
            if (detailOut) *detailOut = "Missing or invalid fabric-server-launch.jar (" + zErr + ").";
            return false;
        }
        if (!QFileInfo::exists(vjar) || !ContentArchiveReader::isValidZipFile(vjar, &zErr)) {
            if (detailOut) *detailOut = "Missing or invalid Vanilla server.jar required by Fabric (" + zErr + ").";
            return false;
        }
        return true;
    }
    if (server.loader == LoaderType::Forge || server.loader == LoaderType::NeoForge) {
        const QString unixArgs = findLoaderUnixArgsRelativePath(
            server.runtimeDir, server.loader, server.mcVersion, server.loaderVersion);
        if (unixArgs.isEmpty()) {
            if (detailOut) *detailOut = QString("Missing %1 server unix_args.txt — server installation is incomplete.")
                                            .arg(loaderName(server.loader));
            return false;
        }
        return true;
    }
    if (detailOut) *detailOut = "Unsupported server loader type.";
    return false;
}

bool ServerInstallerService::startInstall(const QString& serverId,
                                          bool offlineMode,
                                          QString* immediateError) {
    if (m_busy) {
        if (immediateError) *immediateError = "Another server installation is already in progress.";
        return false;
    }
    if (!m_repo || !m_paths || !m_versions || !m_loaderMeta || !m_javaService) {
        if (immediateError) *immediateError = "Server installer dependencies are not initialized.";
        return false;
    }
    const auto* rec = m_repo->findById(serverId);
    if (!rec) {
        if (immediateError) *immediateError = "Dedicated server not found.";
        return false;
    }
    if (rec->loader != LoaderType::Vanilla && rec->loaderVersion.trimmed().isEmpty()) {
        if (immediateError) *immediateError = QString("No %1 version selected for server '%2'.")
                                                  .arg(loaderName(rec->loader), rec->name);
        return false;
    }

    // Check available disk space before starting (§24)
    QDir().mkpath(rec->runtimeDir);
    const QStorageInfo storage(rec->runtimeDir);
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() < kMinFreeBytesForServerInstall) {
        if (immediateError) {
            *immediateError = QString("Insufficient free disk space in %1 (%2 MiB available, at least 256 MiB required).")
                                  .arg(rec->runtimeDir).arg(storage.bytesAvailable() / (1024 * 1024));
        }
        return false;
    }

    m_busy = true;
    m_offlineMode = offlineMode;
    m_cancelled = false;
    m_activeServerId = serverId;
    m_activeServer = *rec;
    m_activeVersionMeta = {};
    m_createdPartialFiles.clear();
    m_installerTail.clear();

    m_repo->setInstallState(serverId, ServerInstallState::Installing);
    writeInstallJournal("starting");
    emitProgress(2, QString("Preparing %1 %2 dedicated server...").arg(loaderName(rec->loader), rec->mcVersion));
    emit logMessage(LogSeverity::Info, "Servers",
                    QString("Starting %1 %2 dedicated server installation for '%3'...")
                        .arg(loaderName(rec->loader), rec->mcVersion, rec->name));

    // Ensure initial server.properties exists (never overwriting existing config!)
    ServerPropertiesConfig initCfg;
    initCfg.serverPort = rec->port;
    initCfg.serverIp = rec->bindAddress;
    initCfg.levelName = rec->worldName;
    ServerConfigService::ensureInitialProperties(rec->runtimeDir, initCfg, false);

    // If user explicitly accepted EULA during creation, persist eula.txt cleanly
    if (rec->eulaAccepted) {
        ServerConfigService::writeEulaFile(rec->runtimeDir, true);
    }

    // Dispatch asynchronously on next event-loop turn so callers always observe startInstall()
    // returning true before cached synchronous installFinished() signals can fire.
    const LoaderType loader = rec->loader;
    QTimer::singleShot(0, this, [this, loader]() {
        if (!m_busy || m_cancelled) return;
        if (loader == LoaderType::Forge || loader == LoaderType::NeoForge) {
            stepInstallForgeOrNeoForge();
        } else {
            stepFetchMojangVersionJson();
        }
    });
    return true;
}

void ServerInstallerService::cancelInstall() {
    if (!m_busy) return;
    m_cancelled = true;
    if (m_metaGet) {
        RetryingHttpGet* g = m_metaGet;
        m_metaGet = nullptr;
        g->cancel();
        g->deleteLater();
    }
    if (m_downloader.isRunning()) {
        m_downloader.cancel();
    }
    if (m_loaderMeta) {
        m_loaderMeta->cancelPendingOverlayRequest();
    }
    if (m_installerProc) {
        m_installerProc->terminate();
        if (!m_installerProc->waitForFinished(3000)) {
            m_installerProc->kill();
            m_installerProc->waitForFinished(1000);
        }
        m_installerProc->deleteLater();
        m_installerProc = nullptr;
    }
    finalizeFailure("Server installation cancelled by user.", true);
}

void ServerInstallerService::stepFetchMojangVersionJson() {
    const QString mcVer = m_activeServer.mcVersion;
    const QString jsonPath = m_paths->sharedVersionJsonPath(mcVer);

    auto handleJson = [this](const QByteArray& raw) {
        if (m_cancelled) return;
        QString pErr;
        if (!MinecraftMetadata::parseVersionPackageJson(raw, &m_activeVersionMeta, &pErr)) {
            finalizeFailure("Failed parsing official Mojang version metadata: " + pErr);
            return;
        }
        if (!m_activeVersionMeta.serverJar.hasRemoteDownload()) {
            finalizeFailure(QString("Minecraft %1 does not publish an official Mojang dedicated server JAR in its version metadata.").arg(m_activeServer.mcVersion));
            return;
        }
        if (m_activeServer.loader == LoaderType::Vanilla) {
            stepInstallVanilla();
        } else if (m_activeServer.loader == LoaderType::Fabric) {
            stepInstallFabric();
        }
    };

    if (QFileInfo::exists(jsonPath)) {
        QFile f(jsonPath);
        if (f.open(QIODevice::ReadOnly)) {
            handleJson(f.readAll());
            return;
        }
    }

    if (m_offlineMode) {
        finalizeFailure(QString("Offline mode is active and Minecraft %1 version metadata is not cached locally.").arg(mcVer));
        return;
    }

    const auto* entry = m_versions->findVersion(mcVer);
    if (!entry || entry->url.isEmpty()) {
        finalizeFailure(QString("Minecraft version '%1' was not found in the official Mojang version manifest.").arg(mcVer));
        return;
    }

    emitProgress(6, "Fetching official Mojang server metadata...");
    QNetworkRequest req{QUrl(entry->url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    if (m_metaGet) {
        m_metaGet->cancel();
        m_metaGet->deleteLater();
    }
    auto* getter = new RetryingHttpGet(&m_nam, this);
    m_metaGet = getter;
    connect(getter, &RetryingHttpGet::retryScheduled, this, [this](int, int, int, const QString& status) {
        if (m_cancelled) return;
        emitProgress(6, status);
        emit logMessage(LogSeverity::Warning, "ServerInstall", status);
    });
    connect(getter, &RetryingHttpGet::finished, this,
            [this, getter, jsonPath, handleJson](bool ok, const QByteArray& raw, int, QNetworkReply::NetworkError netErr, const QString& errStr) {
        if (m_metaGet == getter) m_metaGet = nullptr;
        getter->deleteLater();
        if (m_cancelled || netErr == QNetworkReply::OperationCanceledError) return;
        if (!ok) {
            finalizeFailure("Failed downloading official Mojang version metadata: " + errStr);
            return;
        }
        QDir().mkpath(QFileInfo(jsonPath).absolutePath());
        QSaveFile sf(jsonPath);
        if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            sf.write(raw);
            sf.commit();
        }
        handleJson(raw);
    });

    NetworkRetryConfig retryCfg;
    retryCfg.transferTimeoutMs = 25000;
    getter->start(req, QString("Minecraft %1 server metadata").arg(mcVer), retryCfg);
}

void ServerInstallerService::stepInstallVanilla() {
    const QString sharedServerJar = m_paths->sharedVersionServerJarPath(m_activeServer.mcVersion);
    const QString destServerJar = m_activeServer.runtimeDir + "/server.jar";

    auto finishCopy = [this, sharedServerJar, destServerJar]() {
        if (m_cancelled) return;
        emitProgress(85, "Verifying official Vanilla server.jar...");
        QString zErr;
        if (!ContentArchiveReader::isValidZipFile(sharedServerJar, &zErr)) {
            QFile::remove(sharedServerJar);
            finalizeFailure("Downloaded Vanilla server.jar failed ZIP integrity check: " + zErr);
            return;
        }
        QFile::remove(destServerJar);
        if (!QFile::copy(sharedServerJar, destServerJar)) {
            finalizeFailure("Failed copying verified server.jar into server directory.");
            return;
        }
        m_createdPartialFiles << destServerJar;
        finalizeSuccess(QString("Installed official Vanilla %1 dedicated server.").arg(m_activeServer.mcVersion));
    };

    // Reuse validated immutable shared server.jar if SHA-1 and size already match!
    if (QFileInfo::exists(sharedServerJar)) {
        const QFileInfo fi(sharedServerJar);
        const bool sizeOk = (m_activeVersionMeta.serverJar.size <= 0 || fi.size() == m_activeVersionMeta.serverJar.size);
        const bool shaOk = m_activeVersionMeta.serverJar.sha1.isEmpty()
                           || DownloadManager::computeFileSha1(sharedServerJar).compare(m_activeVersionMeta.serverJar.sha1, Qt::CaseInsensitive) == 0;
        if (sizeOk && shaOk) {
            finishCopy();
            return;
        }
    }

    if (m_offlineMode) {
        finalizeFailure(QString("Offline mode is active and Vanilla %1 server.jar is not cached locally.").arg(m_activeServer.mcVersion));
        return;
    }

    writeInstallJournal("downloading_vanilla_server");
    DownloadRequest req;
    req.label = QString("Minecraft %1 Dedicated Server JAR").arg(m_activeServer.mcVersion);
    req.url = m_activeVersionMeta.serverJar.url;
    req.destPath = sharedServerJar;
    req.expectedSha1 = m_activeVersionMeta.serverJar.sha1;
    req.expectedSize = m_activeVersionMeta.serverJar.size;

    disconnect(&m_downloader, &DownloadManager::batchFinished, this, nullptr);
    connect(&m_downloader, &DownloadManager::batchFinished, this, [this, finishCopy](const DownloadBatchResult& res) {
        if (m_cancelled) return;
        if (!res.ok) {
            finalizeFailure(res.errors.isEmpty()
                                ? QStringLiteral("Failed downloading official Vanilla server JAR.")
                                : res.errors.join("; "));
            return;
        }
        finishCopy();
    });
    m_downloader.startBatch({req}, m_offlineMode);
}

void ServerInstallerService::stepInstallFabric() {
    const QString sharedServerJar = m_paths->sharedVersionServerJarPath(m_activeServer.mcVersion);
    const QString destServerJar = m_activeServer.runtimeDir + "/server.jar";
    const QString destFabricJar = m_activeServer.runtimeDir + "/fabric-server-launch.jar";
    const QString fabricUrl = fabricServerLauncherUrl(m_activeServer.mcVersion, m_activeServer.loaderVersion);

    QVector<DownloadRequest> batch;

    // 1. Official Mojang server.jar (verified by SHA-1 + size)
    bool needVanilla = true;
    if (QFileInfo::exists(sharedServerJar)) {
        const QFileInfo fi(sharedServerJar);
        const bool sizeOk = (m_activeVersionMeta.serverJar.size <= 0 || fi.size() == m_activeVersionMeta.serverJar.size);
        const bool shaOk = m_activeVersionMeta.serverJar.sha1.isEmpty()
                           || DownloadManager::computeFileSha1(sharedServerJar).compare(m_activeVersionMeta.serverJar.sha1, Qt::CaseInsensitive) == 0;
        if (sizeOk && shaOk) needVanilla = false;
    }
    if (needVanilla) {
        DownloadRequest r;
        r.label = QString("Minecraft %1 Official Server JAR").arg(m_activeServer.mcVersion);
        r.url = m_activeVersionMeta.serverJar.url;
        r.destPath = sharedServerJar;
        r.expectedSha1 = m_activeVersionMeta.serverJar.sha1;
        r.expectedSize = m_activeVersionMeta.serverJar.size;
        batch.push_back(r);
    }

    // 2. Official Fabric Server Launcher JAR from meta.fabricmc.net
    const QString cachedFabricLauncher = m_paths->sharedLoaderInstallersDir(LoaderType::Fabric)
        + QString("/fabric-server-mc.%1-loader.%2-launcher.%3.jar")
              .arg(m_activeServer.mcVersion, m_activeServer.loaderVersion, QString::fromLatin1(kDefaultFabricInstallerVersion));
    if (!QFileInfo::exists(cachedFabricLauncher) || !ContentArchiveReader::isValidZipFile(cachedFabricLauncher)) {
        DownloadRequest r;
        r.label = QString("Fabric Server Launcher %1 (%2)").arg(m_activeServer.loaderVersion, m_activeServer.mcVersion);
        r.url = fabricUrl;
        r.destPath = cachedFabricLauncher;
        batch.push_back(r);
    }

    auto finalizeFabricCopy = [this, sharedServerJar, cachedFabricLauncher, destServerJar, destFabricJar]() {
        if (m_cancelled) return;
        emitProgress(85, "Verifying Fabric & Vanilla server archives...");
        QString zErr;
        if (!ContentArchiveReader::isValidZipFile(sharedServerJar, &zErr)) {
            finalizeFailure("Verified Vanilla server.jar failed ZIP check: " + zErr);
            return;
        }
        if (!ContentArchiveReader::isValidZipFile(cachedFabricLauncher, &zErr)) {
            QFile::remove(cachedFabricLauncher);
            finalizeFailure("Downloaded Fabric server launcher JAR failed ZIP check: " + zErr);
            return;
        }
        QFile::remove(destServerJar);
        QFile::remove(destFabricJar);
        if (!QFile::copy(sharedServerJar, destServerJar) || !QFile::copy(cachedFabricLauncher, destFabricJar)) {
            finalizeFailure("Failed copying verified Fabric server JARs into server directory.");
            return;
        }
        m_createdPartialFiles << destServerJar << destFabricJar;

        // Point Fabric server launcher at our verified local server.jar so it works cleanly offline too!
        QSaveFile props(m_activeServer.runtimeDir + "/fabric-server-launcher.properties");
        if (props.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            props.write("#Managed by hikoLauncher\nserverJar=server.jar\n");
            props.commit();
        }
        finalizeSuccess(QString("Installed official Fabric %1 dedicated server for Minecraft %2.")
                            .arg(m_activeServer.loaderVersion, m_activeServer.mcVersion));
    };

    if (batch.isEmpty()) {
        finalizeFabricCopy();
        return;
    }
    if (m_offlineMode) {
        finalizeFailure("Offline mode is active and required Fabric server files are not cached locally.");
        return;
    }

    writeInstallJournal("downloading_fabric_server");
    disconnect(&m_downloader, &DownloadManager::batchFinished, this, nullptr);
    connect(&m_downloader, &DownloadManager::batchFinished, this, [this, finalizeFabricCopy](const DownloadBatchResult& res) {
        if (m_cancelled) return;
        if (!res.ok) {
            finalizeFailure(res.errors.isEmpty()
                                ? QStringLiteral("Failed downloading official Fabric dedicated server files.")
                                : res.errors.join("; "));
            return;
        }
        finalizeFabricCopy();
    });
    m_downloader.startBatch(batch, m_offlineMode);
}

void ServerInstallerService::stepInstallForgeOrNeoForge() {
    writeInstallJournal("downloading_loader_installer");
    emitProgress(12, QString("Fetching official %1 %2 installer...")
                         .arg(loaderName(m_activeServer.loader), m_activeServer.loaderVersion));

    m_loaderMeta->prepareInstallerBundle(
        m_activeServer.loader, m_activeServer.mcVersion, m_activeServer.loaderVersion, m_offlineMode,
        [this](bool ok, const LoaderMetadataService::PreparedInstallerBundle& bundle, const QString& err) {
            if (m_cancelled) return;
            if (!ok || bundle.installerJarPath.isEmpty()) {
                finalizeFailure(QString("Failed preparing official %1 installer: %2")
                                    .arg(loaderName(m_activeServer.loader), err));
                return;
            }
            runForgeNeoForgeServerInstaller(bundle.installerJarPath);
        });
}

void ServerInstallerService::runForgeNeoForgeServerInstaller(const QString& installerJarPath) {
    // Select a compatible verified Java runtime for this server's Minecraft version & loader
    const auto req = m_versions->javaRequirementForVersion(m_activeServer.mcVersion, m_activeServer.loader);
    QString javaExe;
    if (m_activeServer.javaOverrideMode == JavaOverrideMode::ManualPath
        && !m_activeServer.javaPath.trimmed().isEmpty()
        && QFileInfo::exists(m_activeServer.javaPath)) {
        javaExe = m_activeServer.javaPath;
    } else {
        GameProfile synth = ServerConfigService::makeSyntheticServerProfile(m_activeServer);
        synth.javaOverrideMode = JavaOverrideMode::AutoForProfile;
        GlobalSettings gs = m_settings ? *m_settings : GlobalSettings();
        const auto sel = JavaRuntimeService::selectJavaForProfile(synth, gs, m_javaService->runtimes(), req);
        if (sel.found && sel.compatible) javaExe = sel.executablePath;
    }
    if (javaExe.isEmpty()) {
        finalizeFailure(QString("No compatible Java %1 runtime found to run the %2 server installer. "
                                "Install Java %1 in Settings → Java & Performance.")
                            .arg(req.recommendedMajor).arg(loaderName(m_activeServer.loader)));
        return;
    }

    writeInstallJournal("running_loader_server_installer");
    emitProgress(45, QString("Running official %1 server installer processors...").arg(loaderName(m_activeServer.loader)),
                 QString("Executing %1 --installServer").arg(QFileInfo(installerJarPath).fileName()));

    m_installerProc = new QProcess(this);
    m_installerProc->setProgram(javaExe);
    m_installerProc->setArguments({"-jar", installerJarPath, "--installServer", m_activeServer.runtimeDir});
    m_installerProc->setWorkingDirectory(m_activeServer.runtimeDir);
    m_installerProc->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_installerProc, &QProcess::readyReadStandardOutput, this, [this]() {
        if (!m_installerProc) return;
        const QString txt = QString::fromUtf8(m_installerProc->readAllStandardOutput());
        for (const QString& line : txt.split('\n', Qt::SkipEmptyParts)) {
            const QString t = line.trimmed();
            if (t.isEmpty()) continue;
            m_installerTail = t;
            if (t.contains("Downloading", Qt::CaseInsensitive)) {
                emitProgress(55, QString("%1 installer: downloading server libraries...").arg(loaderName(m_activeServer.loader)), t);
            } else if (t.contains("Building", Qt::CaseInsensitive) || t.contains("Patching", Qt::CaseInsensitive)
                       || t.contains("Processing", Qt::CaseInsensitive)) {
                emitProgress(72, QString("%1 installer: running processors...").arg(loaderName(m_activeServer.loader)), t);
            }
        }
    });

    connect(m_installerProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (m_cancelled) return;
        if (err == QProcess::FailedToStart) {
            const QString diag = m_installerProc
                ? ProcessSignalGuard::describeProcessFailure(
                      loaderName(m_activeServer.loader) + " server installer",
                      *m_installerProc, false, false, 0, m_installerTail)
                : QStringLiteral("Failed to start server installer process.");
            if (m_installerProc) { m_installerProc->deleteLater(); m_installerProc = nullptr; }
            finalizeFailure(diag);
        }
    });

    connect(m_installerProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        QString extra;
        QString diag;
        if (m_installerProc) {
            extra = QString::fromUtf8(m_installerProc->readAllStandardOutput()).trimmed();
            if (status != QProcess::NormalExit || exitCode != 0) {
                diag = ProcessSignalGuard::describeProcessFailure(
                    loaderName(m_activeServer.loader) + " server installer",
                    *m_installerProc, true, true, 0,
                    extra.isEmpty() ? m_installerTail : extra.right(600));
            }
            m_installerProc->deleteLater();
            m_installerProc = nullptr;
        }
        if (m_cancelled) return;

        if (status != QProcess::NormalExit || exitCode != 0) {
            finalizeFailure(diag.isEmpty()
                                ? QString("Server installer exited with code %1.").arg(exitCode)
                                : diag);
            return;
        }

        // Verify generated unix_args.txt exists & is readable!
        const QString unixArgsRel = findLoaderUnixArgsRelativePath(
            m_activeServer.runtimeDir, m_activeServer.loader, m_activeServer.mcVersion, m_activeServer.loaderVersion);
        if (unixArgsRel.isEmpty()) {
            finalizeFailure(QString("%1 server installer exited 0, but did not produce unix_args.txt in libraries/.")
                                .arg(loaderName(m_activeServer.loader)));
            return;
        }

        finalizeSuccess(QString("Installed official %1 %2 dedicated server for Minecraft %3 (verified %4).")
                            .arg(loaderName(m_activeServer.loader), m_activeServer.loaderVersion,
                                 m_activeServer.mcVersion, unixArgsRel));
    });

    m_installerProc->start();
}

void ServerInstallerService::writeInstallJournal(const QString& phase) {
    if (m_activeServer.rootDir.isEmpty()) return;
    QJsonObject obj;
    obj["serverId"] = m_activeServerId;
    obj["phase"] = phase;
    obj["timestamp"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QSaveFile sf(m_activeServer.rootDir + "/install-journal.json");
    if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        sf.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        sf.commit();
    }
}

void ServerInstallerService::removeInstallJournal() {
    if (!m_activeServer.rootDir.isEmpty()) {
        QFile::remove(m_activeServer.rootDir + "/install-journal.json");
    }
}

void ServerInstallerService::cleanupPartialInstallArtifacts() {
    // Only remove partial executable JARs we created during this failed attempt —
    // NEVER delete existing worlds, mods, or server.properties (§24)!
    for (const QString& p : m_createdPartialFiles) {
        if (DataPaths::isPathStrictlyInside(m_activeServer.rootDir, p)) {
            QFile::remove(p);
        }
    }
    m_createdPartialFiles.clear();
}

void ServerInstallerService::emitProgress(int percent, const QString& phaseText, const QString& detail) {
    ServerInstallProgress p;
    p.serverId = m_activeServerId;
    p.percent = qBound(0, percent, 100);
    p.phaseText = phaseText;
    p.detailText = detail;
    emit installProgress(p);
}

void ServerInstallerService::finalizeSuccess(const QString& summary) {
    removeInstallJournal();
    const QString sid = m_activeServerId;
    m_busy = false;
    m_activeServerId.clear();
    m_createdPartialFiles.clear();

    if (m_repo) {
        m_repo->setInstallState(sid, ServerInstallState::Installed);
    }
    emitProgress(100, "Server installation complete", summary);
    emit logMessage(LogSeverity::Info, "Servers", summary);

    ServerInstallResult res;
    res.ok = true;
    res.serverId = sid;
    res.summary = summary;
    emit installFinished(res);
}

void ServerInstallerService::finalizeFailure(const QString& errorMsg, bool cancelled) {
    cleanupPartialInstallArtifacts();
    removeInstallJournal();
    const QString sid = m_activeServerId;
    m_busy = false;
    m_activeServerId.clear();

    if (m_repo && !sid.isEmpty()) {
        m_repo->setInstallState(sid, ServerInstallState::Failed);
    }
    emit logMessage(cancelled ? LogSeverity::Warning : LogSeverity::Error, "Servers", errorMsg);

    ServerInstallResult res;
    res.ok = false;
    res.cancelled = cancelled;
    res.serverId = sid;
    res.errorMessage = errorMsg;
    emit installFinished(res);
}

} // namespace hiko
