#include "AppState.h"
#include "MockData.h"

#include <QDateTime>
#include <QSettings>
#include <QUuid>
#include <cmath>

namespace hiko {

static QString nowTimeStr() {
    return QDateTime::currentDateTime().toString("HH:mm:ss");
}

static QString makeId(const QString& prefix) {
    return prefix + "-" + QUuid::createUuid().toString(QUuid::Id128).left(8);
}

AppState::AppState(const QString& customDataRoot, bool autoFetchMetadata, QObject* parent)
    : QObject(parent),
      m_useIsolatedSettingsFile(!customDataRoot.trimmed().isEmpty()),
      m_paths(customDataRoot),
      m_profileRepo(&m_database, &m_paths, this),
      m_accountRepo(&m_database, &m_paths, this),
      m_versionService(&m_database, &m_paths, this),
      m_loaderMetaService(&m_paths, this),
      m_javaService(&m_database, &m_paths, this),
      m_javaInstaller(&m_paths, &m_javaService, this),
      m_launcherService(&m_paths, &m_profileRepo, &m_accountRepo, &m_versionService,
                        &m_loaderMetaService, &m_javaService, &m_settings, &m_systemInfo, this),
      m_contentService(&m_database, &m_paths, &m_profileRepo, &m_launcherService, this) {
    m_systemInfo = MockData::probeSystemReadOnly();

    // Remaining prototype mock subsystems (catalog, presets, servers, backups)
    // Note: m_tasks now reflects REAL active Minecraft downloads (starts honestly empty!)
    m_contentProjects = MockData::createContentProjects();
    m_providers = MockData::createProviders();
    m_templates = MockData::createTemplates();
    m_backups = MockData::createBackups();
    m_logs = MockData::createInitialLogs();

    // Populate real resolved XDG storage paths & safe memory defaults from actual system RAM
    m_settings.dataDir = m_paths.rootDir();
    m_settings.instancesDir = m_paths.profilesDir();
    m_settings.serversDir = m_paths.serversDir();
    m_settings.backupDir = m_paths.backupsDir();
    m_settings.downloadDir = m_paths.cacheDir();
    const auto memRec = LaunchConfig::computeRecommendedMemory(m_systemInfo.totalRamMb, m_systemInfo.availableRamMb);
    m_settings.globalMinRamMb = memRec.recommendedMinMb;
    m_settings.globalMaxRamMb = memRec.recommendedMaxMb;
    m_settings.useGameMode = m_systemInfo.hasGameMode;
    m_settings.useMangoHud = false;
    m_settings.zeroTierEnabled = m_systemInfo.hasZeroTier;

    // Forward logs & change signals from real services
    connect(&m_profileRepo, &ProfileRepository::logMessage, this, &AppState::addLog);
    connect(&m_accountRepo, &AccountRepository::logMessage, this, &AppState::addLog);
    connect(&m_versionService, &MinecraftVersionService::logMessage, this, &AppState::addLog);
    connect(&m_loaderMetaService, &LoaderMetadataService::logMessage, this, &AppState::addLog);
    connect(&m_javaService, &JavaRuntimeService::logMessage, this, &AppState::addLog);
    connect(&m_javaInstaller, &JavaInstallerService::logMessage, this, &AppState::addLog);
    connect(&m_launcherService, &MinecraftLauncherService::logMessage, this, &AppState::addLog);
    connect(&m_contentService, &InstalledContentService::logMessage, this, &AppState::addLog);
    connect(&m_contentService, &InstalledContentService::profileContentChanged,
            this, &AppState::installedContentChanged);
    connect(&m_launcherService, &MinecraftLauncherService::gameExited, this, [this](const QString& pid, const CrashDiagnosticReport&) {
        if (!pid.isEmpty()) m_contentService.refreshProfileAsync(pid);
    });
    connect(&m_launcherService, &MinecraftLauncherService::gameLogAdded, this, [this](const QString&, const LogEntry& entry) {
        if (m_logs.size() >= 2000) m_logs.removeFirst();
        m_logs.push_back(entry);
        emit logsChanged();
    });
    connect(&m_launcherService, &MinecraftLauncherService::progressChanged, this, [this](const LaunchProgressInfo& info) {
        switch (info.phase) {
            case LaunchWorkflowPhase::Idle: m_launchPhase = LaunchPhase::Idle; break;
            case LaunchWorkflowPhase::Checking:
            case LaunchWorkflowPhase::WaitingForJava:
            case LaunchWorkflowPhase::Downloading:
            case LaunchWorkflowPhase::DownloadingLoader:
            case LaunchWorkflowPhase::PreparingInstaller:
            case LaunchWorkflowPhase::ProcessingLoader:
            case LaunchWorkflowPhase::Verifying:
            case LaunchWorkflowPhase::Preparing: m_launchPhase = LaunchPhase::Preparing; break;
            case LaunchWorkflowPhase::Launching: m_launchPhase = LaunchPhase::Launching; break;
            case LaunchWorkflowPhase::Running: m_launchPhase = LaunchPhase::Running; break;
            case LaunchWorkflowPhase::Error: m_launchPhase = LaunchPhase::Error; break;
        }
        m_launchProgress = info.percent;
        m_launchStatusText = info.statusText;
        m_launchErrorText = (info.phase == LaunchWorkflowPhase::Error) ? info.detailText : QString();

        // Reflect active Minecraft downloads in the existing compact DownloadsManagerDialog task queue
        auto upsertTask = [&](TaskState tState, const QString& errText = QString()) {
            TaskItem* existing = nullptr;
            for (auto& t : m_tasks) {
                if (t.id == "task-mc-install") { existing = &t; break; }
            }
            if (!existing) {
                TaskItem item;
                item.id = "task-mc-install";
                item.category = "Install";
                m_tasks.prepend(item);
                existing = &m_tasks.first();
            }
            existing->title = QString("Minecraft %1 Files").arg(info.profileName);
            existing->targetName = info.profileName;
            existing->state = tState;
            existing->progress = info.percent;
            existing->downloadedText = QString("%1 MB").arg(info.downloadedBytes / (1024.0 * 1024.0), 0, 'f', 1);
            existing->totalText = info.totalBytes > 0
                                      ? QString("%1 MB").arg(info.totalBytes / (1024.0 * 1024.0), 0, 'f', 1)
                                      : QString("%1 files").arg(info.totalFiles);
            existing->speedText = (tState == TaskState::Active && info.bytesPerSecond > 1024.0)
                                      ? QString("%1 MB/s").arg(info.bytesPerSecond / (1024.0 * 1024.0), 0, 'f', 1)
                                      : (tState == TaskState::Completed ? "Done" : "—");
            if (tState == TaskState::Active && info.etaSeconds >= 0) {
                const int m = info.etaSeconds / 60;
                const int s = info.etaSeconds % 60;
                existing->etaText = QString("%1:%2").arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
            } else {
                existing->etaText = (tState == TaskState::Completed) ? "00:00" : "—";
            }
            existing->errorDetails = errText;
            emit tasksChanged();
        };

        if (info.phase == LaunchWorkflowPhase::Checking || info.phase == LaunchWorkflowPhase::Downloading ||
            info.phase == LaunchWorkflowPhase::DownloadingLoader || info.phase == LaunchWorkflowPhase::PreparingInstaller ||
            info.phase == LaunchWorkflowPhase::ProcessingLoader || info.phase == LaunchWorkflowPhase::Verifying ||
            info.phase == LaunchWorkflowPhase::Preparing) {
            upsertTask(TaskState::Active);
        } else if (info.phase == LaunchWorkflowPhase::Launching || info.phase == LaunchWorkflowPhase::Running) {
            for (const auto& t : m_tasks) {
                if (t.id == "task-mc-install" && t.state == TaskState::Active) {
                    upsertTask(TaskState::Completed);
                    break;
                }
            }
        } else if (info.phase == LaunchWorkflowPhase::Error) {
            for (const auto& t : m_tasks) {
                if (t.id == "task-mc-install" && t.state == TaskState::Active) {
                    upsertTask(TaskState::Failed, info.detailText);
                    break;
                }
            }
        } else if (info.phase == LaunchWorkflowPhase::Idle) {
            for (const auto& t : m_tasks) {
                if (t.id == "task-mc-install" && t.state == TaskState::Active) {
                    upsertTask(info.percent >= 100 ? TaskState::Completed : TaskState::Cancelled);
                    break;
                }
            }
        }
        emit launchStateChanged();
    });
    connect(&m_profileRepo, &ProfileRepository::profilesChanged, this, &AppState::targetsChanged);
    connect(&m_accountRepo, &AccountRepository::accountsChanged, this, &AppState::accountsChanged);
    connect(&m_javaService, &JavaRuntimeService::runtimesChanged, this, &AppState::javaRuntimesChanged);

    // 1. Load UI & global launch preferences from QSettings (isolated when --data-dir is used)
    loadSettings();
    m_launcherService.setOfflineMode(m_offlineMode);

    // 2. Open authoritative SQLite database (v1 -> v2 migration preserves all existing profiles!)
    if (!m_database.open(m_paths.databaseFilePath(), &m_databaseError)) {
        addLog(LogSeverity::Error, "Database", m_databaseError);
    } else {
        addLog(LogSeverity::Info, "Database",
               QString("Opened SQLite database '%1' (schema v%2).")
                   .arg(m_database.databasePath()).arg(m_database.schemaVersion()));

        // Load real persistent profiles (empty on clean first startup — never seeds fake profiles!)
        QString loadErr;
        if (!m_profileRepo.loadAll(&loadErr)) {
            addLog(LogSeverity::Error, "Profiles", loadErr);
        } else {
            addLog(LogSeverity::Info, "Profiles",
                   QString("Loaded %1 persistent profile(s) from SQLite.").arg(m_profileRepo.profiles().size()));
        }

        // Load real persistent local accounts (empty on clean first startup — never seeds fake accounts!)
        QString accErr;
        if (!m_accountRepo.loadAll(&accErr)) {
            addLog(LogSeverity::Error, "Accounts", accErr);
        } else {
            addLog(LogSeverity::Info, "Accounts",
                   QString("Loaded %1 persistent account(s) from SQLite.").arg(m_accountRepo.accounts().size()));
        }

        // Load cached Java runtimes from SQLite immediately (non-blocking)
        m_javaService.applyDefaultFlag(m_settings.defaultJavaPath);
        m_javaService.loadFromDatabase();
        m_javaService.applyDefaultFlag(m_settings.defaultJavaPath);

        // Restore persisted independent profile selections from SQLite app_relations
        const QString savedLaunch = m_database.getRelationValue("selected_launch_profile_id");
        if (!savedLaunch.isEmpty() && m_profileRepo.findById(savedLaunch)) {
            m_selectedTargetId = savedLaunch;
        } else if (!m_profileRepo.profiles().isEmpty()) {
            m_selectedTargetId = m_profileRepo.profiles().first().id;
        }

        const QString savedBrowse = m_database.getRelationValue("selected_browse_profile_id");
        if (!savedBrowse.isEmpty() && m_profileRepo.findById(savedBrowse)) {
            m_browseTargetId = savedBrowse;
        } else {
            m_browseTargetId = m_selectedTargetId;
        }

        // Watch & asynchronously scan active Home and Browse profiles for real local content
        m_contentService.syncWatchedProfiles({m_selectedTargetId, m_browseTargetId});
    }

    // 2b. Initialize real Unified Content Browser, Providers, Cache & Installer (Milestone 3.0)
    // Constructed after m_database.open() so persisted provider_configs & SQLite v4 cache load immediately.
    m_browserManager = std::make_unique<ContentBrowserManager>(&m_database, &m_paths, &m_profileRepo, &m_contentService, this);
    m_browserManager->setOfflineMode(m_offlineMode);
    m_updateService = std::make_unique<ContentUpdateService>(&m_database, &m_profileRepo, &m_contentService, m_browserManager.get(), this);
    connect(m_updateService.get(), &ContentUpdateService::logMessage, this, &AppState::addLog);
    m_modpackService = std::make_unique<ModpackService>(&m_database, &m_paths, &m_profileRepo, &m_contentService, m_browserManager.get(), this);
    connect(m_modpackService.get(), &ModpackService::logMessage, this, &AppState::addLog);
    m_modpackService->recoverInterruptedModpackInstalls();
    m_presetService = std::make_unique<PresetService>(&m_database, &m_paths, &m_profileRepo, &m_contentService, m_updateService.get(), m_browserManager.get(), this);
    connect(m_presetService.get(), &PresetService::logMessage, this, &AppState::addLog);
    connect(m_presetService.get(), &PresetService::presetsChanged, this, &AppState::templatesChanged);

    m_skinService = std::make_unique<LocalSkinService>(&m_paths, &m_accountRepo, this);
    connect(m_skinService.get(), &LocalSkinService::logMessage, this, &AppState::addLog);
    connect(m_skinService.get(), &LocalSkinService::defaultSkinsUpdated, this, [this](int) {
        emit accountsChanged();
    });
    connect(&m_launcherService, &MinecraftLauncherService::progressChanged, this, [this](const LaunchProgressInfo& info) {
        if ((info.phase == LaunchWorkflowPhase::Launching || info.phase == LaunchWorkflowPhase::Running)
            && m_skinService && m_skinService->availableDefaultSkinCount() < 18) {
            m_skinService->ensureDefaultSkinsCachedFromLocalJars();
        }
    });
    m_launcherService.setLocalSkinIntegration(m_skinService.get(), &m_contentService);
    m_skinService->cleanupOrphanedSkins();
    m_skinService->ensureDefaultSkinsCachedFromLocalJars();

    // 2c. Real Dedicated Local Minecraft Server Subsystem (Milestone 4.0B)
    m_serverRepo = std::make_unique<ServerRepository>(&m_database, &m_paths, this);
    connect(m_serverRepo.get(), &ServerRepository::logMessage, this, &AppState::addLog);
    connect(m_serverRepo.get(), &ServerRepository::serversChanged, this, &AppState::serversChanged);
    if (m_database.isOpen()) {
        QString srvErr;
        if (!m_serverRepo->loadAll(&srvErr)) {
            addLog(LogSeverity::Error, "Servers", srvErr);
        } else {
            addLog(LogSeverity::Info, "Servers",
                   QString("Loaded %1 persistent local dedicated server(s) from SQLite.")
                       .arg(m_serverRepo->servers().size()));
        }
    }
    m_serverInstaller = std::make_unique<ServerInstallerService>(
        &m_paths, m_serverRepo.get(), &m_versionService, &m_loaderMetaService, &m_javaService, &m_settings, this);
    connect(m_serverInstaller.get(), &ServerInstallerService::logMessage, this, &AppState::addLog);
    m_serverProcessManager = std::make_unique<ServerProcessManager>(
        &m_paths, m_serverRepo.get(), m_serverInstaller.get(), &m_versionService, &m_javaService,
        &m_settings, &m_systemInfo, this);
    m_serverMetricsService = std::make_unique<ServerMetricsService>(
        m_serverRepo.get(), m_serverProcessManager.get(), this);
    m_serverSupervisorClient = std::make_unique<ServerSupervisorClient>(&m_paths, this);
    connect(m_serverSupervisorClient.get(), &ServerSupervisorClient::logMessage, this, &AppState::addLog);
    connect(m_serverSupervisorClient.get(), &ServerSupervisorClient::remoteMetricsReceived,
            this, [this](const QString&, const ServerMetricsSnapshot& snap,
                         bool hasHistory, const QVector<ServerMetricPoint>& hist) {
                if (m_serverMetricsService) {
                    m_serverMetricsService->applyRemoteSnapshot(snap, hasHistory ? &hist : nullptr);
                }
            });
    connect(m_serverSupervisorClient.get(), &ServerSupervisorClient::connectedToSupervisor,
            this, [this](qint64, int) {
        if (m_backupService) {
            m_backupService->recoverInterruptedBackups();
        }
        emit serversChanged();
    });
    connect(m_serverSupervisorClient.get(), &ServerSupervisorClient::disconnectedFromSupervisor,
            this, [this](bool) { emit serversChanged(); });
    m_serverProcessManager->setSupervisorClient(m_serverSupervisorClient.get());

    // Initialize native Backup & Recovery service + recover any interrupted backup/restore journals (Milestone 5.0B / 5.1B)
    m_backupService = std::make_unique<BackupService>(
        &m_database, &m_paths, &m_profileRepo, m_serverRepo.get(), m_serverProcessManager.get(), &m_settings, this);
    m_backupService->setProfileRunningChecker([this](const QString& profileId) {
        return m_launcherService.isProfileLockedByRunningClient(profileId);
    });
    connect(m_backupService.get(), &BackupService::logMessage, this, &AppState::addLog);
    connect(m_backupService.get(), &BackupService::backupsChanged, this, &AppState::backupsChanged);
    if (m_database.isOpen()) {
        m_backupService->loadCatalog();
    }
    m_backupService->recoverInterruptedBackups();

    // Initialize secure Ed25519 launcher updater + recover/confirm post-update startup health (Milestone 5.0C)
    m_launcherUpdateService = std::make_unique<LauncherUpdateService>(
        &m_paths, m_backupService.get(), m_serverProcessManager.get(), &m_settings, this);
    connect(m_launcherUpdateService.get(), &LauncherUpdateService::logMessage, this, &AppState::addLog);
    m_launcherUpdateService->recoverInterruptedUpdateOnStartup();
    m_launcherUpdateService->confirmPostUpdateStartupHealthy();

    // Opt-in scheduled backups timer (fires only when user explicitly enables autoBackupEnabled, §14)
    m_scheduledBackupTimer.setInterval(15 * 60 * 1000); // Check every 15 min when enabled (0 overhead when disabled)
    connect(&m_scheduledBackupTimer, &QTimer::timeout, this, [this]() {
        if (!m_settings.backups.autoBackupEnabled || !m_backupService) return;
        const qint64 freqSecs = qMax(3600, m_settings.backups.frequencyHours * 3600);
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const QString lastIso = m_database.getMetadataValue("last_scheduled_backup_utc");
        const QDateTime lastDt = QDateTime::fromString(lastIso, Qt::ISODate);
        if (lastDt.isValid() && lastDt.secsTo(now) < freqSecs) return;
        m_database.setMetadataValue("last_scheduled_backup_utc", now.toString(Qt::ISODate));
        // Back up active dedicated servers (live coordinated) and/or selected profile
        for (const auto& s : m_serverRepo->servers()) {
            if (m_serverProcessManager->serverState(s.id) == DedicatedServerState::Running) {
                BackupCreateRequest br;
                br.scope = BackupScope::DedicatedServer;
                br.targetId = s.id;
                br.triggerReason = "scheduled";
                m_backupService->createBackupSync(br);
            }
        }
    });
    if (m_settings.backups.autoBackupEnabled) {
        m_scheduledBackupTimer.start();
    }

    // Discover & reconnect seamlessly to any already-running hikoServerSupervisor for this dataRoot (§13)
    m_serverSupervisorClient->connectToExisting(600);

    connect(m_serverProcessManager.get(), &ServerProcessManager::logMessage, this, &AppState::addLog);
    connect(m_serverProcessManager.get(), &ServerProcessManager::serverProcessStarted,
            this, [this](const QString& sid, qint64 pid, quint64 startTicks) {
                if (!m_serverMetricsService || !m_serverRepo) return;
                const auto* rec = m_serverRepo->findById(sid);
                int maxPlayers = 10;
                QString bindIp = rec ? rec->bindAddress : QStringLiteral("127.0.0.1");
                int port = rec ? rec->port : 25565;
                if (rec) {
                    ServerPropertiesDocument doc;
                    if (ServerConfigService::loadPropertiesFile(rec->runtimeDir, &doc)) {
                        const auto cfg = doc.toConfig();
                        maxPlayers = cfg.maxPlayers;
                        if (!cfg.serverIp.isEmpty()) bindIp = cfg.serverIp;
                        if (cfg.serverPort > 0) port = cfg.serverPort;
                    }
                }
                m_serverMetricsService->trackServerProcess(
                    sid, pid, startTicks, DedicatedServerState::Starting,
                    rec ? rec->minRamMb : 1024, rec ? rec->maxRamMb : 2048,
                    maxPlayers, bindIp, port, rec ? rec->runtimeDir : QString(), false);
            });
    connect(m_serverProcessManager.get(), &ServerProcessManager::serverStateChanged,
            this, [this](const QString& sid, DedicatedServerState st, const QString&) {
                if (m_serverMetricsService) m_serverMetricsService->updateServerState(sid, st);
                emit serversChanged();
            });
    connect(m_serverProcessManager.get(), &ServerProcessManager::consoleLineAdded,
            this, [this](const QString& sid, const ServerConsoleLine& line) {
                if (m_serverMetricsService) m_serverMetricsService->ingestConsoleLine(sid, line.text);
            });
    connect(m_serverProcessManager.get(), &ServerProcessManager::serverStopped,
            this, [this](const QString& sid, int, bool crashed) {
                if (m_serverMetricsService) {
                    m_serverMetricsService->untrackServerProcess(
                        sid, crashed ? DedicatedServerState::Failed : DedicatedServerState::Stopped);
                }
            });
    connect(m_serverMetricsService.get(), &ServerMetricsService::metricsTickCompleted,
            this, [this]() {
                recordServerResourceSample(false);
            });
    connect(m_serverMetricsService.get(), &ServerMetricsService::serverMetricsUpdated,
            this, [this](const QString&, const ServerMetricsSnapshot&) {
                emit serverMetricsUpdated();
            });

    // Keep simultaneous client + server RAM headroom warning accurate (§9)
    auto refreshClientRamBudget = [this]() {
        if (!m_serverMetricsService) return;
        int totalClientMaxMb = 0;
        for (const QString& pid : m_launcherService.runningGameProfileIds()) {
            if (const auto* prof = m_profileRepo.findById(pid)) {
                totalClientMaxMb += prof->useGlobalMemory ? m_settings.globalMaxRamMb : prof->maxRamMb;
            }
        }
        m_serverMetricsService->setRunningClientRamMb(totalClientMaxMb);
    };
    connect(&m_launcherService, &MinecraftLauncherService::gameProcessStarted, this,
            [refreshClientRamBudget](const QString&, qint64) { refreshClientRamBudget(); });
    connect(&m_launcherService, &MinecraftLauncherService::gameExited, this,
            [refreshClientRamBudget](const QString&, const CrashDiagnosticReport&) { refreshClientRamBudget(); });

    m_serverCompatService = std::make_unique<ServerCompatibilityService>(
        &m_paths, m_browserManager.get(), &m_contentService, m_serverProcessManager.get(), this);
    {
        QStringList recMsgs;
        if (ServerCompatibilityService::recoverInterruptedServerTransactions(m_paths, &recMsgs) > 0) {
            for (const QString& m : recMsgs) addLog(LogSeverity::Warning, "Servers", m);
        }
    }
    connect(m_modpackService.get(), &ModpackService::modpackInstallProgress, this,
            [this](const QString& statusText, int percent, const DownloadBatchProgress& prog) {
                TaskItem* existing = nullptr;
                for (auto& t : m_tasks) {
                    if (t.id == "task-modpack-install") { existing = &t; break; }
                }
                if (!existing) {
                    TaskItem item;
                    item.id = "task-modpack-install";
                    item.category = "Modpack";
                    m_tasks.prepend(item);
                    existing = &m_tasks.first();
                }
                existing->title = statusText;
                existing->targetName = "Modpack";
                existing->state = TaskState::Active;
                existing->progress = percent;
                existing->downloadedText = QString("%1 MB").arg(prog.downloadedBytes / (1024.0 * 1024.0), 0, 'f', 2);
                existing->totalText = prog.totalBytes > 0
                                          ? QString("%1 MB").arg(prog.totalBytes / (1024.0 * 1024.0), 0, 'f', 2)
                                          : QString("%1 files").arg(prog.totalFiles);
                existing->speedText = prog.bytesPerSecond > 1024.0
                                          ? QString("%1 MB/s").arg(prog.bytesPerSecond / (1024.0 * 1024.0), 0, 'f', 2)
                                          : "Installing...";
                existing->etaText = "—";
                existing->errorDetails.clear();
                emit tasksChanged();
            });
    connect(m_modpackService.get(), &ModpackService::modpackInstallFinished, this,
            [this](const ModpackInstallResult& res) {
                for (auto& t : m_tasks) {
                    if (t.id == "task-modpack-install") {
                        if (res.ok) {
                            t.state = TaskState::Completed;
                            t.progress = 100;
                            t.speedText = "Done";
                            t.etaText = "00:00";
                            t.errorDetails.clear();
                        } else if (res.cancelled) {
                            t.state = TaskState::Cancelled;
                            t.speedText = "—";
                            t.etaText = "Cancelled";
                        } else {
                            t.state = TaskState::Failed;
                            t.speedText = res.rolledBack ? "Rolled Back" : "Failed";
                            t.etaText = "—";
                            t.errorDetails = res.errorMessage;
                        }
                        emit tasksChanged();
                        break;
                    }
                }
                if (res.ok && !res.createdProfileId.isEmpty()) {
                    emit targetsChanged();
                }
            });
    connect(m_browserManager.get(), &ContentBrowserManager::logMessage, this, &AppState::addLog);
    connect(&m_browserManager->registry(), &ContentProviderRegistry::providersChanged, this, &AppState::providersChanged);
    connect(&m_browserManager->installService(), &ContentInstallService::installProgress, this,
            [this](const QString& fileName, const DownloadBatchProgress& prog) {
                TaskItem* existing = nullptr;
                for (auto& t : m_tasks) {
                    if (t.id == "task-content-install") { existing = &t; break; }
                }
                if (!existing) {
                    TaskItem item;
                    item.id = "task-content-install";
                    item.category = "Content";
                    m_tasks.prepend(item);
                    existing = &m_tasks.first();
                }
                existing->title = QString("Install %1").arg(fileName);
                existing->targetName = browseTargetProfile() ? browseTargetProfile()->name : QString("Profile");
                existing->state = TaskState::Active;
                existing->progress = prog.totalBytes > 0
                                         ? qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99)
                                         : 0;
                existing->downloadedText = QString("%1 MB").arg(prog.downloadedBytes / (1024.0 * 1024.0), 0, 'f', 2);
                existing->totalText = prog.totalBytes > 0
                                          ? QString("%1 MB").arg(prog.totalBytes / (1024.0 * 1024.0), 0, 'f', 2)
                                          : "—";
                existing->speedText = prog.bytesPerSecond > 1024.0
                                          ? QString("%1 MB/s").arg(prog.bytesPerSecond / (1024.0 * 1024.0), 0, 'f', 2)
                                          : "Downloading...";
                existing->etaText = "—";
                existing->errorDetails.clear();
                emit tasksChanged();
            });
    connect(&m_browserManager->installService(), &ContentInstallService::installFinished, this,
            [this](const ContentInstallResult& res) {
                for (auto& t : m_tasks) {
                    if (t.id == "task-content-install") {
                        if (res.ok) {
                            t.state = TaskState::Completed;
                            t.progress = 100;
                            t.speedText = "Done";
                            t.etaText = "00:00";
                            t.errorDetails.clear();
                        } else if (res.cancelled) {
                            t.state = TaskState::Cancelled;
                            t.speedText = "—";
                            t.etaText = "Cancelled";
                        } else {
                            t.state = TaskState::Failed;
                            t.speedText = "Failed";
                            t.etaText = "—";
                            t.errorDetails = res.errorMessage;
                        }
                        emit tasksChanged();
                        break;
                    }
                }
            });
    connect(&m_browserManager->transactionService(), &ContentTransactionService::transactionProgress, this,
            [this](const QString& label, const DownloadBatchProgress& prog) {
                TaskItem* existing = nullptr;
                for (auto& t : m_tasks) {
                    if (t.id == "task-content-txn") { existing = &t; break; }
                }
                if (!existing) {
                    TaskItem item;
                    item.id = "task-content-txn";
                    item.category = "Content";
                    m_tasks.prepend(item);
                    existing = &m_tasks.first();
                }
                existing->title = label;
                existing->targetName = browseTargetProfile() ? browseTargetProfile()->name : QString("Profile");
                existing->state = TaskState::Active;
                existing->progress = prog.totalBytes > 0
                                         ? qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99)
                                         : (prog.totalFiles > 0 ? qBound(0, (prog.completedFiles * 100) / prog.totalFiles, 99) : 0);
                existing->downloadedText = QString("%1 MB").arg(prog.downloadedBytes / (1024.0 * 1024.0), 0, 'f', 2);
                existing->totalText = prog.totalBytes > 0
                                          ? QString("%1 MB").arg(prog.totalBytes / (1024.0 * 1024.0), 0, 'f', 2)
                                          : QString("%1 files").arg(prog.totalFiles);
                existing->speedText = prog.bytesPerSecond > 1024.0
                                          ? QString("%1 MB/s").arg(prog.bytesPerSecond / (1024.0 * 1024.0), 0, 'f', 2)
                                          : "Downloading...";
                existing->etaText = "—";
                existing->errorDetails.clear();
                emit tasksChanged();
            });
    connect(&m_browserManager->transactionService(), &ContentTransactionService::transactionFinished, this,
            [this](const ContentTransactionResult& res) {
                for (auto& t : m_tasks) {
                    if (t.id == "task-content-txn") {
                        if (res.ok) {
                            t.state = TaskState::Completed;
                            t.progress = 100;
                            t.speedText = "Done";
                            t.etaText = "00:00";
                            t.errorDetails.clear();
                        } else if (res.cancelled) {
                            t.state = TaskState::Cancelled;
                            t.speedText = "—";
                            t.etaText = "Cancelled";
                        } else {
                            t.state = TaskState::Failed;
                            t.speedText = res.rolledBack ? "Rolled Back" : "Failed";
                            t.etaText = "—";
                            t.errorDetails = res.errorMessage;
                        }
                        emit tasksChanged();
                        break;
                    }
                }
            });

    // 3. Load cached Minecraft version metadata immediately, then refresh asynchronously if online
    m_versionService.loadFromCache();
    if (autoFetchMetadata) {
        m_versionService.refresh(m_offlineMode, false);
        // Trigger non-blocking background Java discovery on normal app startup
        m_javaService.startAsyncScan();
        if (const auto* sel = selectedTarget()) {
            m_versionService.ensureVersionJavaMetadata(sel->mcVersion, m_offlineMode);
        }
    }

    // 4. Real server resource monitoring is driven on-demand by ServerMetricsService
    //    (0% idle CPU when no dedicated server is running; ZERO fabricated sine-wave samples!).
}

