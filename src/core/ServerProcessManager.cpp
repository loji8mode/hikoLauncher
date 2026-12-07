#include "ServerProcessManager.h"
#include "ProcessSignalGuard.h"

#include "LaunchConfig.h"
#include "ProcessSignalGuard.h"
#include "ServerConfigService.h"
#include "ServerMetricsService.h"
#include "ServerSupervisorClient.h"
#include "ZeroTierService.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>

namespace hiko {

static QString nowTimeShort() {
    return QDateTime::currentDateTime().toString("HH:mm:ss");
}

static QStringList splitJvmArgs(const QString& raw) {
    QStringList out;
    QString cur;
    bool inQuote = false;
    QChar quoteChar;
    for (int i = 0; i < raw.size(); ++i) {
        const QChar c = raw[i];
        if (inQuote) {
            if (c == quoteChar) inQuote = false;
            else cur.append(c);
        } else if (c == '"' || c == '\'') {
            inQuote = true;
            quoteChar = c;
        } else if (c.isSpace()) {
            if (!cur.isEmpty()) { out << cur; cur.clear(); }
        } else {
            cur.append(c);
        }
    }
    if (!cur.isEmpty()) out << cur;
    return out;
}

ServerProcessManager::ServerProcessManager(const DataPaths* paths,
                                           ServerRepository* repo,
                                           ServerInstallerService* installer,
                                           MinecraftVersionService* versionService,
                                           JavaRuntimeService* javaService,
                                           const GlobalSettings* settings,
                                           const SystemProbeInfo* sysInfo,
                                           QObject* parent)
    : QObject(parent),
      m_paths(paths),
      m_repo(repo),
      m_installer(installer),
      m_versions(versionService),
      m_javaService(javaService),
      m_settings(settings),
      m_sysInfo(sysInfo),
      m_skinSync(this) {
    connect(&m_skinSync, &ServerSkinSyncService::logMessage, this, &ServerProcessManager::logMessage);
    if (m_installer) {
        connect(m_installer, &ServerInstallerService::installProgress, this, [this](const ServerInstallProgress& p) {
            emit serverStateChanged(p.serverId, DedicatedServerState::Installing, p.phaseText);
        });
        connect(m_installer, &ServerInstallerService::installFinished, this, [this](const ServerInstallResult& res) {
            if (res.ok) {
                m_lastErrors.remove(res.serverId);
                emit serverStateChanged(res.serverId, DedicatedServerState::Stopped, "Installed — ready to start");
            } else {
                m_lastErrors[res.serverId] = res.errorMessage;
                emit serverStateChanged(res.serverId,
                                        res.cancelled ? DedicatedServerState::NotInstalled : DedicatedServerState::Failed,
                                        res.errorMessage);
            }
        });
    }
}

ServerProcessManager::~ServerProcessManager() {
    m_skinSync.stopAll();
    // Only stop locally-owned in-process servers on destruction.
    // Supervisor-owned background servers intentionally outlive GUI exit (§10-§12)!
    QStringList localIds;
    for (auto it = m_handles.begin(); it != m_handles.end(); ++it) {
        if (it.value() && it.value()->process && it.value()->process->state() != QProcess::NotRunning) {
            it.value()->restartPending = false;
            localIds << it.key();
        }
    }
    for (const QString& sid : localIds) {
        stopServer(sid);
    }
    for (const QString& sid : localIds) {
        const auto it = m_handles.find(sid);
        if (it == m_handles.end() || !it.value() || !it.value()->process) continue;
        if (it.value()->process->state() != QProcess::NotRunning) {
            if (!it.value()->process->waitForFinished(6000)) {
                it.value()->process->terminate();
                if (!it.value()->process->waitForFinished(2000)) {
                    it.value()->process->kill();
                    it.value()->process->waitForFinished(1000);
                }
            }
        }
    }
}

void ServerProcessManager::setSupervisorClient(ServerSupervisorClient* supervisor) {
    if (m_supervisor == supervisor) return;
    m_supervisor = supervisor;
    if (!m_supervisor) return;

    connect(m_supervisor, &ServerSupervisorClient::remoteServerStateChanged,
            this, [this](const QString& sid, DedicatedServerState st, const QString& detail) {
        if (st == DedicatedServerState::Running) {
            m_lastErrors.remove(sid);
            emit serverReady(sid);
        }
        emit serverStateChanged(sid, st, detail);
    });
    connect(m_supervisor, &ServerSupervisorClient::remoteConsoleLineReceived,
            this, [this](const QString& sid, const ServerConsoleLine& line) {
        auto& buf = m_consoleBuffers[sid];
        if (buf.size() >= kMaxConsoleLines) buf.removeFirst();
        buf.push_back(line);
        emit consoleLineAdded(sid, line);
    });
    connect(m_supervisor, &ServerSupervisorClient::remoteServerStopped,
            this, [this](const QString& sid, int exitCode, bool crashed) {
        emit serverStopped(sid, exitCode, crashed);
    });
    connect(m_supervisor, &ServerSupervisorClient::remoteServerError,
            this, [this](const QString& sid, const QString& title, const QString& msg) {
        m_lastErrors[sid] = msg;
        emit serverError(sid, title, msg);
    });
    connect(m_supervisor, &ServerSupervisorClient::connectedToSupervisor,
            this, [this](qint64, int) {
        // Restore bounded console history for all rediscovered active servers (§13)
        for (const QString& sid : m_supervisor->remoteActiveServerIds()) {
            QVector<ServerConsoleLine> lines;
            if (m_supervisor->fetchConsoleHistory(sid, &lines, 500) && !lines.isEmpty()) {
                m_consoleBuffers[sid] = lines;
            }
        }
    });
}

bool ServerProcessManager::isServerHostedInBackground(const QString& serverId) const {
    return m_supervisor && m_supervisor->isConnected() && m_supervisor->hasRemoteServer(serverId);
}

int ServerProcessManager::backgroundHostedServerCount() const {
    return (m_supervisor && m_supervisor->isConnected()) ? m_supervisor->remoteRunningServerCount() : 0;
}

int ServerProcessManager::localInProcessServerCount() const {
    int cnt = 0;
    for (auto it = m_handles.constBegin(); it != m_handles.constEnd(); ++it) {
        if (!it.value()) continue;
        const auto s = it.value()->state;
        if (s == DedicatedServerState::Starting || s == DedicatedServerState::Running || s == DedicatedServerState::Stopping) {
            ++cnt;
        }
    }
    return cnt;
}

bool ServerProcessManager::isServerReadyLogLine(const QString& line) {
    // Official Minecraft dedicated server readiness message across Vanilla, Fabric, Forge, NeoForge:
    // "[12:34:56] [Server thread/INFO]: Done (2.341s)! For help, type \"help\""
    static const QRegularExpression rx(
        QStringLiteral(R"(Done\s*\([0-9]+(?:[.,][0-9]+)?s\)!.*For\s+help)"),
        QRegularExpression::CaseInsensitiveOption);
    return rx.match(line).hasMatch();
}

bool ServerProcessManager::sanitizeConsoleCommand(const QString& rawInput,
                                                  QString* cleanedOut,
                                                  QString* errorOut) {
    QString cmd = rawInput.trimmed();
    if (cmd.isEmpty()) {
        if (errorOut) *errorOut = "Command cannot be empty.";
        return false;
    }
    if (cmd.contains('\n') || cmd.contains('\r') || cmd.contains('\0')) {
        if (errorOut) *errorOut = "Server console commands must be a single line (no embedded newlines).";
        return false;
    }
    if (cleanedOut) *cleanedOut = cmd;
    return true;
}

ServerLaunchCommand ServerProcessManager::buildLaunchCommand(const DedicatedServerRecord& server,
                                                             const QVector<JavaRuntime>& javaRuntimes,
                                                             const MinecraftJavaRequirement& javaReq,
                                                             const QString& globalDefaultJavaPath,
                                                             int totalSystemRamMb) {
    ServerLaunchCommand cmd;
    cmd.workingDirectory = server.runtimeDir;

    QString verifyErr;
    if (!ServerInstallerService::verifyServerInstallationOnDisk(server, &verifyErr)) {
        cmd.errorMessage = verifyErr;
        return cmd;
    }

    // Select compatible Java runtime (respecting per-server override)
    GameProfile synth = ServerConfigService::makeSyntheticServerProfile(server);
    synth.javaOverrideMode = server.javaOverrideMode;
    synth.useGlobalJava = (server.javaOverrideMode == JavaOverrideMode::InheritGlobal);
    synth.javaPath = server.javaPath;
    GlobalSettings gs;
    gs.defaultJavaPath = globalDefaultJavaPath;
    gs.autoSelectJava = true;
    const auto sel = JavaRuntimeService::selectJavaForProfile(synth, gs, javaRuntimes, javaReq);
    if (!sel.found || !sel.compatible || sel.executablePath.isEmpty()) {
        cmd.errorMessage = sel.statusMessage.isEmpty()
            ? QString("No compatible Java %1 runtime found for %2 %3.")
                  .arg(javaReq.recommendedMajor).arg(loaderName(server.loader), server.mcVersion)
            : sel.statusMessage;
        return cmd;
    }
    cmd.program = sel.executablePath;
    cmd.javaVersion = sel.version;

    // Memory bounds & desktop headroom warning (§20)
    const int minRam = qBound(256, server.minRamMb, 65536);
    const int maxRam = qBound(minRam, server.maxRamMb, 65536);
    if (totalSystemRamMb > 0) {
        const int remainingMb = totalSystemRamMb - maxRam;
        if (remainingMb < 4096) {
            cmd.warnings << QString("Allocated server RAM (%1 MiB) leaves only %2 MiB for the Minecraft client and OS (out of %3 MiB total).")
                                .arg(maxRam).arg(qMax(0, remainingMb)).arg(totalSystemRamMb);
        }
    }

    cmd.arguments << QString("-Xms%1M").arg(minRam);
    cmd.arguments << QString("-Xmx%1M").arg(maxRam);
    const QStringList extraJvm = splitJvmArgs(server.jvmArgs);
    for (const QString& a : extraJvm) {
        // Skip duplicate -Xms/-Xmx if user already entered them in custom args
        if (a.startsWith("-Xms") || a.startsWith("-Xmx")) continue;
        cmd.arguments << a;
    }

    // Loader-specific structured server invocation (§12, §13)
    if (server.loader == LoaderType::Vanilla) {
        cmd.arguments << "-jar" << "server.jar" << "nogui";
        cmd.launchDescription = "Official Vanilla server.jar (nogui)";
    } else if (server.loader == LoaderType::Fabric) {
        cmd.arguments << "-jar" << "fabric-server-launch.jar" << "nogui";
        cmd.launchDescription = QString("Official Fabric %1 server launcher (nogui)").arg(server.loaderVersion);
    } else if (server.loader == LoaderType::Forge || server.loader == LoaderType::NeoForge) {
        const QString unixArgsRel = ServerInstallerService::findLoaderUnixArgsRelativePath(
            server.runtimeDir, server.loader, server.mcVersion, server.loaderVersion);
        if (unixArgsRel.isEmpty()) {
            cmd.errorMessage = QString("Missing %1 generated unix_args.txt in server libraries.")
                                   .arg(loaderName(server.loader));
            return cmd;
        }
        cmd.arguments << ("@" + unixArgsRel) << "nogui";
        cmd.launchDescription = QString("Official %1 %2 (@%3, nogui)")
                                    .arg(loaderName(server.loader), server.loaderVersion, unixArgsRel);
    } else {
        cmd.errorMessage = "Unsupported server loader type.";
        return cmd;
    }

    cmd.ok = true;
    return cmd;
}

DedicatedServerState ServerProcessManager::serverState(const QString& serverId) const {
    if (m_installer && m_installer->isInstalling() && m_installer->installingServerId() == serverId) {
        return DedicatedServerState::Installing;
    }
    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->remoteServerInfo(serverId).state;
    }
    const auto it = m_handles.constFind(serverId);
    if (it != m_handles.constEnd() && it.value()) {
        return it.value()->state;
    }
    if (m_repo) {
        if (const auto* rec = m_repo->findById(serverId)) {
            if (rec->installState == ServerInstallState::NotInstalled) return DedicatedServerState::NotInstalled;
            if (rec->installState == ServerInstallState::Installing) return DedicatedServerState::Installing;
            if (rec->installState == ServerInstallState::Failed) return DedicatedServerState::Failed;
            return DedicatedServerState::Stopped;
        }
    }
    return DedicatedServerState::NotInstalled;
}

