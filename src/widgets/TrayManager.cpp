#include "TrayManager.h"
#include "IconFactory.h"

namespace hiko {

TrayManager::TrayManager(AppState* state, QObject* parent)
    : QObject(parent), m_state(state) {
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        m_tray = new QSystemTrayIcon(IconFactory::appLogoIcon(32), this);
        m_tray->setToolTip("hikoLauncher");
        m_menu = new QMenu();
        m_tray->setContextMenu(m_menu);

        connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
            if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) {
                emit openLauncherRequested();
            }
        });
        connect(m_state, &AppState::serversChanged, this, &TrayManager::rebuildMenu);
        rebuildMenu();
    }
}

bool TrayManager::isAvailable() const {
    return m_tray != nullptr;
}

void TrayManager::show() {
    if (m_tray) m_tray->show();
}

void TrayManager::showBackgroundNotice() {
    if (!m_tray) return;
    const int running = m_state->runningServerCount();
    m_tray->showMessage(
        "hikoLauncher running in background",
        running > 0
            ? QString("%1 local server(s) remain active (mock). Click tray icon to reopen.").arg(running)
            : "hikoLauncher is minimized to the system tray. Click the icon to reopen.",
        QSystemTrayIcon::Information, 3500);
}

void TrayManager::rebuildMenu() {
    if (!m_menu) return;
    m_menu->clear();

    auto* openAct = m_menu->addAction("Open hikoLauncher");
    connect(openAct, &QAction::triggered, this, &TrayManager::openLauncherRequested);

    const int running = m_state->runningServerCount();
    auto* statusAct = m_menu->addAction(
        running > 0 ? QString("Server Status: %1 Running (Mock)").arg(running)
                    : "Server Status: No Running Servers");
    connect(statusAct, &QAction::triggered, this, &TrayManager::openServersPageRequested);

    auto* runningMenu = m_menu->addMenu("Running Servers");
    if (running == 0) {
        auto* none = runningMenu->addAction("No active servers");
        none->setEnabled(false);
    } else {
        for (const auto& s : m_state->servers()) {
            if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) {
                auto* act = runningMenu->addAction(QString("%1 (%2:%3)").arg(s.name, s.address).arg(s.port));
                const QString id = s.id;
                connect(act, &QAction::triggered, this, [this, id]() {
                    emit openServerManagerRequested(id);
                });
            }
        }
    }

    auto* stopAllAct = m_menu->addAction("Stop All Servers (Mock)");
    stopAllAct->setEnabled(running > 0);
    connect(stopAllAct, &QAction::triggered, this, [this]() {
        m_state->stopAllServersMock();
    });

    m_menu->addSeparator();
    auto* exitAct = m_menu->addAction("Exit hikoLauncher");
    connect(exitAct, &QAction::triggered, this, &TrayManager::exitRequested);
}

} // namespace hiko