std::unique_ptr<QSettings> AppState::createSettingsStore() const {
    if (m_useIsolatedSettingsFile) {
        return std::make_unique<QSettings>(m_paths.rootDir() + "/settings.ini", QSettings::IniFormat);
    }
    if (m_paths.isUsingLegacyDevRoot()) {
        return std::make_unique<QSettings>("hikoLauncher-dev", "hikoLauncher-gui");
    }
    return std::make_unique<QSettings>("hikoLauncher", "hikoLauncher");
}

void AppState::loadSettings() {
    auto sPtr = createSettingsStore();
    QSettings& s = *sPtr;
    m_settings.language = s.value("general/language", m_settings.language).toString();
    m_settings.checkUpdatesOnStartup = s.value("general/checkUpdatesOnStartup", m_settings.checkUpdatesOnStartup).toBool();
    m_settings.rememberSelectedAccount = s.value("general/rememberAccount", m_settings.rememberSelectedAccount).toBool();
    m_settings.enableCustomLocalSkins = s.value("accounts/enableCustomLocalSkins", m_settings.enableCustomLocalSkins).toBool();
    m_settings.experimentalVanillaSkins = s.value("accounts/experimentalVanillaSkins", m_settings.experimentalVanillaSkins).toBool();
    m_settings.rememberSelectedTarget = s.value("general/rememberTarget", m_settings.rememberSelectedTarget).toBool();
    m_settings.closeBehavior = static_cast<CloseBehavior>(
        s.value("general/closeBehavior", static_cast<int>(m_settings.closeBehavior)).toInt());
    m_settings.backgroundModeEnabled = s.value("general/backgroundMode", m_settings.backgroundModeEnabled).toBool();
    m_settings.tray.enableSystemTray = s.value("tray/enableSystemTray", m_settings.backgroundModeEnabled).toBool();
    m_settings.backgroundModeEnabled = m_settings.tray.enableSystemTray;
    m_settings.tray.hideToTrayOnGameLaunch = s.value("tray/hideToTrayOnGameLaunch", true).toBool();
    m_settings.tray.restoreOnGameExit = s.value("tray/restoreOnGameExit", true).toBool();
    m_settings.tray.minimizeToTray = s.value("tray/minimizeToTray", false).toBool();
    m_settings.tray.closeToTray = s.value("tray/closeToTray",
        m_settings.closeBehavior == CloseBehavior::KeepInBackground).toBool();

    m_settings.themeMode = static_cast<ThemeMode>(
        s.value("appearance/themeMode", static_cast<int>(ThemeMode::Dark)).toInt());
    m_settings.accentPreset = static_cast<AccentPreset>(
        s.value("appearance/accentPreset", static_cast<int>(AccentPreset::BalancedMintSakura)).toInt());
    m_settings.uiScalePercent = s.value("appearance/uiScale", 100).toInt();
    m_settings.iconSizePx = s.value("appearance/iconSize", 40).toInt();
    m_settings.compactLayout = s.value("appearance/compactLayout", false).toBool();

    // Global Minecraft & Launch configuration
    m_settings.defaultGameWidth = s.value("mc/defaultWidth", m_settings.defaultGameWidth).toString();
    m_settings.defaultGameHeight = s.value("mc/defaultHeight", m_settings.defaultGameHeight).toString();
    m_settings.defaultMaximized = s.value("mc/defaultMaximized", m_settings.defaultMaximized).toBool();
    m_settings.defaultFullscreen = s.value("mc/defaultFullscreen", m_settings.defaultFullscreen).toBool();
    m_settings.globalJvmArgs = s.value("mc/jvmArgs", m_settings.globalJvmArgs).toString();
    m_settings.defaultInstanceGroup = s.value("mc/defaultGroup", m_settings.defaultInstanceGroup).toString();

    // Global Java & Memory configuration
    m_settings.autoSelectJava = s.value("java/autoSelect", m_settings.autoSelectJava).toBool();
    m_settings.defaultJavaPath = s.value("java/defaultPath", m_settings.defaultJavaPath).toString();
    m_settings.globalMinRamMb = s.value("perf/minRamMb", m_settings.globalMinRamMb).toInt();
    m_settings.globalMaxRamMb = s.value("perf/maxRamMb", m_settings.globalMaxRamMb).toInt();
    m_settings.autoRamAllocation = s.value("perf/autoRam", m_settings.autoRamAllocation).toBool();
    m_settings.useGameMode = s.value("perf/useGameMode", m_settings.useGameMode).toBool();
    m_settings.useMangoHud = s.value("perf/useMangoHud", m_settings.useMangoHud).toBool();

    m_settings.serverResourcePolicy = static_cast<ResourcePolicy>(
        s.value("servers/resourcePolicy", static_cast<int>(ResourcePolicy::Automatic)).toInt());
    m_settings.backgroundHosting.enabled = s.value("servers/backgroundHostingEnabled", true).toBool();
    m_settings.backgroundHosting.exitPolicy = static_cast<BackgroundHostingExitPolicy>(
        s.value("servers/backgroundHostingExitPolicy", static_cast<int>(BackgroundHostingExitPolicy::AskEveryTime)).toInt());
    m_settings.backgroundHosting.startSupervisorOnDemand = s.value("servers/startSupervisorOnDemand", true).toBool();
    m_settings.backgroundHosting.stopUnusedSupervisorWhenIdle = s.value("servers/stopUnusedSupervisorWhenIdle", true).toBool();
    m_settings.maxConcurrentDownloads = s.value("downloads/maxConcurrent", 4).toInt();
    m_settings.backupRetentionCount = s.value("backups/retention", 10).toInt();
    m_settings.backups.destinationDir = s.value("backups/destinationDir", QString()).toString();
    m_settings.backups.autoBackupEnabled = s.value("backups/autoEnabled", false).toBool();
    m_settings.backups.frequencyHours = qBound(1, s.value("backups/frequencyHours", 24).toInt(), 720);
    m_settings.backups.retentionCount = qBound(1, s.value("backups/retentionCount", 5).toInt(), 100);
    m_settings.backups.maxStorageMb = qBound(128, s.value("backups/maxStorageMb", 2048).toInt(), 524288);
    m_settings.backups.backupBeforeContentUpdates = s.value("backups/beforeContentUpdates", true).toBool();
    m_settings.backups.backupBeforeWorldReplace = s.value("backups/beforeWorldReplace", true).toBool();
    m_settings.backups.backupBeforeDbMigration = s.value("backups/beforeDbMigration", true).toBool();
    m_settings.backups.backupBeforeServerUpdates = s.value("backups/beforeServerUpdates", true).toBool();
    m_settings.backups.compressionLevel = qBound(0, s.value("backups/compressionLevel", 6).toInt(), 9);
    m_settings.updates.channel = s.value("updates/channel", "Stable").toString();
    m_settings.updates.autoCheckBeforeGui = s.value("updates/autoCheckBeforeGui", true).toBool();
    m_settings.updates.autoInstallUpdates = s.value("updates/autoInstallUpdates", false).toBool();
    m_settings.updates.skippedVersion = s.value("updates/skippedVersion", QString()).toString();
    m_settings.updates.customManifestUrl = s.value("updates/customManifestUrl", QString()).toString();
    m_settings.showMockBadges = s.value("advanced/showMockBadges", true).toBool();
    m_offlineMode = s.value("network/offlineMode", false).toBool();
}

