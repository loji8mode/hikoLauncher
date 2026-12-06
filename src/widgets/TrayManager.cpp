#include "TrayManager.h"
#include "IconFactory.h"

namespace hiko {

TrayManager::TrayManager(AppState* state, QObject* parent)
    : QObject(parent), m_state(state) {
    m_enabled = m_state ? m_state->settings().tray.enableSystemTray : true;
    m_lastKnownAvailable = QSystemTrayIcon::isSystemTrayAvailable();

    if (m_enabled && m_lastKnownAvailable) {
        ensureTrayCreated();
    }

    // Event-driven updates from AppState & MinecraftLauncherService (no continuous busy polling).
    if (m_state) {
        connect(m_state, &AppState::serversChanged, this, &TrayManager::refreshState);
        connect(m_state, &AppState::launchStateChanged, this, &TrayManager::refreshState);
        connect(m_state, &AppState::tasksChanged, this, &TrayManager::refreshState);
        connect(&m_state->launcherService(), &MinecraftLauncherService::gameProcessStarted,
                this, [this](const QString&, qint64) { refreshState(); });
        connect(&m_state->launcherService(), &MinecraftLauncherService::gameReadyConfirmed,
                this, [this](const QString&) { refreshState(); });
        connect(&m_state->launcherService(), &MinecraftLauncherService::gameExited,
                this, [this](const QString&, const CrashDiagnosticReport&) { refreshState(); });
    }

    // Bounded startup check only if no tray was ready at startup (e.g., slow desktop panel startup).
    // Stops automatically once available or after 5 light checks so idle CPU stays zero.
    m_availabilityTimer.setInterval(4000);
    connect(&m_availabilityTimer, &QTimer::timeout, this, &TrayManager::checkAvailability);
    if (m_enabled && !m_lastKnownAvailable) {
        m_availabilityTimer.start();
    }
}

TrayManager::~TrayManager() {
    m_availabilityTimer.stop();
    destroyTray();
}

bool TrayManager::isSystemTrayAvailable() const {
    return QSystemTrayIcon::isSystemTrayAvailable();
}

bool TrayManager::isActive() const {
    return m_enabled && m_tray != nullptr && m_tray->isVisible() && QSystemTrayIcon::isSystemTrayAvailable();
}

QString TrayManager::diagnosticStatusText() const {
    const bool avail = QSystemTrayIcon::isSystemTrayAvailable();
    if (!m_enabled) {
        return avail
            ? QStringLiteral("System tray is available on this desktop, but tray integration is disabled in Settings.")
            : QStringLiteral("System tray integration is disabled (no desktop system tray detected).");
    }
    if (!avail) {
        return QStringLiteral("No usable desktop system tray detected — launcher will minimize or remain visible instead of hiding.");
    }
    return QStringLiteral("Native desktop system tray active (hikoLauncher icon visible in system tray).");
}

void TrayManager::ensureTrayCreated() {
    if (m_tray) {
        if (!m_tray->isVisible()) m_tray->show();
        refreshState();
        return;
    }
    if (!QSystemTrayIcon::isSystemTrayAvailable()) return;

    m_tray = new QSystemTrayIcon(IconFactory::appLogoIcon(32), this);
    m_menu = new QMenu();
    m_tray->setContextMenu(m_menu);

    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            emit openLauncherRequested();
        }
    });

    rebuildMenu();
    updateToolTip();
    m_tray->show();
}

void TrayManager::destroyTray() {
    if (m_tray) {
        m_tray->hide();
        m_tray->setContextMenu(nullptr);
        delete m_tray;
        m_tray = nullptr;
    }
    if (m_menu) {
        delete m_menu;
        m_menu = nullptr;
    }
}

void TrayManager::setMainWindowVisible(bool visible) {
    if (m_mainWindowVisible == visible) return;
    m_mainWindowVisible = visible;
    rebuildMenu();
}