bool ServerProcessManager::isServerRunningOrBusy(const QString& serverId) const {
    const auto st = serverState(serverId);
    return st == DedicatedServerState::Installing
           || st == DedicatedServerState::Starting
           || st == DedicatedServerState::Running
           || st == DedicatedServerState::Stopping;
}

bool ServerProcessManager::isServerLocked(const QString& serverId) const {
    return isServerRunningOrBusy(serverId);
}

int ServerProcessManager::runningServerCount() const {
    return activeServerIds().size();
}

int ServerProcessManager::readyServerCount() const {
    int cnt = 0;
    for (const QString& sid : activeServerIds()) {
        if (serverState(sid) == DedicatedServerState::Running) ++cnt;
    }
    return cnt;
}

QStringList ServerProcessManager::activeServerIds() const {
    QStringList ids;
    QSet<QString> seen;
    if (m_supervisor && m_supervisor->isConnected()) {
        for (const QString& sid : m_supervisor->remoteActiveServerIds()) {
            seen.insert(sid);
            ids << sid;
        }
    }
    for (auto it = m_handles.constBegin(); it != m_handles.constEnd(); ++it) {
        if (!it.value()) continue;
        const auto s = it.value()->state;
        if ((s == DedicatedServerState::Starting || s == DedicatedServerState::Running || s == DedicatedServerState::Stopping)
            && !seen.contains(it.key())) {
            seen.insert(it.key());
            ids << it.key();
        }
    }
    return ids;
}