void AppState::saveSettings() {
    auto sPtr = createSettingsStore();
    QSettings& s = *sPtr;
    s.setValue("general/language", m_settings.language);
    s.setValue("general/checkUpdatesOnStartup", m_settings.checkUpdatesOnStartup);
    s.setValue("general/rememberAccount", m_settings.rememberSelectedAccount);
    s.setValue("accounts/enableCustomLocalSkins", m_settings.enableCustomLocalSkins);
    s.setValue("accounts/experimentalVanillaSkins", m_settings.experimentalVanillaSkins);
    s.setValue("general/rememberTarget", m_settings.rememberSelectedTarget);
    m_settings.backgroundModeEnabled = m_settings.tray.enableSystemTray;
    s.setValue("general/closeBehavior", static_cast<int>(m_settings.closeBehavior));
    s.setValue("general/backgroundMode", m_settings.tray.enableSystemTray);
    s.setValue("tray/enableSystemTray", m_settings.tray.enableSystemTray);
    s.setValue("tray/hideToTrayOnGameLaunch", m_settings.tray.hideToTrayOnGameLaunch);
    s.setValue("tray/restoreOnGameExit", m_settings.tray.restoreOnGameExit);
    s.setValue("tray/minimizeToTray", m_settings.tray.minimizeToTray);
    s.setValue("tray/closeToTray", m_settings.tray.closeToTray);

    s.setValue("appearance/themeMode", static_cast<int>(m_settings.themeMode));
    s.setValue("appearance/accentPreset", static_cast<int>(m_settings.accentPreset));
    s.setValue("appearance/uiScale", m_settings.uiScalePercent);
    s.setValue("appearance/iconSize", m_settings.iconSizePx);
    s.setValue("appearance/compactLayout", m_settings.compactLayout);

    s.setValue("mc/defaultWidth", m_settings.defaultGameWidth);
    s.setValue("mc/defaultHeight", m_settings.defaultGameHeight);
    s.setValue("mc/defaultMaximized", m_settings.defaultMaximized);
    s.setValue("mc/defaultFullscreen", m_settings.defaultFullscreen);
    s.setValue("mc/jvmArgs", m_settings.globalJvmArgs);
    s.setValue("mc/defaultGroup", m_settings.defaultInstanceGroup);

    s.setValue("java/autoSelect", m_settings.autoSelectJava);
    s.setValue("java/defaultPath", m_settings.defaultJavaPath);
    s.setValue("perf/minRamMb", m_settings.globalMinRamMb);
    s.setValue("perf/maxRamMb", m_settings.globalMaxRamMb);
    s.setValue("perf/autoRam", m_settings.autoRamAllocation);
    s.setValue("perf/useGameMode", m_settings.useGameMode);
    s.setValue("perf/useMangoHud", m_settings.useMangoHud);

    s.setValue("servers/resourcePolicy", static_cast<int>(m_settings.serverResourcePolicy));
    s.setValue("servers/backgroundHostingEnabled", m_settings.backgroundHosting.enabled);
    s.setValue("servers/backgroundHostingExitPolicy", static_cast<int>(m_settings.backgroundHosting.exitPolicy));
    s.setValue("servers/startSupervisorOnDemand", m_settings.backgroundHosting.startSupervisorOnDemand);
    s.setValue("servers/stopUnusedSupervisorWhenIdle", m_settings.backgroundHosting.stopUnusedSupervisorWhenIdle);
    s.setValue("downloads/maxConcurrent", m_settings.maxConcurrentDownloads);
    s.setValue("backups/retention", m_settings.backupRetentionCount);
    s.setValue("backups/destinationDir", m_settings.backups.destinationDir);
    s.setValue("backups/autoEnabled", m_settings.backups.autoBackupEnabled);
    s.setValue("backups/frequencyHours", m_settings.backups.frequencyHours);
    s.setValue("backups/retentionCount", m_settings.backups.retentionCount);
    s.setValue("backups/maxStorageMb", m_settings.backups.maxStorageMb);
    s.setValue("backups/beforeContentUpdates", m_settings.backups.backupBeforeContentUpdates);
    s.setValue("backups/beforeWorldReplace", m_settings.backups.backupBeforeWorldReplace);
    s.setValue("backups/beforeDbMigration", m_settings.backups.backupBeforeDbMigration);
    s.setValue("backups/beforeServerUpdates", m_settings.backups.backupBeforeServerUpdates);
    s.setValue("backups/compressionLevel", m_settings.backups.compressionLevel);
    s.setValue("updates/channel", m_settings.updates.channel);
    s.setValue("updates/autoCheckBeforeGui", m_settings.updates.autoCheckBeforeGui);
    s.setValue("updates/autoInstallUpdates", m_settings.updates.autoInstallUpdates);
    s.setValue("updates/skippedVersion", m_settings.updates.skippedVersion);
    s.setValue("updates/customManifestUrl", m_settings.updates.customManifestUrl);
    if (m_settings.backups.autoBackupEnabled && !m_scheduledBackupTimer.isActive()) {
        m_scheduledBackupTimer.start();
    } else if (!m_settings.backups.autoBackupEnabled && m_scheduledBackupTimer.isActive()) {
        m_scheduledBackupTimer.stop();
    }
    s.setValue("advanced/showMockBadges", m_settings.showMockBadges);
    s.setValue("network/offlineMode", m_offlineMode);
    s.sync();
}