void TrayManager::applyPreferences(const TrayPreferences& prefs) {
    m_enabled = prefs.enableSystemTray;
    const bool avail = QSystemTrayIcon::isSystemTrayAvailable();
    const bool availChanged = (avail != m_lastKnownAvailable);
    m_lastKnownAvailable = avail;

    if (!m_enabled) {
        m_availabilityTimer.stop();
        destroyTray();
    } else if (avail) {
        m_availabilityTimer.stop();
        ensureTrayCreated();
    } else {
        destroyTray();
        m_availabilityRetries = 0;
        if (!m_availabilityTimer.isActive()) m_availabilityTimer.start();
    }

    if (availChanged) {
        emit availabilityChanged(avail);
    }
    refreshState();
}

void TrayManager::checkAvailability() {
    const bool avail = QSystemTrayIcon::isSystemTrayAvailable();
    if (avail != m_lastKnownAvailable) {
        m_lastKnownAvailable = avail;
        if (m_enabled && avail) {
            ensureTrayCreated();
            m_availabilityTimer.stop();
        } else if (!avail) {
            destroyTray();
        }
        emit availabilityChanged(avail);
        return;
    }
    if (++m_availabilityRetries >= 5) {
        m_availabilityTimer.stop();
    }
}

void TrayManager::refreshState() {
    if (!m_tray) return;
    rebuildMenu();
    updateToolTip();
}

void TrayManager::showAutoHideNotice(const QString& profileName) {
    if (!isActive() || !QSystemTrayIcon::supportsMessages()) return;
    m_tray->showMessage(
        "hikoLauncher hidden to system tray",
        QString("Minecraft (%1) is running. Click the hikoLauncher tray icon to reopen.")
            .arg(profileName.isEmpty() ? QStringLiteral("Game") : profileName),
        QSystemTrayIcon::Information, 3000);
}

void TrayManager::showBackgroundNotice() {
    if (!isActive() || !QSystemTrayIcon::supportsMessages()) return;
    const int runningSrv = m_state ? m_state->runningServerCount() : 0;
    const int runningGames = m_state ? m_state->launcherService().runningGameCount() : 0;
    QString msg;
    if (runningGames > 0 && runningSrv > 0) {
        msg = QString("%1 game(s) and %2 local server(s) remain active. Click the tray icon to reopen.")
                  .arg(runningGames).arg(runningSrv);
    } else if (runningSrv > 0) {
        msg = QString("%1 local server(s) remain active in the background. Click the tray icon to reopen.")
                  .arg(runningSrv);
    } else if (runningGames > 0) {
        msg = QString("%1 Minecraft game(s) remain active. Click the tray icon to reopen.").arg(runningGames);
    } else {
        msg = QStringLiteral("hikoLauncher is running in the system tray. Click the icon to reopen.");
    }
    m_tray->showMessage("hikoLauncher in System Tray", msg, QSystemTrayIcon::Information, 3000);
}

void TrayManager::updateToolTip() {
    if (!m_tray || !m_state) return;
    const int games = m_state->launcherService().runningGameCount();
    const int servers = m_state->runningServerCount();
    const int tasks = m_state->activeTaskCount();

    QStringList parts;
    if (games > 0) {
        const auto* prof = m_state->findTarget(m_state->launcherService().activeProfileId());
        if (games == 1 && prof) {
            parts << QString("Playing %1").arg(prof->name);
        } else {
            parts << QString("%1 Minecraft game%2 running").arg(games).arg(games == 1 ? "" : "s");
        }
    }
    if (servers > 0) {
        const int bg = m_state->serverProcessManager().backgroundHostedServerCount();
        parts << QString("%1 local server%2 running%3")
                     .arg(servers).arg(servers == 1 ? "" : "s")
                     .arg(bg > 0 ? QString(" (%1 background)").arg(bg) : QString());
    }
    if (tasks > 0) {
        parts << QString("%1 active download%2").arg(tasks).arg(tasks == 1 ? "" : "s");
    }

    if (parts.isEmpty()) {
        m_tray->setToolTip("hikoLauncher — Idle");
    } else {
        m_tray->setToolTip(QString("hikoLauncher — %1").arg(parts.join(" • ")));
    }
}