QString ServerProcessManager::lastErrorForServer(const QString& serverId) const {
    if (isServerHostedInBackground(serverId)) {
        const QString re = m_supervisor->remoteServerInfo(serverId).lastError;
        if (!re.isEmpty()) return re;
    }
    return m_lastErrors.value(serverId);
}

qint64 ServerProcessManager::serverPid(const QString& serverId) const {
    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->remoteServerInfo(serverId).pid;
    }
    const auto it = m_handles.constFind(serverId);
    if (it != m_handles.constEnd() && it.value()) {
        if (it.value()->process && it.value()->process->state() != QProcess::NotRunning) {
            return it.value()->process->processId();
        }
        return it.value()->pid;
    }
    return 0;
}

quint64 ServerProcessManager::serverStartTimeTicks(const QString& serverId) const {
    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->remoteServerInfo(serverId).startTimeTicks;
    }
    const auto it = m_handles.constFind(serverId);
    return (it != m_handles.constEnd() && it.value()) ? it.value()->startTimeTicks : 0;
}

ServerSkinSyncStatus ServerProcessManager::skinSyncStatus(const QString& serverId) const {
    if (isServerHostedInBackground(serverId)) {
        const auto info = m_supervisor->remoteServerInfo(serverId);
        ServerSkinSyncStatus st;
        st.running = info.skinSyncRunning;
        st.port = info.skinSyncPort;
        st.rootUrl = info.skinSyncUrl;
        st.skinCount = info.skinSyncCount;
        return st;
    }
    return m_skinSync.statusForServer(serverId);
}