void AppState::rescanJava() {
    m_javaService.startAsyncScan();
}

bool AppState::addManualJava(const QString& executablePath, QString* errorOut) {
    return m_javaService.addManualRuntime(executablePath, errorOut);
}

bool AppState::setDefaultJavaPath(const QString& executablePath) {
    m_settings.defaultJavaPath = executablePath.trimmed();
    m_javaService.applyDefaultFlag(m_settings.defaultJavaPath);
    notifySettingsChanged();
    emit javaRuntimesChanged();
    return true;
}

bool AppState::removeManagedJava(const QString& runtimeId, QString* errorOut) {
    const auto* rt = m_javaService.findById(runtimeId);
    if (!rt) {
        if (errorOut) *errorOut = "Java runtime not found.";
        return false;
    }
    const QString exePath = rt->path;
    const QString canonPath = rt->canonicalPath;

    if (!m_javaService.removeManagedRuntime(runtimeId, errorOut)) return false;

    const int cleared = m_profileRepo.clearJavaPathReferences(exePath, canonPath);
    if (cleared > 0) {
        addLog(LogSeverity::Info, "Java",
               QString("Reset %1 profile(s) referencing removed Java runtime back to Global Java.").arg(cleared));
    }
    if (m_settings.defaultJavaPath == exePath || m_settings.defaultJavaPath == canonPath) {
        m_settings.defaultJavaPath.clear();
        m_javaService.applyDefaultFlag(m_settings.defaultJavaPath);
        notifySettingsChanged();
    }
    return true;
}