void TrayManager::rebuildMenu() {
    if (!m_menu || !m_state) return;
    m_menu->clear();

    // 1. Show / Hide hikoLauncher
    auto* showAct = m_menu->addAction(m_mainWindowVisible ? "Show / Focus hikoLauncher" : "Show hikoLauncher");
    connect(showAct, &QAction::triggered, this, &TrayManager::openLauncherRequested);
    if (m_mainWindowVisible) {
        auto* hideAct = m_menu->addAction("Hide to System Tray");
        connect(hideAct, &QAction::triggered, this, &TrayManager::hideToTrayRequested);
    }

    m_menu->addSeparator();

    // 2. Running Games submenu
    const QStringList runningIds = m_state->launcherService().runningGameProfileIds();
    auto* gamesMenu = m_menu->addMenu(
        runningIds.isEmpty() ? QStringLiteral("Running Games (0)")
                             : QString("Running Games (%1)").arg(runningIds.size()));
    if (runningIds.isEmpty()) {
        auto* none = gamesMenu->addAction("No running Minecraft games");
        none->setEnabled(false);
    } else {
        for (const QString& pid : runningIds) {
            const auto* prof = m_state->findTarget(pid);
            const QString label = prof ? QString("%1 (MC %2)").arg(prof->name, prof->mcVersion) : pid;
            auto* gameAct = gamesMenu->addAction(label + " — View Logs");
            connect(gameAct, &QAction::triggered, this, [this, pid]() {
                emit openGameLogsRequested(pid);
            });
        }
    }

    // 3. Local Servers quick access + running servers list
    const int runningSrv = m_state->runningServerCount();
    auto* serversAct = m_menu->addAction(
        runningSrv > 0 ? QString("Local Servers (%1 Running)").arg(runningSrv)
                       : QStringLiteral("Local Servers"));
    connect(serversAct, &QAction::triggered, this, &TrayManager::openServersPageRequested);

    if (runningSrv > 0) {
        auto* srvMenu = m_menu->addMenu(QString("Running Servers (%1)").arg(runningSrv));
        for (const auto& s : m_state->dedicatedServers()) {
            const auto st = m_state->serverProcessManager().serverState(s.id);
            if (st == DedicatedServerState::Running || st == DedicatedServerState::Starting || st == DedicatedServerState::Stopping) {
                const bool bg = m_state->serverProcessManager().isServerHostedInBackground(s.id);
                auto* act = srvMenu->addAction(
                    QString("%1 (%2 — %3%4)")
                        .arg(s.name, s.displayConnectAddress(), dedicatedServerStateName(st),
                             bg ? QStringLiteral(", Background") : QString()));
                const QString id = s.id;
                connect(act, &QAction::triggered, this, [this, id]() {
                    emit openServerManagerRequested(id);
                });
            }
        }
    }

    // 4. Active Downloads (shown when downloads/tasks exist or always accessible)
    const int activeTasks = m_state->activeTaskCount();
    auto* dlAct = m_menu->addAction(
        activeTasks > 0 ? QString("Active Downloads (%1)").arg(activeTasks)
                        : QStringLiteral("Downloads"));
    connect(dlAct, &QAction::triggered, this, &TrayManager::openDownloadsRequested);

    m_menu->addSeparator();

    // 5. Safe Quit action (MainWindow confirms if games/servers/transactions are active)
    auto* quitAct = m_menu->addAction("Quit hikoLauncher");
    connect(quitAct, &QAction::triggered, this, &TrayManager::quitRequested);
}

} // namespace hiko