const QVector<ServerConsoleLine>& ServerProcessManager::consoleLines(const QString& serverId) const {
    const auto it = m_consoleBuffers.constFind(serverId);
    return (it != m_consoleBuffers.constEnd()) ? it.value() : m_emptyConsole;
}

QString ServerProcessManager::consoleLogFilePath(const QString& serverId) const {
    if (!m_repo) return {};
    const auto* rec = m_repo->findById(serverId);
    if (!rec) return {};
    const QString mcLatest = rec->runtimeDir + "/logs/latest.log";
    if (QFileInfo::exists(mcLatest)) return mcLatest;
    return rec->rootDir + "/logs/launcher-console.log";
}

void ServerProcessManager::clearConsoleDisplay(const QString& serverId) {
    m_consoleBuffers[serverId].clear();
}

bool ServerProcessManager::startServer(const QString& serverId, QString* errorOut) {
    if (!m_repo || !m_versions || !m_javaService) {
        if (errorOut) *errorOut = "Server process manager dependencies are unavailable.";
        return false;
    }
    const auto* rec = m_repo->findById(serverId);
    if (!rec) {
        if (errorOut) *errorOut = "Dedicated server not found.";
        return false;
    }

    // 1. Prevent duplicate launches of the same server ID OR same runtime directory (§15, §11)
    if (isServerRunningOrBusy(serverId)) {
        if (errorOut) *errorOut = QString("Server '%1' is already %2.").arg(rec->name, dedicatedServerStateName(serverState(serverId)));
        return false;
    }

    // Delegate to persistent background hikoServerSupervisor when enabled (§10-§11)
    if (m_supervisor && m_settings && m_settings->backgroundHosting.enabled) {
        QString supErr;
        if (m_supervisor->ensureConnected(m_settings->backgroundHosting.startSupervisorOnDemand,
                                          m_settings->backgroundHosting.stopUnusedSupervisorWhenIdle,
                                          4000, &supErr)) {
            if (m_supervisor->hasRemoteServer(serverId)) {
                if (errorOut) *errorOut = QString("Server '%1' is already running in the background supervisor.").arg(rec->name);
                return false;
            }
            m_consoleBuffers[serverId].clear();
            return m_supervisor->startServer(serverId, errorOut);
        }
        // Only fall back to in-process if supervisor binary wasn't present (e.g. unit tests without supervisor)
        emit logMessage(LogSeverity::Warning, "Supervisor",
                        QString("Background supervisor unavailable (%1); falling back to in-process server execution.").arg(supErr));
    }
    const QString normDir = QDir::cleanPath(rec->runtimeDir);
    for (auto it = m_handles.constBegin(); it != m_handles.constEnd(); ++it) {
        if (!it.value()) continue;
        const auto s = it.value()->state;
        if ((s == DedicatedServerState::Starting || s == DedicatedServerState::Running || s == DedicatedServerState::Stopping)
            && QDir::cleanPath(it.value()->runtimeDir) == normDir) {
            if (errorOut) *errorOut = QString("Another server process is already running from directory '%1'.").arg(normDir);
            return false;
        }
    }

    // 2. Explicit Minecraft EULA enforcement (§14 — NEVER silently write eula=true!)
    if (!rec->eulaAccepted || !ServerConfigService::isEulaAcceptedOnDisk(rec->runtimeDir)) {
        const QString msg = QString("You must explicitly accept the official Minecraft EULA (%1) before starting '%2'.")
                                .arg(QString::fromLatin1(ServerConfigService::kMinecraftEulaUrl), rec->name);
        m_lastErrors[serverId] = msg;
        if (errorOut) *errorOut = msg;
        return false;
    }

    // 2b. Validate configured ZeroTier/LAN bind IP still exists locally (NEVER silently fall back to 0.0.0.0! §21)
    if (rec->networkMode != ServerNetworkMode::Localhost) {
        const auto liveIfaces = ZeroTierService::enumerateLocalInterfaces();
        const auto bindVal = ZeroTierService::validateServerNetworkBinding(*rec, liveIfaces, false);
        if (!bindVal.valid) {
            m_lastErrors[serverId] = bindVal.errorMessage;
            if (errorOut) *errorOut = bindVal.errorMessage;
            return false;
        }
    }

    // 3. Check port availability before launching (read actual server.properties port/ip ONLY if file exists, §19)
    QString effectiveIp = rec->bindAddress;
    int effectivePort = rec->port;
    if (QFileInfo::exists(rec->runtimeDir + "/server.properties")) {
        ServerPropertiesDocument propDoc;
        if (ServerConfigService::loadPropertiesFile(rec->runtimeDir, &propDoc)) {
            const auto propCfg = propDoc.toConfig();
            if (propDoc.hasKey("server-ip")) effectiveIp = propCfg.serverIp;
            if (propDoc.hasKey("server-port")) effectivePort = propCfg.serverPort;
        }
    }
    QString portErr;
    if (!ServerConfigService::checkPortAvailable(effectiveIp, effectivePort, &portErr)) {
        m_lastErrors[serverId] = portErr;
        if (errorOut) *errorOut = portErr;
        return false;
    }

    // 4. Build verified loader-specific Java command
    const auto javaReq = m_versions->javaRequirementForVersion(rec->mcVersion, rec->loader);
    const QString defJava = m_settings ? m_settings->defaultJavaPath : QString();
    const int totalRam = m_sysInfo ? m_sysInfo->totalRamMb : 16384;
    const auto cmd = buildLaunchCommand(*rec, m_javaService->runtimes(), javaReq, defJava, totalRam);
    if (!cmd.ok) {
        m_lastErrors[serverId] = cmd.errorMessage;
        if (errorOut) *errorOut = cmd.errorMessage;
        return false;
    }

    // 5. Prepare runtime handle & full disk console log
    auto handle = std::make_shared<RunningHandle>();
    handle->serverId = serverId;
    handle->serverName = rec->name;
    handle->runtimeDir = rec->runtimeDir;
    handle->state = DedicatedServerState::Starting;

    QDir().mkpath(rec->rootDir + "/logs");
    handle->logFile.setFileName(rec->rootDir + "/logs/launcher-console.log");
    if (!handle->logFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        emit logMessage(LogSeverity::Warning, "Servers",
                        "Could not open launcher-console.log for " + rec->name);
    }

    handle->process = new QProcess(this);
    handle->process->setProgram(cmd.program);
    handle->process->setArguments(cmd.arguments);
    handle->process->setWorkingDirectory(cmd.workingDirectory);
    handle->process->setProcessEnvironment(QProcessEnvironment::systemEnvironment());

    RunningHandle* rawH = handle.get();
    m_handles[serverId] = handle;
    m_lastErrors.remove(serverId);

    appendConsoleLine(serverId, QString("[hikoLauncher] Starting '%1' (%2 %3) via %4")
                                    .arg(rec->name, loaderName(rec->loader), rec->mcVersion, cmd.launchDescription), false);
    appendConsoleLine(serverId, QString("[hikoLauncher] Java: %1 (%2) | RAM: %3–%4 MiB | Bind: %5:%6")
                                    .arg(cmd.program, cmd.javaVersion)
                                    .arg(rec->minRamMb).arg(rec->maxRamMb)
                                    .arg(effectiveIp.isEmpty() ? QStringLiteral("0.0.0.0") : effectiveIp)
                                    .arg(effectivePort), false);
    for (const QString& w : cmd.warnings) {
        LogSeverity sev = LogSeverity::Warning;
        appendConsoleLine(serverId, "[hikoLauncher WARNING] " + w, true, &sev);
    }

    // 5b. Start optional per-server CustomSkinAPI multiplayer skin sync endpoint on the exact bound IP (§8, §10, §12)
    if (rec->skinSyncEnabled) {
        const QString skinBind = effectiveIp.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : effectiveIp.trimmed();
        const int skinPort = rec->effectiveSkinSyncPort();
        QString skinErr;
        if (m_skinSync.startForServer(serverId, rec->rootDir, rec->name, skinBind, skinPort, rec->skinSyncToken, &skinErr)) {
            const auto st = m_skinSync.statusForServer(serverId);
            appendConsoleLine(serverId,
                              QString("[hikoLauncher] Multiplayer skin sync active at %1 (%2 stored skin%3)")
                                  .arg(st.rootUrl).arg(st.skinCount).arg(st.skinCount == 1 ? "" : "s"),
                              false);
        } else {
            LogSeverity sev = LogSeverity::Warning;
            appendConsoleLine(serverId, "[hikoLauncher WARNING] Skin sync did not start: " + skinErr, true, &sev);
        }
    }

    connect(rawH->process, &QProcess::started, this, [this, serverId]() {
        const auto it = m_handles.find(serverId);
        if (it == m_handles.end() || !it.value() || !it.value()->process) return;
        auto& h = *it.value();
        h.pid = h.process->processId();
        const auto procRead = ServerMetricsService::readLinuxProcessMetrics(h.pid, false, 0, nullptr);
        h.startTimeTicks = procRead.valid ? procRead.startTimeTicks : 0;
        emit serverProcessStarted(serverId, h.pid, h.startTimeTicks);
    });

    connect(rawH->process, &QProcess::readyReadStandardOutput, this, [this, serverId]() {
        const auto it = m_handles.find(serverId);
        if (it == m_handles.end() || !it.value() || !it.value()->process) return;
        const QString text = QString::fromUtf8(it.value()->process->readAllStandardOutput());
        for (const QString& line : text.split('\n', Qt::SkipEmptyParts)) {
            appendConsoleLine(serverId, line.trimmed(), false);
        }
    });

    connect(rawH->process, &QProcess::readyReadStandardError, this, [this, serverId]() {
        const auto it = m_handles.find(serverId);
        if (it == m_handles.end() || !it.value() || !it.value()->process) return;
        const QString text = QString::fromUtf8(it.value()->process->readAllStandardError());
        for (const QString& line : text.split('\n', Qt::SkipEmptyParts)) {
            appendConsoleLine(serverId, line.trimmed(), true);
        }
    });

    connect(rawH->process, &QProcess::errorOccurred, this, [this, serverId](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart) return;
        const auto it = m_handles.find(serverId);
        if (it == m_handles.end() || !it.value()) return;
        auto& h = *it.value();
        h.gracefulStopTimer.stop();
        const QString msg = h.process
            ? ProcessSignalGuard::describeProcessFailure(
                  "Dedicated server " + h.serverName, *h.process, false, false, 0, h.process->errorString())
            : QStringLiteral("Failed to start dedicated server process.");
        LogSeverity sev = LogSeverity::Error;
        appendConsoleLine(serverId, "[hikoLauncher ERROR] " + msg, true, &sev);
        if (h.logFile.isOpen()) h.logFile.close();
        if (h.process) { h.process->deleteLater(); h.process = nullptr; }
        m_skinSync.stopForServer(serverId);
        m_lastErrors[serverId] = msg;
        setRuntimeState(serverId, DedicatedServerState::Failed, msg);
        emit serverError(serverId, "Server Failed to Start", msg);
    });

    connect(rawH->process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, serverId](int exitCode, QProcess::ExitStatus status) {
        const auto it = m_handles.find(serverId);
        if (it == m_handles.end() || !it.value()) return;
        auto& h = *it.value();
        h.gracefulStopTimer.stop();

        if (h.process) {
            const QString remOut = QString::fromUtf8(h.process->readAllStandardOutput());
            for (const QString& l : remOut.split('\n', Qt::SkipEmptyParts)) appendConsoleLine(serverId, l.trimmed(), false);
            const QString remErr = QString::fromUtf8(h.process->readAllStandardError());
            for (const QString& l : remErr.split('\n', Qt::SkipEmptyParts)) appendConsoleLine(serverId, l.trimmed(), true);
            h.process->deleteLater();
            h.process = nullptr;
        }
        h.pid = 0;
        h.startTimeTicks = 0;
        m_skinSync.stopForServer(serverId);

        const bool crashed = !h.stopRequested && !h.forceKillRequested && ((status == QProcess::CrashExit) || (exitCode != 0));
        const bool shouldRestart = h.restartPending && !crashed;
        h.restartPending = false;

        LogSeverity sev = crashed ? LogSeverity::Error : LogSeverity::Info;
        appendConsoleLine(serverId,
                          QString("[hikoLauncher] Dedicated server '%1' stopped (exit code %2%3).")
                              .arg(h.serverName).arg(exitCode)
                              .arg(crashed ? " — unexpected exit" : ""),
                          crashed, &sev);
        if (h.logFile.isOpen()) h.logFile.close();

        if (crashed) {
            const QString msg = QString("Dedicated server '%1' exited unexpectedly with code %2. Check Console/Logs for details.")
                                    .arg(h.serverName).arg(exitCode);
            m_lastErrors[serverId] = msg;
            setRuntimeState(serverId, DedicatedServerState::Failed, msg);
            emit serverError(serverId, "Server Exited Unexpectedly", msg);
        } else {
            setRuntimeState(serverId, DedicatedServerState::Stopped, "Stopped cleanly");
        }
        emit serverStopped(serverId, exitCode, crashed);

        if (shouldRestart) {
            QTimer::singleShot(400, this, [this, serverId]() {
                QString rErr;
                if (!startServer(serverId, &rErr)) {
                    emit serverError(serverId, "Server Restart Failed", rErr);
                }
            });
        }
    });

    rawH->gracefulStopTimer.setSingleShot(true);
    connect(&rawH->gracefulStopTimer, &QTimer::timeout, this, [this, serverId]() {
        const auto it = m_handles.find(serverId);
        if (it == m_handles.end() || !it.value() || !it.value()->process) return;
        if (it.value()->process->state() != QProcess::NotRunning) {
            LogSeverity sev = LogSeverity::Warning;
            appendConsoleLine(serverId,
                              "[hikoLauncher WARNING] Server has not exited after graceful 'stop' command. "
                              "Wait for world save to complete or use Force Stop as an explicit fallback.",
                              true, &sev);
        }
    });

    setRuntimeState(serverId, DedicatedServerState::Starting, "Starting server JVM...");
    rawH->process->setProcessEnvironment(ProcessSignalGuard::cleanChildEnvironment());
    rawH->process->start();
    return true;
}