bool AppState::removeManualJava(const QString& runtimeId, QString* errorOut) {
    const auto* rt = m_javaService.findById(runtimeId);
    if (!rt) {
        if (errorOut) *errorOut = "Java runtime not found.";
        return false;
    }
    const QString exePath = rt->path;
    const QString canonPath = rt->canonicalPath;
    if (!m_javaService.removeManualRuntime(runtimeId, errorOut)) return false;
    m_profileRepo.clearJavaPathReferences(exePath, canonPath);
    if (m_settings.defaultJavaPath == exePath || m_settings.defaultJavaPath == canonPath) {
        m_settings.defaultJavaPath.clear();
        m_javaService.applyDefaultFlag(m_settings.defaultJavaPath);
        notifySettingsChanged();
    }
    return true;
}

MinecraftJavaRequirement AppState::javaRequirementForProfile(const GameProfile& profile) const {
    return m_versionService.javaRequirementForVersion(profile.mcVersion, profile.loader);
}

EffectiveLaunchConfig AppState::resolveEffectiveLaunchConfig(const GameProfile& profile) const {
    const auto req = javaRequirementForProfile(profile);
    return LaunchConfig::resolveEffectiveConfig(
        profile, m_settings, m_systemInfo,
        m_accountRepo.accounts(), m_accountRepo.activeAccount(),
        m_javaService.runtimes(), req);
}

