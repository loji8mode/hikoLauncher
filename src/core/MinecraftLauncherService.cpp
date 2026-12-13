#include "MinecraftLauncherService.h"
#include "ProcessSignalGuard.h"
#include "ServerMetricsService.h"
#include "ServerSkinSyncService.h"
#include "ServerSupervisorProtocol.h"
#include "InstalledContentService.h"
#include "LocalSkinService.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

#include <sys/stat.h>
#include <unistd.h>

namespace hiko {

static QString nowTimeOnly() {
    return QDateTime::currentDateTime().toString("HH:mm:ss");
}

static QString formatSizeShort(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

MinecraftLauncherService::MinecraftLauncherService(const DataPaths* paths,
                                                   ProfileRepository* profiles,
                                                   AccountRepository* accounts,
                                                   MinecraftVersionService* versions,
                                                   LoaderMetadataService* loaderMeta,
                                                   JavaRuntimeService* javaService,
                                                   const GlobalSettings* settings,
                                                   const SystemProbeInfo* sysInfo,
                                                   QObject* parent)
    : QObject(parent),
      m_paths(paths),
      m_profiles(profiles),
      m_accounts(accounts),
      m_versions(versions),
      m_loaderMeta(loaderMeta),
      m_javaService(javaService),
      m_settings(settings),
      m_sysInfo(sysInfo),
      m_downloader(this),
      m_forgeProcessor(this) {
    connect(&m_downloader, &DownloadManager::logMessage, this, &MinecraftLauncherService::logMessage);
    connect(&m_forgeProcessor, &ForgeInstallerProcessor::logMessage, this, &MinecraftLauncherService::logMessage);
    connect(&m_forgeProcessor, &ForgeInstallerProcessor::stepProgress, this, [this](int idx, int total, const QString& label) {
        if (m_phase != LaunchWorkflowPhase::ProcessingLoader) return;
        const int pct = total > 0 ? qBound(1, (idx * 100) / total, 99) : 50;
        setPhase(LaunchWorkflowPhase::ProcessingLoader, label, pct);
    });
    connect(&m_forgeProcessor, &ForgeInstallerProcessor::finished, this, [this](bool ok, const QString& err) {
        if (m_phase != LaunchWorkflowPhase::ProcessingLoader) return;
        if (m_cancelled) {
            if (m_profiles && !m_activeProfileId.isEmpty()) {
                m_profiles->setProfileInstallState(m_activeProfileId, ProfileInstallState::Corrupted, true);
            }
            setPhase(LaunchWorkflowPhase::Idle, "Installation cancelled", 0);
            return;
        }
        if (!ok) {
            failWorkflow("Mod Loader Installer Failed", err, ProfileInstallState::Corrupted);
            if (!m_launchAfterInstall) {
                emit repairFinished(m_activeProfileId, false, err);
            }
            return;
        }
        const double secs = m_installTimer.elapsed() / 1000.0;
        const QString summary = QString("%1 %2 for Minecraft %3 installed & verified (%4 downloaded [%5], %6 reused, %7 processors completed in %8s).")
                                    .arg(loaderName(m_activeProfileCopy.loader),
                                         m_activeProfileCopy.loaderVersion,
                                         m_activeProfileCopy.mcVersion)
                                    .arg(m_lastDownloadResult.downloadedCount)
                                    .arg(formatSizeShort(m_lastDownloadResult.totalDownloadedBytes))
                                    .arg(m_lastDownloadResult.skippedValidCount)
                                    .arg(m_activeInstallerBundle.installProfile.clientProcessors.size())
                                    .arg(secs, 0, 'f', 1);
        stepFinalizeInstallAndMaybeLaunch(summary);
    });

    connect(&m_vanillaSkinSession, &VanillaSkinSessionService::logMessage,
            this, &MinecraftLauncherService::logMessage);

    connect(&m_downloader, &DownloadManager::progressUpdated, this, [this](const DownloadBatchProgress& bp) {
        if (m_phase != LaunchWorkflowPhase::Downloading && m_phase != LaunchWorkflowPhase::Verifying) return;
        int pct = 0;
        if (bp.totalBytes > 0) {
            pct = qBound(0, static_cast<int>((bp.downloadedBytes * 100) / bp.totalBytes), 99);
        } else if (bp.totalFiles > 0) {
            pct = qBound(0, (bp.completedFiles * 100) / bp.totalFiles, 99);
        }

        m_progress.percent = pct;
        m_progress.downloadedBytes = bp.downloadedBytes;
        m_progress.totalBytes = bp.totalBytes;
        m_progress.bytesPerSecond = bp.bytesPerSecond;
        m_progress.etaSeconds = bp.etaSeconds;
        m_progress.completedFiles = bp.completedFiles;
        m_progress.totalFiles = bp.totalFiles;
        m_progress.skippedValidFiles = bp.skippedValidFiles;

        if (bp.queuedNetworkFiles == 0) {
            m_progress.statusText = QString("Verified %1/%2 shared files").arg(bp.completedFiles).arg(bp.totalFiles);
        } else {
            const QString speedStr = bp.bytesPerSecond > 1024.0
                                         ? QString(" • %1/s").arg(formatSizeShort(static_cast<qint64>(bp.bytesPerSecond)))
                                         : QString();
            m_progress.statusText = QString("Downloading (%1/%2 files • %3/%4%5)")
                                        .arg(bp.completedFiles)
                                        .arg(bp.totalFiles)
                                        .arg(formatSizeShort(bp.downloadedBytes))
                                        .arg(formatSizeShort(bp.totalBytes))
                                        .arg(speedStr);
        }
        m_progress.detailText = bp.currentLabel;
        emit progressChanged(m_progress);
    });

    connect(&m_downloader, &DownloadManager::batchFinished, this, [this](const DownloadBatchResult& res) {
        if (m_phase != LaunchWorkflowPhase::Downloading && m_phase != LaunchWorkflowPhase::Verifying) return;

        if (res.cancelled || m_cancelled) {
            // Interrupted install MUST NOT be marked Installed (§10)
            if (m_profiles && !m_activeProfileId.isEmpty()) {
                const auto* cur = m_profiles->findById(m_activeProfileId);
                if (cur && cur->installState != ProfileInstallState::Installed) {
                    m_profiles->setProfileInstallState(m_activeProfileId, ProfileInstallState::Corrupted, true);
                }
            }
            setPhase(LaunchWorkflowPhase::Idle, "Installation cancelled", 0);
            emit logMessage(LogSeverity::Info, "Launcher",
                            QString("Cancelled installation for '%1'. Valid downloaded files remain cached in shared storage.")
                                .arg(m_activeProfileCopy.name));
            return;
        }

        if (!res.ok) {
            const QString firstErr = res.errors.isEmpty() ? "One or more required files failed verification." : res.errors.first();
            const QString msg = QString("Failed to install %1 file(s) for Minecraft %2.\n\nFirst error:\n%3")
                                    .arg(res.failedCount)
                                    .arg(m_activeProfileCopy.mcVersion, firstErr);
            failWorkflow("Minecraft Installation Failed", msg,
                         res.downloadedCount > 0 || res.skippedValidCount > 0 ? ProfileInstallState::Corrupted
                                                                              : ProfileInstallState::Failed);
            if (!m_launchAfterInstall) {
                emit repairFinished(m_activeProfileId, false, msg);
            }
            return;
        }

        m_lastDownloadResult = res;
        stepRunInstallerProcessorsIfNeeded(res);
    });

    m_readinessFallbackTimer.setSingleShot(true);
    m_readinessFallbackTimer.setInterval(12000);
    connect(&m_readinessFallbackTimer, &QTimer::timeout, this, [this]() {
        if (m_phase == LaunchWorkflowPhase::Launching && m_gameProcess &&
            m_gameProcess->state() == QProcess::Running && m_seenLwjglOrUser) {
            confirmGameReady();
        }
    });
}

MinecraftLauncherService::~MinecraftLauncherService() {
    m_cancelled = true;
    m_readinessFallbackTimer.stop();
    if (m_metaGet) {
        m_metaGet->cancel();
        m_metaGet->deleteLater();
        m_metaGet = nullptr;
    }
    if (m_downloader.isRunning()) {
        m_downloader.cancel();
    }
    if (m_forgeProcessor.isRunning()) {
        m_forgeProcessor.cancel();
    }
    if (m_gameProcess && m_gameProcess->state() != QProcess::NotRunning) {
        const qint64 pid = m_gameProcess->processId();
        if (pid > 0) {
            QProcess::execute("pkill", {"-TERM", "-P", QString::number(pid)});
        }
        m_gameProcess->terminate();
        if (!m_gameProcess->waitForFinished(2000)) {
            if (pid > 0) {
                QProcess::execute("pkill", {"-KILL", "-P", QString::number(pid)});
            }
            m_gameProcess->kill();
            m_gameProcess->waitForFinished(1000);
        }
    }
    closeGameLogFile();
}

static QString detachedClientsLockFilePath(const DataPaths* paths) {
    if (!paths) return {};
    const QString rt = ServerSupervisorProtocol::runtimeDirForDataRoot(paths->rootDir());
    return rt + "/detached-clients.json";
}

static bool isDetachedClientProcessAliveSameUser(qint64 pid, quint64 startTimeTicks) {
    if (pid <= 0 || startTimeTicks == 0) return false;
    struct stat st{};
    const QByteArray procPath = QString("/proc/%1").arg(pid).toLatin1();
    if (::stat(procPath.constData(), &st) != 0 || st.st_uid != ::geteuid()) {
        return false;
    }
    bool reused = false;
    const auto rd = ServerMetricsService::readLinuxProcessMetrics(pid, false, startTimeTicks, &reused);
    return rd.valid && !reused;
}

void MinecraftLauncherService::recordDetachedClientLock(const QString& profileId, qint64 pid, quint64 startTimeTicks) {
    if (!m_paths || !DataPaths::isValidProfileId(profileId) || pid <= 0 || startTimeTicks == 0) return;
    const QString rt = ServerSupervisorProtocol::runtimeDirForDataRoot(m_paths->rootDir());
    if (!ServerSupervisorProtocol::ensureSecureRuntimeDir(rt)) return;
    const QString lockPath = detachedClientsLockFilePath(m_paths);

    QJsonArray arr;
    QFile existing(lockPath);
    if (existing.open(QIODevice::ReadOnly)) {
        for (const auto& v : QJsonDocument::fromJson(existing.read(65536)).array()) {
            const auto o = v.toObject();
            const qint64 opid = o.value("pid").toVariant().toLongLong();
            const quint64 oticks = o.value("startTimeTicks").toString().toULongLong();
            const QString op = o.value("profileId").toString();
            if (op != profileId && isDetachedClientProcessAliveSameUser(opid, oticks)) {
                arr.append(o);
            }
        }
    }
    QJsonObject cur;
    cur["profileId"] = profileId;
    cur["pid"] = pid;
    cur["startTimeTicks"] = QString::number(startTimeTicks);
    cur["detachedAtUtc"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    arr.append(cur);

    QSaveFile sf(lockPath);
    if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        sf.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        sf.commit();
        ::chmod(QFile::encodeName(lockPath).constData(), 0600);
    }
}

QStringList MinecraftLauncherService::detachedRunningProfileIds() const {
    QStringList live;
    if (!m_paths) return live;
    const QString lockPath = detachedClientsLockFilePath(m_paths);
    if (!QFileInfo::exists(lockPath)) return live;
    QFile f(lockPath);
    if (!f.open(QIODevice::ReadOnly)) return live;
    const auto arr = QJsonDocument::fromJson(f.read(65536)).array();
    f.close();

    QJsonArray kept;
    bool pruned = false;
    for (const auto& v : arr) {
        const auto o = v.toObject();
        const QString pidStr = o.value("profileId").toString();
        const qint64 pid = o.value("pid").toVariant().toLongLong();
        const quint64 ticks = o.value("startTimeTicks").toString().toULongLong();
        if (DataPaths::isValidProfileId(pidStr) && isDetachedClientProcessAliveSameUser(pid, ticks)) {
            if (!live.contains(pidStr)) live << pidStr;
            kept.append(o);
        } else {
            pruned = true;
        }
    }
    if (pruned) {
        if (kept.isEmpty()) {
            QFile::remove(lockPath);
        } else {
            QSaveFile sf(lockPath);
            if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                sf.write(QJsonDocument(kept).toJson(QJsonDocument::Compact));
                sf.commit();
                ::chmod(QFile::encodeName(lockPath).constData(), 0600);
            }
        }
    }
    return live;
}

QStringList MinecraftLauncherService::runningGameProfileIds() const {
    QStringList ids = detachedRunningProfileIds();
    if (hasStartedGameProcess() && !m_activeProfileId.isEmpty() && !ids.contains(m_activeProfileId)) {
        ids.prepend(m_activeProfileId);
    }
    return ids;
}

bool MinecraftLauncherService::isProfileLockedByRunningClient(const QString& profileId) const {
    if (profileId.isEmpty()) return false;
    return runningGameProfileIds().contains(profileId);
}

void MinecraftLauncherService::detachRunningGameForGuiExit() {
    m_readinessFallbackTimer.stop();
    if (m_gameProcess) {
        if (m_gameProcess->state() == QProcess::Running && !m_activeProfileId.isEmpty()) {
            const qint64 pid = m_gameProcess->processId();
            const auto rd = ServerMetricsService::readLinuxProcessMetrics(pid, false, 0, nullptr);
            if (pid > 0 && rd.valid && rd.startTimeTicks > 0) {
                recordDetachedClientLock(m_activeProfileId, pid, rd.startTimeTicks);
            }
        }
        m_gameProcess->disconnect();
        m_gameProcess->setParent(nullptr);
        // Intentionally release without calling ~QProcess() (which would kill the child)
        // right before GUI process exit; OS reclaims process memory immediately while
        // the live Minecraft JVM stays alive and connected to the background server.
        m_gameProcess = nullptr;
    }
    closeGameLogFile();
}

const QVector<LogEntry>& MinecraftLauncherService::gameLogsForProfile(const QString& profileId) const {
    const auto it = m_profileGameLogs.constFind(profileId);
    return (it != m_profileGameLogs.constEnd()) ? it.value() : m_emptyLogs;
}

QString MinecraftLauncherService::latestLogPathForProfile(const QString& profileId) const {
    if (!m_paths || profileId.isEmpty()) return {};
    return m_paths->profileLogsDir(profileId) + "/latest.log";
}

QVector<DownloadRequest> MinecraftLauncherService::collectRequiredDownloads(const VersionPackageMetadata& meta,
                                                                            const AssetIndexData& assetIndex,
                                                                            const DataPaths& paths,
                                                                            const PlatformRuleContext& ctx) {
    QVector<DownloadRequest> list;

    // 1. Client JAR (uses base Vanilla MC version ID even when merged with a mod loader)
    const QString baseId = meta.baseVersionId.isEmpty() ? meta.id : meta.baseVersionId;
    if (meta.clientJar.hasRemoteDownload()) {
        DownloadRequest r;
        r.url = meta.clientJar.url;
        r.destPath = paths.sharedVersionJarPath(baseId);
        r.expectedSha1 = meta.clientJar.sha1;
        r.expectedSize = meta.clientJar.size;
        r.label = QString("Minecraft %1 client.jar").arg(baseId);
        list.push_back(r);
    }

    // 2. Logging client XML (optional)
    if (meta.logging.present && !meta.logging.url.isEmpty() && !meta.logging.fileId.isEmpty()) {
        DownloadRequest r;
        r.url = meta.logging.url;
        r.destPath = paths.sharedLogConfigsDir() + "/" + meta.logging.fileId;
        r.expectedSha1 = meta.logging.sha1;
        r.expectedSize = meta.logging.size;
        r.label = "Logging config (" + meta.logging.fileId + ")";
        list.push_back(r);
    }

    // 3. Platform-filtered libraries & legacy native classifiers (skip local processor-generated jars)
    const auto libs = MinecraftMetadata::selectLibrariesForPlatform(meta, ctx);
    for (const auto& lib : libs) {
        if (lib.artifact.hasRemoteDownload()) {
            DownloadRequest r;
            r.url = lib.artifact.url;
            r.destPath = paths.sharedLibrariesDir() + "/" + lib.artifact.path;
            r.expectedSha1 = lib.artifact.sha1;
            r.expectedSize = lib.artifact.size > 0 ? lib.artifact.size : -1;
            r.label = lib.name;
            list.push_back(r);
        }
        if (lib.hasNativeClassifier && lib.nativeArtifact.hasRemoteDownload()) {
            DownloadRequest r;
            r.url = lib.nativeArtifact.url;
            r.destPath = paths.sharedLibrariesDir() + "/" + lib.nativeArtifact.path;
            r.expectedSha1 = lib.nativeArtifact.sha1;
            r.expectedSize = lib.nativeArtifact.size > 0 ? lib.nativeArtifact.size : -1;
            r.label = lib.name + " (" + lib.nativeClassifierKey + ")";
            list.push_back(r);
        }
    }

    // 4. Official Asset objects (shared/assets/objects/<hh>/<hash>)
    for (const auto& obj : assetIndex.objects) {
        DownloadRequest r;
        r.url = obj.downloadUrl();
        r.destPath = paths.sharedAssetsObjectsDir() + "/" + obj.relativeObjectPath();
        r.expectedSha1 = obj.hash;
        r.expectedSize = obj.size;
        r.label = obj.logicalPath;
        list.push_back(r);
    }

    return list;
}

bool MinecraftLauncherService::startInstallAndPlay(const QString& profileId, QString* immediateError) {
    return beginWorkflow(profileId, true, immediateError);
}

bool MinecraftLauncherService::startVerifyOrRepair(const QString& profileId, QString* immediateError) {
    return beginWorkflow(profileId, false, immediateError);
}

bool MinecraftLauncherService::beginWorkflow(const QString& profileId, bool launchAfterInstall, QString* immediateError) {
    if (isBusy()) {
        const QString err = "Another Minecraft installation or game session is already active.";
        if (immediateError) *immediateError = err;
        return false;
    }
    if (!m_profiles || !m_paths || !m_versions || !m_javaService || !m_settings || !m_sysInfo) {
        const QString err = "Launcher core services are not initialized.";
        if (immediateError) *immediateError = err;
        return false;
    }

    const auto* prof = m_profiles->findById(profileId);
    if (!prof) {
        const QString err = "Selected profile was not found.";
        if (immediateError) *immediateError = err;
        return false;
    }

    // Milestone 2.3 supports Vanilla, Fabric, Forge, and NeoForge
    if (prof->loader != LoaderType::Vanilla) {
        if (prof->loaderVersion.trimmed().isEmpty() || !DataPaths::isValidLoaderVersion(prof->loaderVersion)) {
            const QString err = QString("This %1 profile does not have a valid loader version selected.\n\n"
                                        "Open Edit → General to choose a compatible %1 version for Minecraft %2.")
                                    .arg(loaderName(prof->loader), prof->mcVersion);
            if (immediateError) *immediateError = err;
            return false;
        }
    }

    if (!DataPaths::isValidVersionId(prof->mcVersion)) {
        const QString err = "Profile has an invalid Minecraft version identifier: " + prof->mcVersion;
        if (immediateError) *immediateError = err;
        return false;
    }

    m_activeProfileId = profileId;
    m_activeProfileCopy = *prof;
    m_hasActiveInstallerBundle = false;
    m_activeInstallerBundle = {};
    m_launchAfterInstall = launchAfterInstall;
    m_cancelled = false;
    m_stopRequested = false;
    m_installTimer.start();

    // Validate account early when launching
    if (launchAfterInstall) {
        const auto req = m_versions->javaRequirementForVersion(prof->mcVersion, prof->loader);
        const auto eff = LaunchConfig::resolveEffectiveConfig(
            *prof, *m_settings, *m_sysInfo,
            m_accounts ? m_accounts->accounts() : QVector<Account>{},
            m_accounts ? m_accounts->activeAccount() : nullptr,
            m_javaService->runtimes(), req);
        if (!eff.hasAccount) {
            const QString err = "No account selected. Please create a local account in Settings → Accounts before launching Minecraft.";
            if (immediateError) *immediateError = err;
            return false;
        }
        if (eff.accountType == AccountType::Microsoft) {
            const QString err = "Microsoft OAuth authentication is not yet implemented. Switch to a Local Account to launch.";
            if (immediateError) *immediateError = err;
            return false;
        }
        if (!eff.memoryValidation.valid) {
            if (immediateError) *immediateError = eff.memoryValidation.message;
            return false;
        }
    }

    m_profiles->setProfileInstallState(profileId, ProfileInstallState::CheckingFiles, false);
    setPhase(LaunchWorkflowPhase::Checking,
             QString("Checking metadata for Minecraft %1...").arg(prof->mcVersion), 5);

    stepLoadOrFetchVersionJson();
    return true;
}

void MinecraftLauncherService::stepLoadOrFetchVersionJson() {
    const QString verId = m_activeProfileCopy.mcVersion;
    const QString jsonPath = m_paths->sharedVersionJsonPath(verId);
    const auto* manifestEntry = m_versions->findVersion(verId);

    // 1. Try existing validated cached version package JSON first
    if (QFileInfo::exists(jsonPath)) {
        const bool shaOk = (!manifestEntry || manifestEntry->sha1.isEmpty() ||
                            DownloadManager::isFileValidOnDisk(jsonPath, manifestEntry->sha1));
        QFile f(jsonPath);
        if (shaOk && f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.readAll();
            VersionPackageMetadata parsed;
            if (MinecraftMetadata::parseVersionPackageJson(raw, &parsed)) {
                m_activeBaseVersionMeta = parsed;
                m_activeVersionMeta = parsed;
                m_versions->ingestVersionPackageJson(verId, raw, manifestEntry ? manifestEntry->sha1 : QString());
                stepLoadOrFetchLoaderMetadata();
                return;
            }
        }
    }

    if (m_offlineMode) {
        failWorkflow("Missing Cached Version Metadata (Offline)",
                     QString("Minecraft %1 package metadata (%2) is not cached locally and Offline Mode is enabled.\n"
                             "Disable Offline Mode in Settings → Network to download required files.")
                         .arg(verId, jsonPath),
                     ProfileInstallState::NotInstalled);
        return;
    }

    if (!manifestEntry || manifestEntry->url.isEmpty()) {
        failWorkflow("Version Metadata Unavailable",
                     QString("Official Mojang version manifest does not contain an entry for Minecraft '%1'.\n"
                             "Try refreshing version metadata in Settings → Storage.")
                         .arg(verId),
                     ProfileInstallState::Failed);
        return;
    }

    setPhase(LaunchWorkflowPhase::Checking, QString("Downloading Minecraft %1 version metadata...").arg(verId), 10);

    QNetworkRequest req((QUrl(manifestEntry->url)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0");

    const QString expectedSha1 = manifestEntry->sha1;
    if (m_metaGet) {
        m_metaGet->cancel();
        m_metaGet->deleteLater();
    }
    auto* getter = new RetryingHttpGet(&m_nam, this);
    m_metaGet = getter;
    connect(getter, &RetryingHttpGet::retryScheduled, this, [this](int, int, int, const QString& status) {
        if (m_cancelled) return;
        setPhase(LaunchWorkflowPhase::Checking, status, 10);
        emit logMessage(LogSeverity::Warning, "Metadata", status);
    });
    connect(getter, &RetryingHttpGet::finished, this,
            [this, getter, verId, jsonPath, expectedSha1](bool ok, const QByteArray& payload, int, QNetworkReply::NetworkError netErr, const QString& errStr) {
        if (m_metaGet == getter) m_metaGet = nullptr;
        getter->deleteLater();

        if (m_cancelled || netErr == QNetworkReply::OperationCanceledError) {
            setPhase(LaunchWorkflowPhase::Idle, "Cancelled", 0);
            return;
        }
        if (!ok) {
            const QString err = "Failed to download Minecraft version metadata: " + errStr;
            failWorkflow("Metadata Download Failed", err, ProfileInstallState::Failed);
            return;
        }

        // Verify SHA-1 against version_manifest_v2 if available
        if (!expectedSha1.isEmpty()) {
            const QString actualSha = QString::fromLatin1(
                QCryptographicHash::hash(payload, QCryptographicHash::Sha1).toHex()).toLower();
            if (actualSha != expectedSha1.toLower()) {
                failWorkflow("Metadata Integrity Error",
                             QString("SHA-1 mismatch for %1.json (expected %2, got %3). Previous cache preserved.")
                                 .arg(verId, expectedSha1.left(12), actualSha.left(12)),
                             ProfileInstallState::Failed);
                return;
            }
        }

        VersionPackageMetadata parsed;
        QString parseErr;
        if (!MinecraftMetadata::parseVersionPackageJson(payload, &parsed, &parseErr)) {
            failWorkflow("Invalid Version Metadata", parseErr, ProfileInstallState::Failed);
            return;
        }

        // Atomic write via QSaveFile (never corrupts existing cache on partial write!)
        QDir().mkpath(QFileInfo(jsonPath).absolutePath());
        QSaveFile sf(jsonPath);
        if (sf.open(QIODevice::WriteOnly)) {
            sf.write(payload);
            sf.commit();
        }

        m_activeBaseVersionMeta = parsed;
        m_activeVersionMeta = parsed;
        m_versions->ingestVersionPackageJson(verId, payload, expectedSha1);
        emit logMessage(LogSeverity::Info, "Metadata",
                        QString("Cached official package metadata for Minecraft %1 (mainClass=%2, libraries=%3, Java %4).")
                            .arg(verId, parsed.mainClass)
                            .arg(parsed.libraries.size())
                            .arg(parsed.javaRequirement.recommendedMajor));

        stepLoadOrFetchLoaderMetadata();
    });
    NetworkRetryConfig retryCfg;
    retryCfg.transferTimeoutMs = 20000;
    getter->start(req, QString("Minecraft %1 version metadata").arg(verId), retryCfg);
}

void MinecraftLauncherService::stepLoadOrFetchLoaderMetadata() {
    if (m_activeProfileCopy.loader == LoaderType::Vanilla) {
        stepLoadOrFetchAssetIndex();
        return;
    }

    if (!m_loaderMeta) {
        failWorkflow("Mod Loader Service Unavailable", "Loader metadata service is not initialized.", ProfileInstallState::Failed);
        return;
    }

    const QString mcVer = m_activeProfileCopy.mcVersion;
    const QString loaderVer = m_activeProfileCopy.loaderVersion;

    if (m_activeProfileCopy.loader == LoaderType::Fabric) {
        setPhase(LaunchWorkflowPhase::DownloadingLoader,
                 QString("Resolving Fabric Loader %1 metadata for Minecraft %2...").arg(loaderVer, mcVer), 12);
        m_loaderMeta->fetchFabricProfileOverlay(
            mcVer, loaderVer, m_offlineMode,
            [this, mcVer, loaderVer](bool ok, const LoaderOverlayMetadata& ov, const QString& err) {
                if (m_cancelled) {
                    setPhase(LaunchWorkflowPhase::Idle, "Cancelled", 0);
                    return;
                }
                if (!ok) {
                    failWorkflow("Fabric Metadata Error", err, ProfileInstallState::Failed);
                    return;
                }
                VersionPackageMetadata merged;
                QString mergeErr;
                if (!MinecraftMetadata::mergeLoaderOverlay(m_activeBaseVersionMeta, ov, &merged, &mergeErr)) {
                    failWorkflow("Loader Merge Failed", mergeErr, ProfileInstallState::Failed);
                    return;
                }
                m_activeVersionMeta = merged;
                emit logMessage(LogSeverity::Info, "ModLoader",
                                QString("Merged Fabric Loader %1 onto Minecraft %2 (mainClass=%3, total libraries=%4).")
                                    .arg(loaderVer, mcVer, merged.mainClass)
                                    .arg(merged.libraries.size()));
                stepLoadOrFetchAssetIndex();
            });
        return;
    }

    if (m_activeProfileCopy.loader == LoaderType::Forge || m_activeProfileCopy.loader == LoaderType::NeoForge) {
        setPhase(LaunchWorkflowPhase::PreparingInstaller,
                 QString("Preparing %1 %2 installer for Minecraft %3...").arg(loaderName(m_activeProfileCopy.loader), loaderVer, mcVer), 12);
        m_loaderMeta->prepareInstallerBundle(
            m_activeProfileCopy.loader, mcVer, loaderVer, m_offlineMode,
            [this, mcVer, loaderVer](bool ok, const LoaderMetadataService::PreparedInstallerBundle& bundle, const QString& err) {
                if (m_cancelled) {
                    setPhase(LaunchWorkflowPhase::Idle, "Cancelled", 0);
                    return;
                }
                if (!ok) {
                    failWorkflow(QString("%1 Installer Metadata Error").arg(loaderName(m_activeProfileCopy.loader)),
                                 err, ProfileInstallState::Failed);
                    return;
                }
                VersionPackageMetadata merged;
                QString mergeErr;
                if (!MinecraftMetadata::mergeLoaderOverlay(m_activeBaseVersionMeta, bundle.overlay, &merged, &mergeErr)) {
                    failWorkflow("Loader Merge Failed", mergeErr, ProfileInstallState::Failed);
                    return;
                }
                m_activeInstallerBundle = bundle;
                m_hasActiveInstallerBundle = true;
                m_activeVersionMeta = merged;
                emit logMessage(LogSeverity::Info, "ModLoader",
                                QString("Merged %1 %2 onto Minecraft %3 (mainClass=%4, runtime libs=%5, installer procs=%6).")
                                    .arg(loaderName(m_activeProfileCopy.loader), loaderVer, mcVer, merged.mainClass)
                                    .arg(merged.libraries.size())
                                    .arg(bundle.installProfile.clientProcessors.size()));
                stepLoadOrFetchAssetIndex();
            });
        return;
    }

    failWorkflow("Unsupported Loader",
                 QString("Mod loader %1 is not yet enabled.").arg(loaderName(m_activeProfileCopy.loader)),
                 ProfileInstallState::Failed);
}

void MinecraftLauncherService::stepLoadOrFetchAssetIndex() {
    // Now that we have authoritative Java requirements from version JSON, validate Java BEFORE downloading 400+ MB!
    if (m_launchAfterInstall) {
        m_activeEffectiveConfig = LaunchConfig::resolveEffectiveConfig(
            m_activeProfileCopy, *m_settings, *m_sysInfo,
            m_accounts ? m_accounts->accounts() : QVector<Account>{},
            m_accounts ? m_accounts->activeAccount() : nullptr,
            m_javaService->runtimes(), m_activeVersionMeta.javaRequirement);

        if (!m_activeEffectiveConfig.javaSelection.found || !m_activeEffectiveConfig.javaSelection.compatible) {
            const int reqMajor = m_activeVersionMeta.javaRequirement.recommendedMajor;
            const QString reason = m_activeEffectiveConfig.javaSelection.statusMessage;
            const bool isAuto = (m_activeProfileCopy.javaOverrideMode == JavaOverrideMode::AutoForProfile) ||
                                (m_activeProfileCopy.javaOverrideMode == JavaOverrideMode::InheritGlobal && m_settings->autoSelectJava);
            if (isAuto && !m_activeEffectiveConfig.javaSelection.found) {
                // Offer verified Java installation via explicit user confirmation (§11)
                if (m_profiles) m_profiles->setProfileInstallState(m_activeProfileId, ProfileInstallState::WaitingForJava, false);
                setPhase(LaunchWorkflowPhase::WaitingForJava,
                         QString("Waiting for compatible Java %1...").arg(reqMajor), 0, reason);
                emit javaInstallRequired(m_activeProfileId, reqMajor, reason);
                setPhase(LaunchWorkflowPhase::Idle, "Ready", 0);
                return;
            }
            failWorkflow("Incompatible Java Runtime", reason, m_activeProfileCopy.installState);
            return;
        }
    }

    const auto& ai = m_activeVersionMeta.assetIndex;
    const QString indexPath = m_paths->sharedAssetsIndexesDir() + "/" + ai.id + ".json";

    // Check cached asset index on disk
    if (DownloadManager::isFileValidOnDisk(indexPath, ai.sha1, ai.size > 0 ? ai.size : -1)) {
        QFile f(indexPath);
        if (f.open(QIODevice::ReadOnly)) {
            AssetIndexData parsedIdx;
            if (MinecraftMetadata::parseAssetIndexJson(f.readAll(), ai.id, &parsedIdx)) {
                m_activeAssetIndex = parsedIdx;
                stepVerifyAndDownloadFiles();
                return;
            }
        }
    }

    if (m_offlineMode) {
        failWorkflow("Missing Asset Index (Offline)",
                     QString("Asset index '%1' is not cached locally and Offline Mode is enabled.").arg(ai.id),
                     ProfileInstallState::Corrupted);
        return;
    }

    setPhase(LaunchWorkflowPhase::Checking, QString("Downloading asset index %1...").arg(ai.id), 15);

    QNetworkRequest req((QUrl(ai.url)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0");

    if (m_metaGet) {
        m_metaGet->cancel();
        m_metaGet->deleteLater();
    }
    auto* getter = new RetryingHttpGet(&m_nam, this);
    m_metaGet = getter;
    connect(getter, &RetryingHttpGet::retryScheduled, this, [this](int, int, int, const QString& status) {
        if (m_cancelled) return;
        setPhase(LaunchWorkflowPhase::Checking, status, 15);
        emit logMessage(LogSeverity::Warning, "Metadata", status);
    });
    connect(getter, &RetryingHttpGet::finished, this,
            [this, getter, ai, indexPath](bool ok, const QByteArray& payload, int, QNetworkReply::NetworkError netErr, const QString& errStr) {
        if (m_metaGet == getter) m_metaGet = nullptr;
        getter->deleteLater();

        if (m_cancelled || netErr == QNetworkReply::OperationCanceledError) {
            setPhase(LaunchWorkflowPhase::Idle, "Cancelled", 0);
            return;
        }
        if (!ok) {
            const QString err = "Failed to download asset index: " + errStr;
            failWorkflow("Asset Index Download Failed", err, ProfileInstallState::Failed);
            return;
        }

        if (!ai.sha1.isEmpty()) {
            const QString actualSha = QString::fromLatin1(
                QCryptographicHash::hash(payload, QCryptographicHash::Sha1).toHex()).toLower();
            if (actualSha != ai.sha1.toLower()) {
                failWorkflow("Asset Index Integrity Error",
                             QString("SHA-1 mismatch for asset index %1.json.").arg(ai.id),
                             ProfileInstallState::Failed);
                return;
            }
        }

        AssetIndexData parsedIdx;
        QString parseErr;
        if (!MinecraftMetadata::parseAssetIndexJson(payload, ai.id, &parsedIdx, &parseErr)) {
            failWorkflow("Invalid Asset Index", parseErr, ProfileInstallState::Failed);
            return;
        }

        QDir().mkpath(QFileInfo(indexPath).absolutePath());
        QSaveFile sf(indexPath);
        if (sf.open(QIODevice::WriteOnly)) {
            sf.write(payload);
            sf.commit();
        }

        m_activeAssetIndex = parsedIdx;
        stepVerifyAndDownloadFiles();
    });
    NetworkRetryConfig retryCfg;
    retryCfg.transferTimeoutMs = 20000;
    getter->start(req, QString("Asset index %1").arg(ai.id), retryCfg);
}

void MinecraftLauncherService::stepVerifyAndDownloadFiles() {
    auto requests = collectRequiredDownloads(m_activeVersionMeta, m_activeAssetIndex, *m_paths);

    // For Forge/NeoForge installers, download installer tool libraries ONLY when generated client outputs
    // are missing/invalid (avoiding unnecessary downloads on warm/offline launches!)
    if (m_hasActiveInstallerBundle) {
        const QString baseId = m_activeVersionMeta.baseVersionId.isEmpty() ? m_activeVersionMeta.id : m_activeVersionMeta.baseVersionId;
        const QString genDir = m_paths->sharedLoaderGeneratedDir(m_activeProfileCopy.loader,
                                                                 m_activeProfileCopy.mcVersion,
                                                                 m_activeProfileCopy.loaderVersion);
        const bool outputsAlreadyValid = ForgeInstallerProcessor::areClientOutputsValid(
            m_activeInstallerBundle.installProfile,
            m_activeInstallerBundle.installerJarPath,
            m_paths->sharedVersionJarPath(baseId),
            m_paths->sharedDir(),
            m_paths->sharedLibrariesDir(),
            genDir);

        if (!outputsAlreadyValid) {
            for (const auto& lib : m_activeInstallerBundle.installProfile.libraries) {
                if (lib.artifact.hasRemoteDownload()) {
                    DownloadRequest r;
                    r.url = lib.artifact.url;
                    r.destPath = m_paths->sharedLibrariesDir() + "/" + lib.artifact.path;
                    r.expectedSha1 = lib.artifact.sha1;
                    r.expectedSize = lib.artifact.size > 0 ? lib.artifact.size : -1;
                    r.label = "[Installer] " + lib.name;
                    requests.push_back(r);
                }
            }
        }
    }

    if (requests.isEmpty()) {
        failWorkflow("Nothing to Install", "No downloadable files were resolved from version metadata.", ProfileInstallState::Failed);
        return;
    }

    m_downloader.setMaxConcurrent(m_settings ? m_settings->maxConcurrentDownloads : 4);
    if (m_profiles) {
        m_profiles->setProfileInstallState(m_activeProfileId,
                                           m_launchAfterInstall ? ProfileInstallState::Installing : ProfileInstallState::Verifying,
                                           false);
    }
    setPhase(LaunchWorkflowPhase::Downloading,
             QString("Checking %1 required Minecraft files...").arg(requests.size()), 0);
    m_downloader.startBatch(requests, m_offlineMode);
}

void MinecraftLauncherService::stepRunInstallerProcessorsIfNeeded(const DownloadBatchResult& dlRes) {
    if (!m_hasActiveInstallerBundle || m_activeInstallerBundle.installProfile.clientProcessors.isEmpty()) {
        const double secs = m_installTimer.elapsed() / 1000.0;
        const QString summary = QString("Minecraft %1 verified (%2 downloaded [%3], %4 reused from shared cache in %5s).")
                                    .arg(m_activeProfileCopy.mcVersion)
                                    .arg(dlRes.downloadedCount)
                                    .arg(formatSizeShort(dlRes.totalDownloadedBytes))
                                    .arg(dlRes.skippedValidCount)
                                    .arg(secs, 0, 'f', 1);
        stepFinalizeInstallAndMaybeLaunch(summary);
        return;
    }

    const QString baseId = m_activeVersionMeta.baseVersionId.isEmpty() ? m_activeVersionMeta.id : m_activeVersionMeta.baseVersionId;
    const QString mcJar = m_paths->sharedVersionJarPath(baseId);
    const QString genDir = m_paths->sharedLoaderGeneratedDir(m_activeProfileCopy.loader,
                                                             m_activeProfileCopy.mcVersion,
                                                             m_activeProfileCopy.loaderVersion);

    // Check if all generated client artifacts (PATCHED, MC_EXTRA, MC_SRG, MC_SLIM) already exist & pass SHA-1/ZIP checks!
    if (ForgeInstallerProcessor::areClientOutputsValid(
            m_activeInstallerBundle.installProfile,
            m_activeInstallerBundle.installerJarPath,
            mcJar,
            m_paths->sharedDir(),
            m_paths->sharedLibrariesDir(),
            genDir)) {
        emit logMessage(LogSeverity::Info, "ModLoader",
                        QString("Reusing verified cached %1 %2 generated artifacts (0 processors re-run).")
                            .arg(loaderName(m_activeProfileCopy.loader), m_activeProfileCopy.loaderVersion));
        const double secs = m_installTimer.elapsed() / 1000.0;
        const QString summary = QString("%1 %2 for Minecraft %3 verified (%4 downloaded [%5], %6 reused from shared cache, generated artifacts valid in %7s).")
                                    .arg(loaderName(m_activeProfileCopy.loader),
                                         m_activeProfileCopy.loaderVersion,
                                         m_activeProfileCopy.mcVersion)
                                    .arg(dlRes.downloadedCount)
                                    .arg(formatSizeShort(dlRes.totalDownloadedBytes))
                                    .arg(dlRes.skippedValidCount)
                                    .arg(secs, 0, 'f', 1);
        stepFinalizeInstallAndMaybeLaunch(summary);
        return;
    }

    if (m_offlineMode) {
        const QString err = QString("Offline Mode is enabled and generated %1 %2 artifacts are missing or corrupted. "
                                    "Disable Offline Mode to run installer processors (including Mojang mappings).")
                                .arg(loaderName(m_activeProfileCopy.loader), m_activeProfileCopy.loaderVersion);
        failWorkflow("Missing Generated Loader Artifacts (Offline)", err, ProfileInstallState::Corrupted);
        if (!m_launchAfterInstall) emit repairFinished(m_activeProfileId, false, err);
        return;
    }

    // Resolve compatible Java to run the installer processors (also needed during Verify / Repair!)
    const auto eff = LaunchConfig::resolveEffectiveConfig(
        m_activeProfileCopy, *m_settings, *m_sysInfo,
        m_accounts ? m_accounts->accounts() : QVector<Account>{},
        m_accounts ? m_accounts->activeAccount() : nullptr,
        m_javaService->runtimes(), m_activeVersionMeta.javaRequirement);
    QString procJava = eff.javaSelection.executablePath;
    if (procJava.isEmpty()) {
        // During verify-only mode, allow any valid Java >= 17 if profile's exact Java isn't installed yet
        for (const auto& j : m_javaService->runtimes()) {
            if (j.validationStatus == JavaValidationStatus::Valid && j.majorVersion >= 17) { procJava = j.path; break; }
        }
    }
    if (procJava.isEmpty()) {
        const QString err = "No valid Java runtime available to execute mod loader installer processors.";
        failWorkflow("Missing Java for Installer", err, ProfileInstallState::Corrupted);
        if (!m_launchAfterInstall) emit repairFinished(m_activeProfileId, false, err);
        return;
    }

    setPhase(LaunchWorkflowPhase::ProcessingLoader,
             QString("Processing %1 %2 installer...").arg(loaderName(m_activeProfileCopy.loader), m_activeProfileCopy.loaderVersion), 5);
    m_forgeProcessor.runClientProcessors(
        m_activeInstallerBundle.installProfile,
        procJava,
        m_activeInstallerBundle.installerJarPath,
        mcJar,
        m_paths->sharedDir(),
        m_paths->sharedLibrariesDir(),
        genDir);
}

void MinecraftLauncherService::stepFinalizeInstallAndMaybeLaunch(const QString& summary) {
    if (m_profiles) {
        m_profiles->setProfileInstallState(m_activeProfileId, ProfileInstallState::Installed, true);
    }
    emit logMessage(LogSeverity::Info, "Launcher", summary);

    if (!m_launchAfterInstall) {
        setPhase(LaunchWorkflowPhase::Idle, "Files verified", 100, summary);
        emit repairFinished(m_activeProfileId, true, summary);
        return;
    }

    stepPrepareAndLaunch();
}

void MinecraftLauncherService::stepPrepareAndLaunch() {
    setPhase(LaunchWorkflowPhase::Preparing, "Preparing natives and launch arguments...", 96);

    const QString baseId = m_activeVersionMeta.baseVersionId.isEmpty() ? m_activeVersionMeta.id : m_activeVersionMeta.baseVersionId;
    const QString gameDir = m_activeProfileCopy.gameDir;
    const QString nativesDir = m_paths->profileNativesDir(m_activeProfileId) + "/" + baseId;
    QDir().mkpath(gameDir);
    QDir().mkpath(nativesDir);
    if (m_activeProfileCopy.loader != LoaderType::Vanilla) {
        QDir().mkpath(gameDir + "/mods");
    }

    // 1. Safely extract legacy native classifier JARs (e.g. LWJGL 2 natives-linux) into profile-isolated nativesDir
    const auto platformCtx = PlatformRuleContext::currentLinux();
    const auto libs = MinecraftMetadata::selectLibrariesForPlatform(m_activeVersionMeta, platformCtx);
    for (const auto& lib : libs) {
        if (lib.hasNativeClassifier && lib.nativeArtifact.isValid()) {
            const QString jarPath = m_paths->sharedLibrariesDir() + "/" + lib.nativeArtifact.path;
            QString extErr;
            const QStringList excludes = lib.extractExcludes.isEmpty() ? QStringList{"META-INF/"} : lib.extractExcludes;
            if (!ArchiveExtractor::extractNativeJarSafely(jarPath, nativesDir, excludes, &extErr)) {
                failWorkflow("Native Library Extraction Failed", extErr, ProfileInstallState::Installed);
                return;
            }
        }
    }

    // 2. Reconstruct legacy virtual / map_to_resources assets if required by historical asset index
    QString gameAssetsDir = m_paths->sharedAssetsDir();
    if (m_activeAssetIndex.isVirtual || m_activeAssetIndex.mapToResources) {
        const QString targetDir = m_activeAssetIndex.mapToResources
                                      ? (gameDir + "/resources")
                                      : (m_paths->sharedAssetsVirtualDir() + "/" + m_activeAssetIndex.id);
        QString assetErr;
        if (!ArchiveExtractor::reconstructLegacyAssets(m_activeAssetIndex, m_paths->sharedAssetsObjectsDir(), targetDir, &assetErr)) {
            failWorkflow("Legacy Asset Reconstruction Failed", assetErr, ProfileInstallState::Installed);
            return;
        }
        gameAssetsDir = targetDir;
    }

    // 3. Re-resolve effective launch configuration right before building command
    m_activeEffectiveConfig = LaunchConfig::resolveEffectiveConfig(
        m_activeProfileCopy, *m_settings, *m_sysInfo,
        m_accounts ? m_accounts->accounts() : QVector<Account>{},
        m_accounts ? m_accounts->activeAccount() : nullptr,
        m_javaService->runtimes(), m_activeVersionMeta.javaRequirement);

    LaunchBuildInput buildIn;
    buildIn.versionMeta = m_activeVersionMeta;
    buildIn.effectiveConfig = m_activeEffectiveConfig;
    buildIn.gameDirectory = gameDir;
    buildIn.nativesDirectory = nativesDir;
    buildIn.assetsRootDirectory = m_paths->sharedAssetsDir();
    buildIn.gameAssetsDirectory = gameAssetsDir;
    buildIn.librariesDirectory = m_paths->sharedLibrariesDir();
    buildIn.clientJarPath = m_paths->sharedVersionJarPath(baseId);
    if (m_activeVersionMeta.logging.present && !m_activeVersionMeta.logging.fileId.isEmpty()) {
        buildIn.logConfigFilePath = m_paths->sharedLogConfigsDir() + "/" + m_activeVersionMeta.logging.fileId;
    }
    buildIn.platform = platformCtx;
    buildIn.quickPlayMultiplayer = m_pendingQuickPlayMultiplayer;
    m_pendingQuickPlayMultiplayer.clear();
    buildIn.quickPlaySingleplayer = m_pendingQuickPlaySingleplayer;
    m_pendingQuickPlaySingleplayer.clear();

    // 3a. Official Microsoft / Minecraft Java Edition credentials (§7):
    // Automatically refreshes an expired session when a refresh_token is stored; never falls back to offline mode!
    if (m_activeEffectiveConfig.accountType == AccountType::Microsoft && m_accounts) {
        const Account* effAcc = m_accounts->findById(m_activeEffectiveConfig.accountId);
        if (!effAcc) effAcc = m_accounts->activeAccount();
        if (!effAcc || effAcc->type != AccountType::Microsoft) {
            failWorkflow("Microsoft Account Unavailable",
                         "The selected Microsoft account could not be found. Select an account in Settings → Accounts.",
                         ProfileInstallState::Installed);
            return;
        }
        if (!effAcc->ownsMinecraftJava || effAcc->authState == MicrosoftAccountAuthState::NoEntitlement) {
            failWorkflow("Minecraft: Java Edition Entitlement Required",
                         "This Microsoft account does not own Minecraft: Java Edition. hikoLauncher does not bypass official entitlement checks.",
                         ProfileInstallState::Installed);
            return;
        }
        if (!m_msAuthService) {
            failWorkflow("Authentication Service Unavailable",
                         "Microsoft authentication service is not initialized.",
                         ProfileInstallState::Installed);
            return;
        }
        QByteArray accessTok;
        bool needsRefresh = false;
        QString tokErr;
        if (!m_msAuthService->loadValidMinecraftAccessToken(effAcc->id, &accessTok, &needsRefresh, &tokErr)) {
            if (needsRefresh && !m_waitingForMsRefresh && m_msAuthService->hasRefreshToken(effAcc->id)) {
                m_waitingForMsRefresh = true;
                setPhase(LaunchWorkflowPhase::Preparing,
                         QString("Refreshing Microsoft session for '%1'…").arg(effAcc->username), 92);
                const QString accId = effAcc->id;
                auto conn = std::make_shared<QMetaObject::Connection>();
                *conn = connect(m_msAuthService, &MicrosoftAuthService::authenticationFinished, this,
                                [this, accId, conn](const MicrosoftAuthResult& r) {
                                    QObject::disconnect(*conn);
                                    m_waitingForMsRefresh = false;
                                    if (m_cancelled) return;
                                    if (!r.ok || r.existingAccountId != accId) {
                                        failWorkflow("Microsoft Session Expired",
                                                     r.errorMessage.isEmpty()
                                                         ? QStringLiteral("Microsoft session refresh failed. Please sign in again in Settings → Accounts.")
                                                         : r.errorMessage,
                                                     ProfileInstallState::Installed);
                                        return;
                                    }
                                    stepPrepareAndLaunch();
                                });
                QString refErr;
                if (!m_msAuthService->startSilentRefresh(accId, &refErr)) {
                    QObject::disconnect(*conn);
                    m_waitingForMsRefresh = false;
                    failWorkflow("Microsoft Reauthentication Required",
                                 refErr.isEmpty()
                                     ? QStringLiteral("Please reauthenticate your Microsoft account in Settings → Accounts.")
                                     : refErr,
                                 ProfileInstallState::Installed);
                }
                return;
            }
            failWorkflow("Microsoft Reauthentication Required",
                         tokErr.isEmpty()
                             ? QStringLiteral("Your Microsoft session has expired or was cleared (session-only mode). Please sign in again in Settings → Accounts.")
                             : tokErr,
                         ProfileInstallState::Installed);
            return;
        }
        buildIn.microsoftUuid = effAcc->minecraftUuid;
        buildIn.microsoftXuid = effAcc->xuid;
        buildIn.microsoftClientId = m_msAuthService->effectiveClientId();
        buildIn.microsoftAccessToken = accessTok;
        buildIn.microsoftOwnsJava = effAcc->ownsMinecraftJava;
        SecretStore::secureZero(accessTok);
    }

    // 3b. Optional ZeroTier / LAN Cosmetic-Only Synchronization ("Vanilla + hiko Cosmetic Support", §9-§11):
    // Strictly opt-in; never modifies official JARs, never exposes auth/session endpoints, and works alongside
    // BOTH official Microsoft authentication and local accounts!
    CosmeticSyncPeerConfig effectiveCosmeticPeer = m_pendingCosmeticPeer;
    m_pendingCosmeticPeer = CosmeticSyncPeerConfig{};
    if (!effectiveCosmeticPeer.enabled && m_activeProfileCopy.cosmeticSyncEnabled &&
        !m_activeProfileCopy.cosmeticSyncServerUrl.isEmpty() && !m_activeProfileCopy.cosmeticSyncKeyId.isEmpty() &&
        m_secretStore) {
        QByteArray secBytes;
        if (m_secretStore->loadSecret(QStringLiteral("cosmetic_peer_") + m_activeProfileCopy.id,
                                      QStringLiteral("hmac_secret"), &secBytes) && !secBytes.isEmpty()) {
            effectiveCosmeticPeer.enabled = true;
            effectiveCosmeticPeer.serverBaseUrl = m_activeProfileCopy.cosmeticSyncServerUrl;
            effectiveCosmeticPeer.pinnedCertSha256 = m_activeProfileCopy.cosmeticSyncCertFp;
            effectiveCosmeticPeer.keyId = m_activeProfileCopy.cosmeticSyncKeyId;
            effectiveCosmeticPeer.secretKey = QString::fromUtf8(secBytes);
            SecretStore::secureZero(secBytes);
        }
    }

    bool cosmeticSupportActive = false;
    if (effectiveCosmeticPeer.enabled && m_activeProfileCopy.loader == LoaderType::Vanilla) {
        const QString agentJar = CosmeticSyncBridge::locateCosmeticAgentJar();
        if (!agentJar.isEmpty()) {
            if (!m_cosmeticBridge) {
                m_cosmeticBridge = new CosmeticSyncBridge(m_paths->cacheDir() + "/cosmetic_sync/textures", this);
                connect(m_cosmeticBridge, &CosmeticSyncBridge::logMessage, this, &MinecraftLauncherService::logMessage);
            }
            QString bridgeErr;
            if (m_cosmeticBridge->start(effectiveCosmeticPeer, &bridgeErr)) {
                // Upload local player's explicit skin over pinned-TLS + HMAC-SHA256 when using a local account
                if (m_activeEffectiveConfig.accountType == AccountType::Local && m_skinService && m_accounts) {
                    const Account* effAcc = m_accounts->findById(m_activeEffectiveConfig.accountId);
                    if (!effAcc) effAcc = m_accounts->activeAccount();
                    if (effAcc && effAcc->hasExplicitSkinSelection()) {
                        const auto effSkin = m_skinService->resolveEffectiveSkin(*effAcc, m_activeProfileCopy.mcVersion);
                        QFile pf(effSkin.pngFilePath);
                        if (effSkin.hasTextureFile && pf.open(QIODevice::ReadOnly)) {
                            const QString uuid = MinecraftLaunchBuilder::offlineUuidForUsername(effAcc->username);
                            CosmeticSyncBridge::syncLocalSkinToPeer(
                                effectiveCosmeticPeer, effAcc->username, uuid, pf.readAll(), effSkin.model);
                        }
                    }
                }
                buildIn.extraJvmArguments.append(CosmeticSyncBridge::buildAgentJvmArguments(
                    agentJar, m_cosmeticBridge->port(), m_cosmeticBridge->bridgeToken()));
                cosmeticSupportActive = true;
                emit logMessage(LogSeverity::Info, "CosmeticSync",
                                QString("Vanilla + hiko Cosmetic Support active (agent=%1, bridge=127.0.0.1:%2, peer=%3).")
                                    .arg(QFileInfo(agentJar).fileName())
                                    .arg(m_cosmeticBridge->port())
                                    .arg(effectiveCosmeticPeer.serverBaseUrl));
            } else {
                emit logMessage(LogSeverity::Warning, "CosmeticSync",
                                QString("Cosmetic sync bridge could not start: %1").arg(bridgeErr));
            }
        } else {
            emit logMessage(LogSeverity::Warning, "CosmeticSync",
                            QStringLiteral("Vanilla + hiko Cosmetic Support enabled, but hiko-cosmetic-agent.jar was not found."));
        }
    }

    // 3c. Experimental Vanilla Skin Support (singleplayer local loopback authlib session — v0.5.3/v0.5.4):
    // Runs strictly when opt-in setting is enabled for a Local Vanilla profile WITHOUT Cosmetic Sync Agent.
    // Official Microsoft accounts NEVER touch VanillaSkinSessionService!
    if (!cosmeticSupportActive &&
        m_activeProfileCopy.loader == LoaderType::Vanilla &&
        m_activeEffectiveConfig.accountType == AccountType::Local &&
        m_settings && m_settings->experimentalVanillaSkins &&
        m_activeProfileCopy.customSkinMode != CustomSkinProfileMode::Disabled &&
        m_skinService && m_accounts) {
        const Account* effAcc = m_accounts->findById(m_activeEffectiveConfig.accountId);
        if (!effAcc) effAcc = m_accounts->activeAccount();
        if (effAcc && effAcc->type == AccountType::Local && effAcc->hasExplicitSkinSelection()) {
            auto effSkin = m_skinService->resolveEffectiveSkin(*effAcc, m_activeProfileCopy.mcVersion);
            if (!effSkin.hasTextureFile && effAcc->skinSource == AccountSkinSource::StandardDefault) {
                m_skinService->ensureDefaultSkinsCachedFromLocalJars();
                effSkin = m_skinService->resolveEffectiveSkin(*effAcc, m_activeProfileCopy.mcVersion);
            }
            QFile pf(effSkin.pngFilePath);
            if (effSkin.hasTextureFile && pf.open(QIODevice::ReadOnly)) {
                const QByteArray pngBytes = pf.readAll();
                QString sessErr;
                if (m_vanillaSkinSession.ensureStarted(&sessErr)) {
                    const bool useDiscovery = VanillaSkinSessionService::usesAuthlibDiscoveryProtocol(m_activeVersionMeta);
                    const QString offlineUuid = MinecraftLaunchBuilder::offlineUuidForUsername(effAcc->username);
                    const QString sha256 = m_vanillaSkinSession.registerPlayerSkin(
                        offlineUuid, effAcc->username, pngBytes, effSkin.model, useDiscovery);
                    if (!sha256.isEmpty()) {
                        QString cacheErr;
                        VanillaSkinSessionService::prepopulateAssetSkinCache(
                            buildIn.assetsRootDirectory, sha256, pngBytes, nullptr, &cacheErr);
                        buildIn.extraJvmArguments = VanillaSkinSessionService::buildJvmArguments(
                            m_vanillaSkinSession.port(), useDiscovery);
                        emit logMessage(LogSeverity::Info, "VanillaSkins",
                                        QString("Experimental Vanilla skin session active on 127.0.0.1:%1 for '%2' (%3, %4).")
                                            .arg(m_vanillaSkinSession.port())
                                            .arg(effAcc->username,
                                                 skinModelName(effSkin.model),
                                                 useDiscovery ? QStringLiteral("authlib-discovery") : QStringLiteral("authlib-custom")));
                    }
                } else {
                    emit logMessage(LogSeverity::Warning, "VanillaSkins",
                                    QString("Experimental Vanilla skin session unavailable: %1").arg(sessErr));
                }
            }
        }
    }

    const BuiltLaunchCommand built = MinecraftLaunchBuilder::buildCommand(buildIn);
    SecretStore::secureZero(buildIn.microsoftAccessToken);
    if (!built.ok) {
        failWorkflow("Launch Configuration Error", built.errorMessage, ProfileInstallState::Installed);
        return;
    }

    // Sync local custom skin into CustomSkinLoader LocalSkin (local accounts ONLY — official Microsoft accounts stay isolated! §8)
    if (m_skinService && m_accounts && m_settings && m_activeEffectiveConfig.accountType == AccountType::Local) {
        const Account* effAcc = m_accounts->findById(m_activeEffectiveConfig.accountId);
        if (!effAcc) effAcc = m_accounts->activeAccount();
        QVector<InstalledContentItem> mods;
        if (m_contentService) {
            const auto snap = m_contentService->snapshot(m_activeProfileId);
            if (snap.loaded) {
                mods = snap.mods;
            } else {
                mods = m_contentService->refreshProfileSync(m_activeProfileId, false).mods;
            }
        }
        const QString syncUrl = m_pendingSkinSyncUrl;
        const QString syncToken = m_pendingSkinSyncToken;
        m_pendingSkinSyncUrl.clear();
        m_pendingSkinSyncToken.clear();

        if (!syncUrl.isEmpty() && !syncToken.isEmpty() && effAcc && effAcc->type == AccountType::Local) {
            if (effAcc->hasExplicitSkinSelection()) {
                const auto eff = m_skinService->resolveEffectiveSkin(*effAcc, m_activeProfileCopy.mcVersion);
                QFile pf(eff.pngFilePath);
                if (eff.hasTextureFile && pf.open(QIODevice::ReadOnly)) {
                    QString pubErr;
                    if (ServerSkinSyncService::publishSkinOverHttp(syncUrl, syncToken, effAcc->id, effAcc->username,
                                                                   pf.readAll(), eff.model, 3000, nullptr, &pubErr)) {
                        emit logMessage(LogSeverity::Info, "SkinSync",
                                        QString("Published '%1' (%2) to multiplayer skin sync endpoint %3.")
                                            .arg(effAcc->username, skinModelName(eff.model), syncUrl));
                    } else {
                        emit logMessage(LogSeverity::Warning, "SkinSync",
                                        QString("Could not publish '%1' skin to %2: %3").arg(effAcc->username, syncUrl, pubErr));
                    }
                }
            } else {
                ServerSkinSyncService::removeSkinOverHttp(syncUrl, syncToken, effAcc->id, effAcc->username, 2000);
            }
        }

        QString skinNote;
        m_skinService->prepareProfileLaunchSkins(m_activeProfileCopy, effAcc, mods,
                                                 m_settings->enableCustomLocalSkins, &skinNote, syncUrl);
        if (!skinNote.isEmpty()) {
            emit logMessage(LogSeverity::Info, "Skins", skinNote);
        }
    }

    launchGameProcess(built);
}

void MinecraftLauncherService::launchGameProcess(const BuiltLaunchCommand& cmd) {
    m_recentOutputLines.clear();
    m_profileGameLogs[m_activeProfileId].clear();
    m_readinessConfirmed = false;
    m_seenLwjglOrUser = false;
    m_stopRequested = false;
    m_xmlEventLevel.clear();
    m_xmlEventThread.clear();
    m_inXmlCdata = false;
    m_launchStartUtc = QDateTime::currentDateTimeUtc();

    // Open per-profile latest.log cleanly
    closeGameLogFile();
    const QString logDir = m_paths->profileLogsDir(m_activeProfileId);
    QDir().mkpath(logDir);
    m_gameLogFile.setFileName(logDir + "/latest.log");
    if (!m_gameLogFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        emit logMessage(LogSeverity::Warning, "Minecraft", "Could not open latest.log for writing: " + m_gameLogFile.fileName());
    }

    appendGameOutputLine(QString("[hikoLauncher] Launching Minecraft %1 (%2) as %3 (Offline UUID: %4)")
                             .arg(m_activeVersionMeta.id, m_activeProfileCopy.name,
                                  m_activeEffectiveConfig.accountUsername, cmd.offlinePlayerUuid), false);
    appendGameOutputLine(QString("[hikoLauncher] Java: %1 (%2)")
                             .arg(m_activeEffectiveConfig.javaSelection.executablePath,
                                  m_activeEffectiveConfig.javaSelection.version), false);
    appendGameOutputLine(QString("[hikoLauncher] Game Directory: %1").arg(cmd.workingDirectory), false);
    appendGameOutputLine(QString("[hikoLauncher] Command (redacted): %1").arg(cmd.redactedDisplaySummary), false);

    m_gameProcess = new QProcess(this);
    m_gameProcess->setProgram(cmd.program);
    m_gameProcess->setArguments(cmd.arguments);
    m_gameProcess->setWorkingDirectory(cmd.workingDirectory);
    // Preserve full KohikoDE X11 / graphics / audio environment
    m_gameProcess->setProcessEnvironment(QProcessEnvironment::systemEnvironment());

    connect(m_gameProcess, &QProcess::started, this, [this]() {
        const qint64 pid = m_gameProcess ? m_gameProcess->processId() : 0;
        emit logMessage(LogSeverity::Info, "Minecraft",
                        QString("Minecraft game process started (PID %1) for '%2'.")
                            .arg(pid).arg(m_activeProfileCopy.name));
        emit gameProcessStarted(m_activeProfileId, pid);
    });

    connect(m_gameProcess, &QProcess::readyReadStandardOutput, this, [this]() {
        if (!m_gameProcess) return;
        const QString text = QString::fromUtf8(m_gameProcess->readAllStandardOutput());
        for (const QString& line : text.split('\n', Qt::SkipEmptyParts)) {
            appendGameOutputLine(line.trimmed(), false);
        }
    });

    connect(m_gameProcess, &QProcess::readyReadStandardError, this, [this]() {
        if (!m_gameProcess) return;
        const QString text = QString::fromUtf8(m_gameProcess->readAllStandardError());
        for (const QString& line : text.split('\n', Qt::SkipEmptyParts)) {
            appendGameOutputLine(line.trimmed(), true);
        }
    });

    connect(m_gameProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            m_readinessFallbackTimer.stop();
            const QString msg = QString("Failed to start Minecraft Java process (%1): %2")
                                    .arg(m_activeEffectiveConfig.javaSelection.executablePath,
                                         m_gameProcess ? m_gameProcess->errorString() : "unknown error");
            appendGameOutputLine("[hikoLauncher ERROR] " + msg, true);
            closeGameLogFile();
            if (m_gameProcess) {
                m_gameProcess->deleteLater();
                m_gameProcess = nullptr;
            }
            failWorkflow("Process Startup Failed", msg, ProfileInstallState::Installed);
        }
    });

    connect(m_gameProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this](int exitCode, QProcess::ExitStatus status) {
        m_readinessFallbackTimer.stop();

        // Drain any remaining stdout/stderr
        if (m_gameProcess) {
            const QString remOut = QString::fromUtf8(m_gameProcess->readAllStandardOutput());
            for (const QString& l : remOut.split('\n', Qt::SkipEmptyParts)) appendGameOutputLine(l.trimmed(), false);
            const QString remErr = QString::fromUtf8(m_gameProcess->readAllStandardError());
            for (const QString& l : remErr.split('\n', Qt::SkipEmptyParts)) appendGameOutputLine(l.trimmed(), true);
            m_gameProcess->deleteLater();
            m_gameProcess = nullptr;
        }

        const bool crashedExit = !m_stopRequested && ((status == QProcess::CrashExit) || (exitCode != 0));
        const auto report = analyzeFailureOutput(exitCode, crashedExit, m_recentOutputLines,
                                                 m_activeProfileCopy.gameDir, m_launchStartUtc);

        appendGameOutputLine(QString("[hikoLauncher] Minecraft process exited with code %1 (%2).")
                                 .arg(exitCode)
                                 .arg(report.crashed ? report.category : "Normal exit"),
                             report.crashed);
        closeGameLogFile();

        const QString finishedProfileId = m_activeProfileId;
        if (report.crashed) {
            emit logMessage(LogSeverity::Error, "Minecraft",
                            QString("Minecraft exited unexpectedly (code %1): %2 — %3")
                                .arg(exitCode).arg(report.category, report.summary));
            setPhase(LaunchWorkflowPhase::Error,
                     QString("Exited with code %1 (%2)").arg(exitCode).arg(report.category), 0, report.summary);
        } else {
            emit logMessage(LogSeverity::Info, "Minecraft",
                            QString("Minecraft (%1) exited cleanly with code %2.").arg(m_activeProfileCopy.name).arg(exitCode));
            setPhase(LaunchWorkflowPhase::Idle, "Ready", 0);
        }
        emit gameExited(finishedProfileId, report);
    });

    setPhase(LaunchWorkflowPhase::Launching, QString("Launching Minecraft %1...").arg(m_activeVersionMeta.id), 100);
    emit logMessage(LogSeverity::Info, "Minecraft",
                    QString("Starting Minecraft %1 for profile '%2' using Java %3.")
                        .arg(m_activeVersionMeta.id, m_activeProfileCopy.name,
                             m_activeEffectiveConfig.javaSelection.version));

    m_gameProcess->setProcessEnvironment(ProcessSignalGuard::cleanChildEnvironment());
    m_gameProcess->start();
}

void MinecraftLauncherService::appendGameOutputLine(const QString& rawLine, bool isStderr) {
    if (rawLine.isEmpty()) return;

    // Decode Mojang's Log4j2 XML output (from official client-1.21.2.xml) into crisp human-readable lines
    QString line = rawLine;
    QString xmlLevelOverride;
    if (line.startsWith("<log4j:Event")) {
        static const QRegularExpression rxLevel(QStringLiteral("level=\"([^\"]+)\""));
        static const QRegularExpression rxThread(QStringLiteral("thread=\"([^\"]+)\""));
        const auto ml = rxLevel.match(line);
        const auto mt = rxThread.match(line);
        m_xmlEventLevel = ml.hasMatch() ? ml.captured(1) : QString("INFO");
        m_xmlEventThread = mt.hasMatch() ? mt.captured(1) : QString("main");
        return;
    }
    if (line == "</log4j:Event>") {
        m_xmlEventLevel.clear();
        m_xmlEventThread.clear();
        m_inXmlCdata = false;
        return;
    }
    if (line == "</log4j:Message>" || line == "</log4j:Throwable>" || line == "]]></log4j:Message>" || line == "]]></log4j:Throwable>") {
        m_inXmlCdata = false;
        return;
    }
    if (line.contains("<log4j:Message><![CDATA[") || line.contains("<log4j:Throwable><![CDATA[")) {
        const int idx = line.indexOf("<![CDATA[");
        QString body = line.mid(idx + 9);
        const int endIdx = body.indexOf("]]></log4j:");
        if (endIdx >= 0) {
            body = body.left(endIdx);
            m_inXmlCdata = false;
        } else {
            m_inXmlCdata = true;
        }
        body = body.trimmed();
        if (body.isEmpty()) return;
        xmlLevelOverride = m_xmlEventLevel;
        if (!m_xmlEventThread.isEmpty() && !m_xmlEventLevel.isEmpty()) {
            line = QString("[%1/%2] %3").arg(m_xmlEventThread, m_xmlEventLevel, body);
        } else {
            line = body;
        }
    } else if (m_inXmlCdata) {
        const int endIdx = line.indexOf("]]></log4j:");
        if (endIdx >= 0) {
            line = line.left(endIdx).trimmed();
            m_inXmlCdata = false;
        }
        if (line.isEmpty()) return;
        xmlLevelOverride = m_xmlEventLevel;
    }

    if (m_gameLogFile.isOpen()) {
        m_gameLogFile.write((line + "\n").toUtf8());
        m_gameLogFile.flush();
    }

    LogSeverity sev = isStderr ? LogSeverity::Warning : LogSeverity::Info;
    if (xmlLevelOverride.compare("ERROR", Qt::CaseInsensitive) == 0 ||
        xmlLevelOverride.compare("FATAL", Qt::CaseInsensitive) == 0 ||
        line.contains("/ERROR]", Qt::CaseInsensitive) || line.contains("Exception", Qt::CaseInsensitive) ||
        line.contains("FATAL", Qt::CaseInsensitive)) {
        sev = LogSeverity::Error;
    } else if (xmlLevelOverride.compare("WARN", Qt::CaseInsensitive) == 0 ||
               line.contains("/WARN]", Qt::CaseInsensitive)) {
        sev = LogSeverity::Warning;
    }

    LogEntry entry{nowTimeOnly(), sev, "Minecraft", line};
    auto& buf = m_profileGameLogs[m_activeProfileId];
    if (buf.size() >= 1500) buf.removeFirst();
    buf.push_back(entry);

    if (m_recentOutputLines.size() >= 250) m_recentOutputLines.removeFirst();
    m_recentOutputLines.push_back(line);

    emit gameLogAdded(m_activeProfileId, entry);

    // Observe real Minecraft runtime readiness signals (never mark Running just because QProcess started!)
    if (!m_readinessConfirmed && m_phase == LaunchWorkflowPhase::Launching) {
        if (!m_seenLwjglOrUser &&
            (line.contains("LWJGL Version", Qt::CaseInsensitive) ||
             line.contains("Setting user:", Qt::CaseInsensitive) ||
             line.contains("Backend library: LWJGL", Qt::CaseInsensitive))) {
            m_seenLwjglOrUser = true;
            m_readinessFallbackTimer.start(15000);
        }
        if (line.contains("OpenAL initialized", Qt::CaseInsensitive) ||
            line.contains("Sound engine started", Qt::CaseInsensitive) ||
            (line.contains("Created:", Qt::CaseInsensitive) && line.contains("atlas", Qt::CaseInsensitive))) {
            confirmGameReady();
        }
    }
}

void MinecraftLauncherService::confirmGameReady() {
    if (m_readinessConfirmed) return;
    m_readinessConfirmed = true;
    m_readinessFallbackTimer.stop();

    // Update last_played_at ONLY after a real successful launch is confirmed (§15)
    if (m_profiles && !m_activeProfileId.isEmpty()) {
        m_profiles->markProfileLastPlayed(m_activeProfileId);
    }

    setPhase(LaunchWorkflowPhase::Running,
             QString("Running Minecraft %1").arg(m_activeVersionMeta.id), 100);
    emit logMessage(LogSeverity::Info, "Minecraft",
                    QString("Minecraft %1 runtime initialized cleanly for '%2'.")
                        .arg(m_activeVersionMeta.id, m_activeProfileCopy.name));
    emit gameReadyConfirmed(m_activeProfileId);
}

void MinecraftLauncherService::cancelActiveOperation() {
    if (!isBusy() && !m_metaGet && !m_downloader.isRunning()) return;
    m_cancelled = true;
    m_readinessFallbackTimer.stop();
    if (m_metaGet) {
        RetryingHttpGet* g = m_metaGet;
        m_metaGet = nullptr;
        g->cancel();
        g->deleteLater();
    }
    if (m_loaderMeta) {
        m_loaderMeta->cancelPendingOverlayRequest();
    }
    if (m_downloader.isRunning()) {
        m_downloader.cancel();
    }
    if (m_forgeProcessor.isRunning()) {
        m_forgeProcessor.cancel();
    }
    if (m_phase != LaunchWorkflowPhase::Running && m_phase != LaunchWorkflowPhase::Launching) {
        setPhase(LaunchWorkflowPhase::Idle, "Ready", 0);
    }
}

void MinecraftLauncherService::stopRunningGame(bool forceKill) {
    if (!m_gameProcess) return;
    m_stopRequested = true;
    const qint64 pid = m_gameProcess->processId();
    if (forceKill) {
        if (pid > 0) {
            QProcess::execute("pkill", {"-KILL", "-P", QString::number(pid)});
        }
        m_gameProcess->kill();
    } else {
        // Also signal wrapped child processes (e.g. when launched via gamemoderun/mangohud)
        if (pid > 0) {
            QProcess::execute("pkill", {"-TERM", "-P", QString::number(pid)});
        }
        m_gameProcess->terminate();
        QPointer<QProcess> proc = m_gameProcess;
        QTimer::singleShot(4500, this, [proc, pid]() {
            if (proc && proc->state() != QProcess::NotRunning) {
                if (pid > 0) {
                    QProcess::execute("pkill", {"-KILL", "-P", QString::number(pid)});
                }
                proc->kill();
            }
        });
    }
}

void MinecraftLauncherService::setPhase(LaunchWorkflowPhase phase,
                                        const QString& statusText,
                                        int percent,
                                        const QString& detail) {
    m_phase = phase;
    m_progress.phase = phase;
    m_progress.profileId = m_activeProfileId;
    m_progress.profileName = m_activeProfileCopy.name;
    m_progress.statusText = statusText;
    m_progress.percent = percent;
    m_progress.detailText = detail;
    emit progressChanged(m_progress);
}

void MinecraftLauncherService::failWorkflow(const QString& title,
                                            const QString& message,
                                            ProfileInstallState newState) {
    if (m_profiles && !m_activeProfileId.isEmpty()) {
        m_profiles->setProfileInstallState(m_activeProfileId, newState, true);
    }
    setPhase(LaunchWorkflowPhase::Error, title, 0, message);
    emit logMessage(LogSeverity::Error, "Launcher", title + ": " + message);
    emit operationFailed(m_activeProfileId, title, message);
}

void MinecraftLauncherService::closeGameLogFile() {
    if (m_gameLogFile.isOpen()) {
        m_gameLogFile.flush();
        m_gameLogFile.close();
    }
}

CrashDiagnosticReport MinecraftLauncherService::analyzeFailureOutput(int exitCode,
                                                                     bool crashedExit,
                                                                     const QStringList& recentLines,
                                                                     const QString& gameDir,
                                                                     const QDateTime& launchStartedUtc) {
    CrashDiagnosticReport rep;
    rep.exitCode = exitCode;
    rep.crashed = crashedExit;

    // Look for a newly created official Minecraft crash report in <gameDir>/crash-reports/
    if (!gameDir.isEmpty()) {
        QDir crDir(gameDir + "/crash-reports");
        if (crDir.exists()) {
            const auto files = crDir.entryInfoList(QDir::Files, QDir::Time);
            if (!files.isEmpty()) {
                const QFileInfo& newest = files.first();
                if (!launchStartedUtc.isValid() || newest.lastModified().toUTC() >= launchStartedUtc.addSecs(-5)) {
                    rep.crashReportPath = newest.absoluteFilePath();
                }
            }
        }
    }

    if (!crashedExit) {
        rep.category = "Normal Exit";
        rep.summary = "Minecraft closed cleanly.";
        return rep;
    }

    const QString joined = recentLines.join('\n');
    const QString tail = recentLines.mid(qMax(0, recentLines.size() - 20)).join('\n');
    rep.technicalDetails = tail;

    if (joined.contains("UnsupportedClassVersionError", Qt::CaseInsensitive) ||
        joined.contains("has been compiled by a more recent version of the Java Runtime", Qt::CaseInsensitive)) {
        rep.category = "Incorrect Java Version";
        rep.summary = "The selected Java runtime is too old or incompatible for this Minecraft version. "
                      "Enable Automatic Java Selection or choose the required Java major version.";
    } else if (joined.contains("Unrecognized VM option", Qt::CaseInsensitive) ||
               joined.contains("Unrecognized option:", Qt::CaseInsensitive) ||
               joined.contains("Could not create the Java Virtual Machine", Qt::CaseInsensitive)) {
        rep.category = "Invalid JVM Arguments";
        rep.summary = "Java rejected one or more configured JVM arguments. Check Global or Profile Launch Arguments.";
    } else if (joined.contains("OutOfMemoryError", Qt::CaseInsensitive) ||
               joined.contains("Could not reserve enough space", Qt::CaseInsensitive)) {
        rep.category = "Insufficient Heap Allocation";
        rep.summary = "Minecraft ran out of Java heap memory or the system could not allocate the configured -Xmx heap. "
                      "Adjust Minimum/Maximum RAM in Profile Java & Memory settings.";
    } else if (joined.contains("UnsatisfiedLinkError", Qt::CaseInsensitive) ||
               joined.contains("Failed to locate library", Qt::CaseInsensitive)) {
        rep.category = "Missing Native Libraries";
        rep.summary = "Required native shared libraries (LWJGL/OpenAL/GLFW) could not be loaded. Run Verify / Repair Files.";
    } else if (joined.contains("GLFW error", Qt::CaseInsensitive) ||
               joined.contains("GLX", Qt::CaseInsensitive) ||
               joined.contains("Unable to initialize OpenGL", Qt::CaseInsensitive) ||
               joined.contains("Cannot open display", Qt::CaseInsensitive) ||
               joined.contains("Failed to create window", Qt::CaseInsensitive)) {
        rep.category = "Graphics Initialization Failure";
        rep.summary = "Minecraft failed to initialize OpenGL / GLFW display context under the current graphical session.";
    } else if (joined.contains("Incompatible mods found", Qt::CaseInsensitive) ||
               joined.contains("Mod resolution failed", Qt::CaseInsensitive) ||
               joined.contains("Missing or unsupported mandatory dependencies", Qt::CaseInsensitive) ||
               joined.contains("requires version", Qt::CaseInsensitive)) {
        rep.category = "Incompatible or Missing Mod Dependencies";
        rep.summary = "The mod loader detected missing dependencies or incompatible mods in the profile's mods/ folder. "
                      "Check Profile Logs for exact mod IDs and versions; your mods were not modified.";
    } else if (joined.contains("MixinApplyError", Qt::CaseInsensitive) ||
               joined.contains("MixinTransformerError", Qt::CaseInsensitive) ||
               joined.contains("ModLoadingException", Qt::CaseInsensitive) ||
               (joined.contains("FabricLoader", Qt::CaseInsensitive) && joined.contains("Uncaught exception", Qt::CaseInsensitive))) {
        rep.category = "Mod Loader / Mod Startup Failure";
        rep.summary = "A mod or Mixin failed during mod loader initialization. Inspect Profile Logs for the offending mod; "
                      "your installed mods remain untouched.";
    } else if (joined.contains("NoClassDefFoundError", Qt::CaseInsensitive) ||
               joined.contains("ClassNotFoundException", Qt::CaseInsensitive)) {
        rep.category = "Missing Libraries";
        rep.summary = "A required Java library or class was missing from the classpath. Run Verify / Repair Files.";
    } else if (joined.contains("ZipException", Qt::CaseInsensitive) ||
               joined.contains("Invalid CEN header", Qt::CaseInsensitive) ||
               joined.contains("VerifyError", Qt::CaseInsensitive)) {
        rep.category = "Corrupted Game Files";
        rep.summary = "A game JAR or library archive appears corrupted. Run Verify / Repair Files to re-download damaged files.";
    } else if (joined.contains("UnknownHostException", Qt::CaseInsensitive) ||
               joined.contains("ConnectException", Qt::CaseInsensitive)) {
        rep.category = "Network Failure";
        rep.summary = "A network error occurred during execution.";
    } else {
        rep.category = "Unexpected Process Exit";
        rep.summary = QString("Minecraft terminated unexpectedly with exit code %1. Inspect Profile Logs%2 for technical details.")
                          .arg(exitCode)
                          .arg(rep.crashReportPath.isEmpty() ? "" : (" and crash report (" + QFileInfo(rep.crashReportPath).fileName() + ")"));
    }
    return rep;
}

} // namespace hiko