bool ServerProcessManager::stopServer(const QString& serverId, QString* errorOut) {
    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->stopServer(serverId, errorOut);
    }
    const auto it = m_handles.find(serverId);
    if (it == m_handles.end() || !it.value() || !it.value()->process
        || it.value()->process->state() == QProcess::NotRunning) {
        if (errorOut) *errorOut = "Server is not currently running.";
        return false;
    }
    auto& h = *it.value();
    h.stopRequested = true;
    setRuntimeState(serverId, DedicatedServerState::Stopping, "Saving worlds & stopping gracefully...");
    appendConsoleLine(serverId, "[hikoLauncher] Sending graceful 'stop' command to server console...", false);

    // Send standard Minecraft 'stop' command to server stdin (§15)
    h.process->write("stop\n");
    h.process->waitForBytesWritten(1500);
    h.gracefulStopTimer.start(kGracefulStopTimeoutMs);
    return true;
}

bool ServerProcessManager::forceKillServer(const QString& serverId, QString* errorOut) {
    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->forceStopServer(serverId, errorOut);
    }
    const auto it = m_handles.find(serverId);
    if (it == m_handles.end() || !it.value() || !it.value()->process
        || it.value()->process->state() == QProcess::NotRunning) {
        if (errorOut) *errorOut = "Server is not currently running.";
        return false;
    }
    auto& h = *it.value();
    h.forceKillRequested = true;
    h.stopRequested = true;
    h.gracefulStopTimer.stop();
    LogSeverity sev = LogSeverity::Warning;
    appendConsoleLine(serverId, "[hikoLauncher WARNING] Force-terminating ONLY this server process (PID "
                                    + QString::number(h.process->processId()) + ").", true, &sev);
    setRuntimeState(serverId, DedicatedServerState::Stopping, "Force stopping...");
    // Kill ONLY this specific QProcess — NEVER unrelated Java processes (§15)!
    h.process->kill();
    return true;
}