void AppState::setOfflineMode(bool offline) {
    if (m_offlineMode == offline) return;
    m_offlineMode = offline;
    m_versionService.setOfflineState(offline);
    m_launcherService.setOfflineMode(offline);
    if (m_browserManager) m_browserManager->setOfflineMode(offline);
    saveSettings();
    addLog(LogSeverity::Info, "Network",
           offline ? "Offline mode enabled. Version metadata, content browser and launches will use local cache only."
                   : "Offline mode disabled.");
    emit offlineModeChanged(offline);
}

void AppState::notifySettingsChanged() {
    saveSettings();
    emit settingsChanged();
}

void AppState::setUiSuspendedForTray(bool suspended) {
    if (m_uiSuspendedForTray == suspended) return;
    m_uiSuspendedForTray = suspended;
    // Relax non-essential visual polling/SLP probes when hidden in tray (§8, §27).
    // Minecraft QProcess supervision, server supervision, downloads, transactions, and logging stay 100% active.
    if (m_serverMetricsService) {
        m_serverMetricsService->setLowPowerSampling(suspended);
    }
}

int AppState::activeTransactionCount() const {
    int count = 0;
    if (m_browserManager) {
        if (m_browserManager->transactionService().isBusy()) ++count;
        if (m_browserManager->installService().isInstalling()) ++count;
    }
    if (m_modpackService && m_modpackService->isBusy()) ++count;
    if (m_javaInstaller.isBusy()) ++count;
    if (m_serverInstaller && m_serverInstaller->isInstalling()) ++count;
    if (m_launcherService.isBusy() && !m_launcherService.isRunningGame()) ++count;
    return count;
}

void AppState::stopAllDedicatedServersGracefully(int maxWaitMs) {
    if (m_serverProcessManager) {
        m_serverProcessManager->stopAllServersGracefully(maxWaitMs);
    }
}

// ================= Real Persistent Account Management =================

bool AppState::setActiveAccount(const QString& id) {
    return m_accountRepo.setActiveAccount(id);
}

QString AppState::addLocalAccount(const QString& username,
                                  const QString& avatarColor,
                                  const QString& avatarPath,
                                  QString* errorOut) {
    return m_accountRepo.createLocalAccount(username, avatarColor, avatarPath, errorOut);
}

bool AppState::updateLocalAccount(const QString& id,
                                  const QString& newUsername,
                                  const QString& avatarColor,
                                  const QString& avatarPath,
                                  QString* errorOut) {
    const auto* existing = m_accountRepo.findById(id);
    const QString oldName = existing ? existing->username : QString();
    const bool ok = m_accountRepo.updateLocalAccount(id, newUsername, avatarColor, avatarPath, errorOut);
    if (ok) syncAccountSkinToRunningServers(id, oldName);
    return ok;
}

bool AppState::renameAccount(const QString& id, const QString& newName, QString* errorOut) {
    const auto* existing = m_accountRepo.findById(id);
    const QString oldName = existing ? existing->username : QString();
    const bool ok = m_accountRepo.renameLocalAccount(id, newName, errorOut);
    if (ok) syncAccountSkinToRunningServers(id, oldName);
    return ok;
}

int AppState::syncAccountSkinToRunningServers(const QString& accountId, const QString& previousUsername) {
    const Account* acc = m_accountRepo.findById(accountId);
    if (!acc || acc->type != AccountType::Local) return 0;

    if (!m_serverProcessManager || !m_serverRepo) return 0;
    int syncedCount = 0;
    const QStringList activeIds = m_serverProcessManager->activeServerIds();
    for (const QString& sid : activeIds) {
        const auto* rec = m_serverRepo->findById(sid);
        if (!rec || !rec->skinSyncEnabled || rec->skinSyncToken.isEmpty()) continue;
        const auto st = m_serverProcessManager->skinSyncStatus(sid);
        if (!st.running || st.rootUrl.isEmpty()) continue;

        if (!previousUsername.isEmpty() && previousUsername.compare(acc->username, Qt::CaseInsensitive) != 0) {
            ServerSkinSyncService::removeSkinOverHttp(st.rootUrl, rec->skinSyncToken, acc->id, previousUsername, 2000);
        }
        if (acc->hasExplicitSkinSelection()) {
            const auto eff = localSkinService().resolveEffectiveSkin(*acc, rec->mcVersion);
            QFile pf(eff.pngFilePath);
            if (eff.hasTextureFile && pf.open(QIODevice::ReadOnly)) {
                QString err;
                if (ServerSkinSyncService::publishSkinOverHttp(st.rootUrl, rec->skinSyncToken, acc->id, acc->username,
                                                               pf.readAll(), eff.model, 2500, nullptr, &err)) {
                    ++syncedCount;
                } else {
                    addLog(LogSeverity::Warning, "SkinSync",
                           QString("Failed syncing skin for '%1' to server '%2': %3").arg(acc->username, rec->name, err));
                }
            }
        } else {
            if (ServerSkinSyncService::removeSkinOverHttp(st.rootUrl, rec->skinSyncToken, acc->id, acc->username, 2000)) {
                ++syncedCount;
            }
        }
    }
    return syncedCount;
}

bool AppState::removeAccount(const QString& id, QString* errorOut) {
    const int cleared = m_profileRepo.clearAccountOverrideReferences(id);
    if (cleared > 0) {
        addLog(LogSeverity::Info, "Accounts",
               QString("Cleared deleted account override from %1 profile(s).").arg(cleared));
    }
    return m_accountRepo.deleteAccount(id, errorOut);
}

bool AppState::setDefaultAccount(const QString& id, QString* errorOut) {
    return m_accountRepo.setDefaultAccount(id, errorOut);
}

// ================= Real Persistent Profile Management =================

LaunchTarget* AppState::findTarget(const QString& id) {
    return m_profileRepo.findById(id);
}

const LaunchTarget* AppState::findTarget(const QString& id) const {
    return m_profileRepo.findById(id);
}

LaunchTarget* AppState::selectedTarget() {
    return m_profileRepo.findById(m_selectedTargetId);
}

const LaunchTarget* AppState::selectedTarget() const {
    return m_profileRepo.findById(m_selectedTargetId);
}

void AppState::setSelectedTarget(const QString& id) {
    if (!id.isEmpty() && !m_profileRepo.findById(id)) return;
    if (m_selectedTargetId == id) return;
    m_selectedTargetId = id;
    if (m_database.isOpen() && m_settings.rememberSelectedTarget) {
        m_database.setRelationValue("selected_launch_profile_id", id);
    }
    if (const auto* sel = m_profileRepo.findById(id)) {
        m_versionService.ensureVersionJavaMetadata(sel->mcVersion, m_offlineMode);
    }
    m_contentService.syncWatchedProfiles({m_selectedTargetId, m_browseTargetId});
    emit selectionChanged(id);
}

LaunchTarget* AppState::browseTargetProfile() {
    return m_profileRepo.findById(m_browseTargetId);
}

const LaunchTarget* AppState::browseTargetProfile() const {
    return m_profileRepo.findById(m_browseTargetId);
}

void AppState::setBrowseTargetProfileId(const QString& id) {
    if (!id.isEmpty() && !m_profileRepo.findById(id)) return;
    if (m_browseTargetId == id) return;
    m_browseTargetId = id;
    if (m_database.isOpen()) {
        m_database.setRelationValue("selected_browse_profile_id", id);
    }
    m_contentService.syncWatchedProfiles({m_selectedTargetId, m_browseTargetId});
    emit browseTargetChanged(id);
}

QString AppState::addInstance(const LaunchTarget& inst, QString* errorOut) {
    LaunchTarget copy = inst;
    if (copy.origin == ProfileOrigin::StandardVersion) {
        copy.origin = ProfileOrigin::CustomProfile;
    }
    return addProfile(copy, true, errorOut);
}

QString AppState::addProfile(const LaunchTarget& profile, bool selectAsLaunchTarget, QString* errorOut) {
    const QString newId = m_profileRepo.createProfile(profile, errorOut);
    if (newId.isEmpty()) return {};

    if (selectAsLaunchTarget || m_selectedTargetId.isEmpty()) {
        setSelectedTarget(newId);
    }
    if (m_browseTargetId.isEmpty()) {
        setBrowseTargetProfileId(newId);
    }
    return newId;
}

bool AppState::updateTarget(const LaunchTarget& updated, QString* errorOut) {
    const bool ok = m_profileRepo.updateProfile(updated, errorOut);
    if (ok) {
        m_contentService.refreshProfileAsync(updated.id);
        if (updated.id == m_selectedTargetId) emit selectionChanged(updated.id);
        if (updated.id == m_browseTargetId) emit browseTargetChanged(updated.id);
    }
    return ok;
}

bool AppState::renameTarget(const QString& id, const QString& newName, QString* errorOut) {
    const bool ok = m_profileRepo.renameProfile(id, newName, errorOut);
    if (ok) {
        if (id == m_selectedTargetId) emit selectionChanged(id);
        if (id == m_browseTargetId) emit browseTargetChanged(id);
    }
    return ok;
}

bool AppState::setTargetIcon(const QString& id, const QString& iconKey, const QString& managedIconPath, QString* errorOut) {
    const bool ok = m_profileRepo.setProfileIcon(id, iconKey, managedIconPath, errorOut);
    if (ok) {
        if (id == m_selectedTargetId) emit selectionChanged(id);
        if (id == m_browseTargetId) emit browseTargetChanged(id);
    }
    return ok;
}

bool AppState::setTargetCover(const QString& id, const QString& coverKey, const QString& managedCoverPath, QString* errorOut) {
    const bool ok = m_profileRepo.setProfileCover(id, coverKey, managedCoverPath, errorOut);
    if (ok) {
        if (id == m_selectedTargetId) emit selectionChanged(id);
    }
    return ok;
}

QString AppState::duplicateInstance(const QString& id, const QString& newName, QString* errorOut) {
    return m_profileRepo.duplicateProfile(id, newName, errorOut);
}

bool AppState::removeTarget(const QString& id, bool deleteLocalFiles, QString* errorOut) {
    const bool ok = m_profileRepo.deleteProfile(id, deleteLocalFiles, errorOut);
    if (ok) {
        m_contentService.unwatchProfile(id);
        reconcileSelectionsAfterProfileRemoval(id);
    }
    return ok;
}

void AppState::reconcileSelectionsAfterProfileRemoval(const QString& removedId) {
    const QString fallbackId = m_profileRepo.profiles().isEmpty() ? QString() : m_profileRepo.profiles().first().id;
    if (m_selectedTargetId == removedId || (!m_selectedTargetId.isEmpty() && !m_profileRepo.findById(m_selectedTargetId))) {
        m_selectedTargetId = fallbackId;
        if (m_database.isOpen()) m_database.setRelationValue("selected_launch_profile_id", m_selectedTargetId);
        emit selectionChanged(m_selectedTargetId);
    }
    if (m_browseTargetId == removedId || (!m_browseTargetId.isEmpty() && !m_profileRepo.findById(m_browseTargetId))) {
        m_browseTargetId = fallbackId;
        if (m_database.isOpen()) m_database.setRelationValue("selected_browse_profile_id", m_browseTargetId);
        emit browseTargetChanged(m_browseTargetId);
    }
}

bool AppState::startInstallAndPlay(const QString& profileId, QString* errorOut) {
    return m_launcherService.startInstallAndPlay(profileId, errorOut);
}

bool AppState::startVerifyOrRepair(const QString& profileId, QString* errorOut) {
    return m_launcherService.startVerifyOrRepair(profileId, errorOut);
}

void AppState::cancelMockLaunch() {
    m_launcherService.cancelActiveOperation();
}

void AppState::stopMockRunningGame() {
    m_launcherService.stopRunningGame(false);
}

// ================= Browse Helpers (Remaining Mock Catalog) =================

bool AppState::isProjectCompatibleWithProfile(const LaunchTarget* profile, const ContentProject& project) const {
    if (!profile) return true;
    if (project.type == ContentType::Modpack) return true;
    const bool verOk = project.supportedMcVersions.isEmpty() || project.supportedMcVersions.contains(profile->mcVersion);
    if (project.type == ContentType::ResourcePack || project.type == ContentType::ShaderPack ||
        project.type == ContentType::DataPack || project.type == ContentType::WorldMap ||
        project.type == ContentType::TexturePack) {
        return verOk;
    }
    const bool loaderOk = project.supportedLoaders.isEmpty() || project.supportedLoaders.contains(loaderName(profile->loader));
    return verOk && loaderOk;
}

bool AppState::isProjectInstalledInProfile(const QString& profileId, const ContentProject& project, QString* installedVerOut) const {
    const auto* profile = m_profileRepo.findById(profileId);
    if (!profile) return false;

    if (project.type == ContentType::Mod) {
        for (const auto& m : profile->mods) {
            if (m.name.contains(project.name, Qt::CaseInsensitive)) {
                if (installedVerOut) *installedVerOut = m.version;
                return true;
            }
        }
    } else if (project.type == ContentType::ShaderPack) {
        for (const auto& p : profile->shaderPacks) {
            if (p.name.contains(project.name.left(12), Qt::CaseInsensitive)) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    } else if (project.type == ContentType::ResourcePack) {
        for (const auto& p : profile->resourcePacks) {
            if (p.name.contains(project.name, Qt::CaseInsensitive)) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    }
    return false;
}

void AppState::notifyProvidersChanged() { emit providersChanged(); }
void AppState::resetProvidersToDefault() {
    m_providers = MockData::createProviders();
    emit providersChanged();
}

void AppState::addTemplate(const TemplateItem& tpl) {
    TemplateItem copy = tpl;
    if (copy.id.isEmpty()) copy.id = makeId("tpl");
    copy.updatedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd");
    m_templates.prepend(copy);
    emit templatesChanged();
}

void AppState::updateTemplate(const TemplateItem& tpl) {
    for (auto& x : m_templates) {
        if (x.id == tpl.id) {
            x = tpl;
            x.updatedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd");
            emit templatesChanged();
            return;
        }
    }
}

void AppState::removeTemplate(const QString& id) {
    for (int i = 0; i < m_templates.size(); ++i) {
        if (m_templates[i].id == id) { m_templates.removeAt(i); emit templatesChanged(); return; }
    }
}

void AppState::duplicateTemplate(const QString& id) {
    for (const auto& x : m_templates) {
        if (x.id == id) {
            TemplateItem copy = x;
            copy.id = makeId("tpl");
            copy.name = x.name + " (Copy)";
            m_templates.prepend(copy);
            emit templatesChanged();
            return;
        }
    }
}

QString AppState::createPresetFromProfile(const QString& profileId, const QString& presetName, const QStringList& selectedModIds) {
    const auto* p = findTarget(profileId);
    if (!p) return {};
    TemplateItem tpl;
    tpl.id = makeId("tpl");
    tpl.name = presetName.trimmed().isEmpty() ? (p->name + " Preset") : presetName.trimmed();
    tpl.description = QString("Captured from profile '%1' (%2 %3).").arg(p->name, p->mcVersion, loaderName(p->loader));
    tpl.iconKey = p->iconKey;
    tpl.targetMcVersion = p->mcVersion;
    tpl.loader = p->loader;
    for (const auto& m : p->mods) {
        if (selectedModIds.isEmpty() || selectedModIds.contains(m.id)) tpl.includedMods << m.name;
    }
    for (const auto& rp : p->resourcePacks) tpl.resourcePacks << rp.name;
    for (const auto& sp : p->shaderPacks) tpl.shaderPacks << sp.name;
    for (const auto& dp : p->dataPacks) tpl.dataPacks << dp.name;
    tpl.compatibilitySummary = QString("Targets %1 %2").arg(loaderName(p->loader), p->mcVersion);
    addTemplate(tpl);
    return tpl.id;
}

// ================= Local Servers (Remaining Mock) =================

LocalServer* AppState::findServer(const QString& id) {
    for (auto& s : m_servers) if (s.id == id) return &s;
    return nullptr;
}

int AppState::runningServerCount() const {
    if (m_serverProcessManager) {
        return m_serverProcessManager->runningServerCount();
    }
    return 0;
}

int AppState::totalAllocatedRunningServerRamMb() const {
    int total = 0;
    for (const auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) total += s.ramAllocatedMb;
    }
    return total;
}

int AppState::totalRunningServerRamUsedMb() const {
    if (m_serverMetricsService && m_serverMetricsService->totalRunningServerCount() > 0) {
        return static_cast<int>(std::llround(m_serverMetricsService->totalRunningServerRssMb()));
    }
    int total = 0;
    for (const auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) total += s.ramUsedMb;
    }
    return total;
}