bool ServerProcessManager::restartServer(const QString& serverId, QString* errorOut) {
    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->restartServer(serverId, errorOut);
    }
    const auto st = serverState(serverId);
    if (st == DedicatedServerState::Stopped || st == DedicatedServerState::Failed) {
        return startServer(serverId, errorOut);
    }
    const auto it = m_handles.find(serverId);
    if (it == m_handles.end() || !it.value() || !it.value()->process) {
        return startServer(serverId, errorOut);
    }
    it.value()->restartPending = true;
    return stopServer(serverId, errorOut);
}

bool ServerProcessManager::sendCommand(const QString& serverId,
                                       const QString& rawCommand,
                                       QString* errorOut) {
    QString cleaned;
    if (!sanitizeConsoleCommand(rawCommand, &cleaned, errorOut)) return false;

    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->sendCommand(serverId, cleaned, errorOut);
    }

    const auto it = m_handles.find(serverId);
    if (it == m_handles.end() || !it.value() || !it.value()->process
        || it.value()->process->state() != QProcess::Running) {
        if (errorOut) *errorOut = "Server is not running; cannot send console command.";
        return false;
    }

    auto& h = *it.value();
    appendConsoleLine(serverId, "> " + cleaned, false);
    const QByteArray payload = (cleaned + "\n").toUtf8();
    const qint64 written = h.process->write(payload);
    if (written != payload.size()) {
        if (errorOut) *errorOut = "Failed writing command to server standard input.";
        return false;
    }
    h.process->waitForBytesWritten(1000);
    return true;
}