double AppState::totalRunningServerCpuPercent() const {
    if (m_serverMetricsService && m_serverMetricsService->totalRunningServerCount() > 0) {
        return m_serverMetricsService->totalRunningServerHostCpuPercent();
    }
    double total = 0.0;
    for (const auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) total += s.cpuPercent;
    }
    return qBound(0.0, total, 100.0);
}

void AppState::recordServerResourceSample(bool) {
    const int running = runningServerCount();
    ServerResourceSample smp;
    smp.runningServers = running;
    smp.ramAllocatedMb = totalAllocatedRunningServerRamMb();
    if (running > 0) {
        smp.cpuPercent = totalRunningServerCpuPercent();
        smp.ramUsedMb = totalRunningServerRamUsedMb();
    }
    m_serverHistory.push_back(smp);
    while (m_serverHistory.size() > 60) m_serverHistory.removeFirst();
    emit serverMetricsUpdated();
}

bool AppState::canStartAnotherServer(const SystemProbeInfo& sys,
                                     int runningCount,
                                     ResourcePolicy policy,
                                     QString* reasonOut) const {
    if (policy == ResourcePolicy::MaxOneServer && runningCount >= 1) {
        if (reasonOut) *reasonOut = "Resource Policy is set to 'Maximum one server'.";
        return false;
    }
    if (policy == ResourcePolicy::MaxTwoServers && runningCount >= 2) {
        if (reasonOut) *reasonOut = "Resource Policy is set to 'Maximum two servers'.";
        return false;
    }
    if (policy == ResourcePolicy::Automatic) {
        const int usedByRunning = totalAllocatedRunningServerRamMb();
        if (runningCount >= 2 || (sys.availableRamMb - usedByRunning) < 2048) {
            if (reasonOut) {
                *reasonOut = QString("Automatic Resource Protection refused to start another server: %1 running (%2 MB allocated).")
                                 .arg(runningCount).arg(usedByRunning);
            }
            return false;
        }
    }
    return true;
}

QString AppState::addServer(const LocalServer& srv) {
    LocalServer copy = srv;
    if (copy.id.isEmpty()) copy.id = makeId("srv");
    if (copy.consoleLines.isEmpty()) {
        copy.consoleLines << QString("[%1] [Server thread/INFO]: Mock server '%2' created.").arg(nowTimeStr(), copy.name);
    }
    m_servers.prepend(copy);
    emit serversChanged();
    return copy.id;
}

void AppState::updateServer(const LocalServer& srv) {
    for (auto& s : m_servers) {
        if (s.id == srv.id) { s = srv; emit serversChanged(); return; }
    }
}

void AppState::duplicateServer(const QString& id) {
    auto* orig = findServer(id);
    if (!orig) return;
    LocalServer copy = *orig;
    copy.id = makeId("srv");
    copy.name = orig->name + " (Copy)";
    copy.status = ServerStatus::Stopped;
    copy.onlinePlayers = 0;
    copy.cpuPercent = 0.0;
    copy.ramUsedMb = 0;
    copy.port = orig->port + 1;
    m_servers.prepend(copy);
    emit serversChanged();
}

void AppState::removeServer(const QString& id) {
    for (int i = 0; i < m_servers.size(); ++i) {
        if (m_servers[i].id == id) { m_servers.removeAt(i); emit serversChanged(); return; }
    }
}

bool AppState::startServerMock(const QString& id, QString* refusalReason) {
    auto* s = findServer(id);
    if (!s || s->status == ServerStatus::Running) return true;
    QString reason;
    if (!canStartAnotherServer(m_systemInfo, runningServerCount(), m_settings.serverResourcePolicy, &reason)) {
        if (refusalReason) *refusalReason = reason;
        return false;
    }
    s->status = ServerStatus::Running;
    s->cpuPercent = 14.2;
    s->ramUsedMb = qMin(s->ramAllocatedMb, 1850);
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Server '%2' started.").arg(nowTimeStr(), s->name);
    recordServerResourceSample(false);
    emit serversChanged();
    return true;
}

void AppState::stopServerMock(const QString& id) {
    auto* s = findServer(id);
    if (!s) return;
    s->status = ServerStatus::Stopped;
    s->onlinePlayers = 0;
    s->cpuPercent = 0.0;
    s->ramUsedMb = 0;
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Server '%2' stopped.").arg(nowTimeStr(), s->name);
    recordServerResourceSample(false);
    emit serversChanged();
}

void AppState::restartServerMock(const QString& id) {
    stopServerMock(id);
    startServerMock(id);
}

void AppState::stopAllServersMock() {
    for (auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) {
            s.status = ServerStatus::Stopped;
            s.onlinePlayers = 0;
            s.cpuPercent = 0.0;
            s.ramUsedMb = 0;
        }
    }
    recordServerResourceSample(false);
    emit serversChanged();
}

void AppState::appendServerConsoleCommand(const QString& id, const QString& cmd) {
    auto* s = findServer(id);
    if (!s || cmd.trimmed().isEmpty()) return;
    s->consoleLines << QString("[%1] [Console/CMD]: > %2").arg(nowTimeStr(), cmd.trimmed());
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Simulated response for '%2'.").arg(nowTimeStr(), cmd.trimmed());
    emit serversChanged();
}

// ================= Tasks, Backups, Logs =================

void AppState::addTask(const TaskItem& task) { m_tasks.prepend(task); emit tasksChanged(); }

void AppState::pauseOrResumeTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) {
            if (t.state == TaskState::Active) { t.state = TaskState::Paused; t.speedText = "Paused"; t.etaText = "Paused"; }
            else if (t.state == TaskState::Paused || t.state == TaskState::Pending) { t.state = TaskState::Active; t.speedText = "9.6 MB/s"; t.etaText = "00:04"; }
            emit tasksChanged();
            return;
        }
    }
}

void AppState::cancelTask(const QString& id) {
    if (id == "task-mc-install") {
        m_launcherService.cancelActiveOperation();
    } else if (id == "task-content-install" && m_browserManager) {
        m_browserManager->installService().cancelInstall();
    } else if (id == "task-content-txn" && m_browserManager) {
        m_browserManager->transactionService().cancelActiveTransaction();
    }
    for (auto& t : m_tasks) {
        if (t.id == id) { t.state = TaskState::Cancelled; t.speedText = "—"; t.etaText = "Cancelled"; emit tasksChanged(); return; }
    }
}

void AppState::retryTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) { t.state = TaskState::Active; t.progress = 25; t.speedText = "6.2 MB/s"; t.etaText = "00:05"; t.errorDetails.clear(); emit tasksChanged(); return; }
    }
}

void AppState::clearCompletedTasks() {
    QVector<TaskItem> remaining;
    for (const auto& t : m_tasks) {
        if (t.state != TaskState::Completed && t.state != TaskState::Cancelled) remaining.push_back(t);
    }
    m_tasks = remaining;
    emit tasksChanged();
}

int AppState::activeTaskCount() const {
    int c = 0;
    for (const auto& t : m_tasks) if (t.state == TaskState::Active || t.state == TaskState::Pending) ++c;
    return c;
}

void AppState::addBackup(const BackupItem& b) {
    BackupItem copy = b;
    if (copy.id.isEmpty()) copy.id = makeId("bk");
    if (copy.createdAt.isEmpty()) copy.createdAt = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm");
    m_backups.prepend(copy);
    emit backupsChanged();
}

void AppState::removeBackup(const QString& id) {
    for (int i = 0; i < m_backups.size(); ++i) {
        if (m_backups[i].id == id) { m_backups.removeAt(i); emit backupsChanged(); return; }
    }
}

void AppState::addLog(LogSeverity sev, const QString& source, const QString& message) {
    m_logs.push_back({nowTimeStr(), sev, source, message});
    emit logsChanged();
}

void AppState::clearLogs() {
    m_logs.clear();
    emit logsChanged();
}

} // namespace hiko