bool ServerProcessManager::requestTpsSample(const QString& serverId, QString* errorOut) {
    if (serverState(serverId) != DedicatedServerState::Running) {
        if (errorOut) *errorOut = "Server must be Running before sampling TPS/MSPT.";
        return false;
    }
    if (isServerHostedInBackground(serverId)) {
        return m_supervisor->sampleTps(serverId, errorOut);
    }
    return sendCommand(serverId, QStringLiteral("tick query"), errorOut);
}

void ServerProcessManager::stopAllServersGracefully(int maxWaitMs) {
    if (m_supervisor && m_supervisor->isConnected() && m_supervisor->remoteRunningServerCount() > 0) {
        m_supervisor->stopAllServers(maxWaitMs);
    }
    QStringList toStop;
    for (auto it = m_handles.begin(); it != m_handles.end(); ++it) {
        if (it.value() && it.value()->process && it.value()->process->state() != QProcess::NotRunning) {
            it.value()->restartPending = false;
            toStop << it.key();
        }
    }
    for (const QString& sid : toStop) {
        stopServer(sid);
    }
    for (const QString& sid : toStop) {
        const auto it = m_handles.find(sid);
        if (it == m_handles.end() || !it.value() || !it.value()->process) continue;
        if (it.value()->process->state() != QProcess::NotRunning) {
            if (!it.value()->process->waitForFinished(maxWaitMs)) {
                it.value()->process->terminate();
                if (!it.value()->process->waitForFinished(3000)) {
                    it.value()->process->kill();
                    it.value()->process->waitForFinished(1000);
                }
            }
        }
    }
}

void ServerProcessManager::appendConsoleLine(const QString& serverId,
                                             const QString& rawText,
                                             bool isStderr,
                                             LogSeverity* sevOverride) {
    if (rawText.isEmpty()) return;

    LogSeverity sev = isStderr ? LogSeverity::Warning : LogSeverity::Info;
    if (sevOverride) {
        sev = *sevOverride;
    } else if (rawText.contains("/ERROR]", Qt::CaseInsensitive)
               || rawText.contains("/FATAL]", Qt::CaseInsensitive)
               || rawText.contains("Exception", Qt::CaseInsensitive)
               || rawText.contains("FAILED TO BIND TO PORT", Qt::CaseInsensitive)) {
        sev = LogSeverity::Error;
    } else if (rawText.contains("/WARN]", Qt::CaseInsensitive)) {
        sev = LogSeverity::Warning;
    }

    ServerConsoleLine entry;
    entry.timestamp = nowTimeShort();
    entry.severity = sev;
    entry.text = rawText;
    entry.isStderr = isStderr;

    // Persist complete output to disk log, while keeping in-memory console strictly bounded (§16)
    const auto hit = m_handles.find(serverId);
    if (hit != m_handles.end() && hit.value() && hit.value()->logFile.isOpen()) {
        hit.value()->logFile.write(QString("[%1] %2\n").arg(entry.timestamp, entry.text).toUtf8());
        hit.value()->logFile.flush();
    }

    auto& buf = m_consoleBuffers[serverId];
    if (buf.size() >= kMaxConsoleLines) {
        buf.removeFirst();
    }
    buf.push_back(entry);
    emit consoleLineAdded(serverId, entry);

    // Transition Starting -> Running ONLY on verified Minecraft server readiness output (§15)!
    if (hit != m_handles.end() && hit.value() && hit.value()->state == DedicatedServerState::Starting) {
        if (isServerReadyLogLine(rawText)) {
            if (m_repo) m_repo->markLastLaunched(serverId);
            setRuntimeState(serverId, DedicatedServerState::Running, "Server ready and accepting connections");
            emit logMessage(LogSeverity::Info, "Servers",
                            QString("Dedicated server '%1' is now Running and ready.").arg(hit.value()->serverName));
            emit serverReady(serverId);
        }
    }
}

void ServerProcessManager::setRuntimeState(const QString& serverId,
                                           DedicatedServerState state,
                                           const QString& detail) {
    const auto it = m_handles.find(serverId);
    if (it != m_handles.end() && it.value()) {
        it.value()->state = state;
    }
    emit serverStateChanged(serverId, state, detail);
}

} // namespace hiko
