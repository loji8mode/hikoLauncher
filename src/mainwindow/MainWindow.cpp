#include "MainWindow.h"

#include "../dialogs/AccountManagerDialog.h"
#include "../dialogs/SystemDialogs.h"
#include "../pages/BackupsPage.h"
#include "../pages/ContentBrowserPage.h"
#include "../pages/DownloadsTasksPage.h"
#include "../pages/HomePlayPage.h"
#include "../pages/InstancesPage.h"
#include "../pages/LocalServersPage.h"
#include "../pages/SettingsPage.h"
#include "../pages/TemplatesPage.h"
#include "../pages/VersionsPage.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QApplication>
#include <QCloseEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace hiko {

MainWindow::MainWindow(AppState* state, ThemeManager* themeManager, QWidget* parent)
    : QMainWindow(parent), m_state(state), m_theme(themeManager) {
    setWindowTitle("hikoLauncher — Minecraft Launcher");
    setWindowIcon(IconFactory::appLogoIcon(48));
    setMinimumSize(1024, 640);
    resize(1320, 780);

    m_tray = new TrayManager(m_state, this);
    if (m_tray->isAvailable()) m_tray->show();
    connect(m_tray, &TrayManager::openLauncherRequested, this, [this]() {
        showNormal();
        raise();
        activateWindow();
    });
    connect(m_tray, &TrayManager::openServersPageRequested, this, [this]() {
        showNormal();
        raise();
        activateWindow();
        navigateTo(5);
    });
    connect(m_tray, &TrayManager::openServerManagerRequested, this, [this](const QString& sid) {
        showNormal();
        raise();
        activateWindow();
        navigateTo(5);
        m_serversPage->openServerManager(sid, 0);
    });
    connect(m_tray, &TrayManager::exitRequested, this, [this]() {
        m_state->stopAllServersMock();
        m_state->saveSettings();
        m_forceExit = true;
        close();
        qApp->quit();
    });

    auto* central = new QWidget(this);
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ================= Left Navigation Sidebar =================
    auto* sidebar = new QFrame(central);
    sidebar->setObjectName("Sidebar");
    sidebar->setFixedWidth(214);
    auto* sbLay = new QVBoxLayout(sidebar);
    sbLay->setContentsMargins(12, 14, 12, 12);
    sbLay->setSpacing(6);

    // Brand Identity
    auto* brandRow = new QHBoxLayout();
    brandRow->setSpacing(9);
    auto* logoLbl = new QLabel(sidebar);
    logoLbl->setPixmap(IconFactory::appLogoPixmap(34));
    auto* brandCol = new QVBoxLayout();
    brandCol->setSpacing(0);
    auto* brandTitle = new QLabel("hikoLauncher", sidebar);
    brandTitle->setStyleSheet("font-size: 15px; font-weight: 800;");
    auto* brandSub = new QLabel("GUI Foundation v0.1", sidebar);
    brandSub->setObjectName("MutedText");
    brandCol->addWidget(brandTitle);
    brandCol->addWidget(brandSub);
    brandRow->addWidget(logoLbl);
    brandRow->addLayout(brandCol, 1);
    sbLay->addLayout(brandRow);
    sbLay->addSpacing(10);

    struct NavDef { QString key; QString label; QString title; QString sub; };
    const QVector<NavDef> navs = {
        {"home",      "Home / Play",       "Home & Launch",          "Select your Minecraft version or instance and launch"},
        {"versions",  "Minecraft Versions","Minecraft Versions",     "Manage installed and available vanilla & loader versions"},
        {"instances", "Instances",         "Instances",              "Independent Minecraft configurations with isolated content"},
        {"content",   "Content Browser",   "Unified Content Browser","Browse mods, packs, shaders, worlds, and plugins across sources"},
        {"templates", "Templates",         "Templates",              "Reusable content and configuration bundles"},
        {"servers",   "Local Servers",      "Local Server Manager",   "Host and manage local dedicated Minecraft servers"},
        {"downloads", "Downloads && Tasks", "Downloads & Tasks",      "Unified queue for downloads, installs, verifications, and backups"},
        {"backups",   "Backups",            "Backups & Recovery",     "Snapshots for instances, worlds, local servers, and config"},
        {"settings",  "Settings",           "Global Settings",        "Appearance, Java, memory, providers, servers, storage, and about"}
    };

    for (int i = 0; i < navs.size(); ++i) {
        m_navKeys << navs[i].key;
        m_pageTitles << navs[i].title;
        m_pageSubtitles << navs[i].sub;

        auto* btn = new QPushButton(navs[i].label, sidebar);
        btn->setObjectName("NavBtn");
        btn->setIconSize(QSize(18, 18));
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { navigateTo(i); });
        m_navButtons.push_back(btn);
        sbLay->addWidget(btn);
    }

    sbLay->addStretch();

    // Bottom Sidebar Utilities: Diagnostics + Account Quick Switcher
    auto* diagBtn = new QPushButton("Logs && Diagnostics", sidebar);
    diagBtn->setObjectName("GhostBtn");
    diagBtn->setStyleSheet("text-align: left; padding: 6px 10px;");
    connect(diagBtn, &QPushButton::clicked, this, &MainWindow::openDiagnostics);
    sbLay->addWidget(diagBtn);

    m_sidebarAccountBtn = new QPushButton(sidebar);
    m_sidebarAccountBtn->setStyleSheet("text-align: left; padding: 8px 10px;");
    m_sidebarAccountBtn->setToolTip("Open Account Management (Local & Microsoft Mock)");
    connect(m_sidebarAccountBtn, &QPushButton::clicked, this, &MainWindow::openAccountManager);
    sbLay->addWidget(m_sidebarAccountBtn);

    root->addWidget(sidebar);

    // ================= Right Workspace (TopBar + Pages) =================
    auto* rightCol = new QVBoxLayout();
    rightCol->setContentsMargins(0, 0, 0, 0);
    rightCol->setSpacing(0);

    auto* topBar = new QFrame(central);
    topBar->setObjectName("TopBar");
    topBar->setFixedHeight(52);
    auto* tbLay = new QHBoxLayout(topBar);
    tbLay->setContentsMargins(20, 6, 18, 6);
    tbLay->setSpacing(10);

    auto* titleBox = new QVBoxLayout();
    titleBox->setSpacing(0);
    m_pageTitleLbl = new QLabel(topBar);
    m_pageTitleLbl->setObjectName("PageTitle");
    m_pageSubtitleLbl = new QLabel(topBar);
    m_pageSubtitleLbl->setObjectName("MutedText");
    titleBox->addWidget(m_pageTitleLbl);
    titleBox->addWidget(m_pageSubtitleLbl);
    tbLay->addLayout(titleBox, 1);

    m_offlineBtn = new QPushButton("● Online (Mock)", topBar);
    m_offlineBtn->setToolTip("Toggle simulated Offline Mode to test offline-first behavior (§40)");
    connect(m_offlineBtn, &QPushButton::clicked, this, [this]() {
        m_state->setOfflineMode(!m_state->isOfflineMode());
    });

    m_serversPillBtn = new QPushButton("Servers", topBar);
    connect(m_serversPillBtn, &QPushButton::clicked, this, [this]() { navigateTo(5); });

    m_tasksPillBtn = new QPushButton("Tasks", topBar);
    connect(m_tasksPillBtn, &QPushButton::clicked, this, [this]() { navigateTo(6); });

    auto* updateBtn = new QPushButton("Update", topBar);
    updateBtn->setToolTip("Preview startup/manual update flow (§37)");
    connect(updateBtn, &QPushButton::clicked, this, [this]() { openUpdatePreview(false); });

    m_themeToggleBtn = new QPushButton("Light", topBar);
    m_themeToggleBtn->setToolTip("Quick toggle Dark / Light theme");
    connect(m_themeToggleBtn, &QPushButton::clicked, this, [this]() {
        auto& mode = m_state->settings().themeMode;
        mode = (mode == ThemeMode::Light) ? ThemeMode::Dark : ThemeMode::Light;
        m_state->notifySettingsChanged();
    });

    tbLay->addWidget(m_offlineBtn);
    tbLay->addWidget(m_serversPillBtn);
    tbLay->addWidget(m_tasksPillBtn);
    tbLay->addWidget(updateBtn);
    tbLay->addWidget(m_themeToggleBtn);
    rightCol->addWidget(topBar);

    // Central Stacked Pages
    m_stack = new QStackedWidget(central);
    m_homePage = new HomePlayPage(m_state, m_stack);
    m_versionsPage = new VersionsPage(m_state, m_stack);
    m_instancesPage = new InstancesPage(m_state, m_stack);
    m_contentPage = new ContentBrowserPage(m_state, m_stack);
    m_templatesPage = new TemplatesPage(m_state, m_stack);
    m_serversPage = new LocalServersPage(m_state, m_stack);
    m_downloadsPage = new DownloadsTasksPage(m_state, m_stack);
    m_backupsPage = new BackupsPage(m_state, m_stack);
    m_settingsPage = new SettingsPage(m_state, m_stack);

    m_stack->addWidget(m_homePage);
    m_stack->addWidget(m_versionsPage);
    m_stack->addWidget(m_instancesPage);
    m_stack->addWidget(m_contentPage);
    m_stack->addWidget(m_templatesPage);
    m_stack->addWidget(m_serversPage);
    m_stack->addWidget(m_downloadsPage);
    m_stack->addWidget(m_backupsPage);
    m_stack->addWidget(m_settingsPage);

    rightCol->addWidget(m_stack, 1);
    root->addLayout(rightCol, 1);
    setCentralWidget(central);

    // Cross-page navigation signals
    connect(m_homePage, &HomePlayPage::navigateRequested, this, &MainWindow::navigateTo);
    connect(m_homePage, &HomePlayPage::openServerManagerRequested, this, [this](const QString& sid, int tab) {
        navigateTo(5);
        m_serversPage->openServerManager(sid, tab);
    });
    connect(m_homePage, &HomePlayPage::openDiagnosticsRequested, this, &MainWindow::openDiagnostics);
    connect(m_homePage, &HomePlayPage::openAccountsRequested, this, &MainWindow::openAccountManager);

    connect(m_serversPage, &LocalServersPage::openServerPolicySettingsRequested, this, [this]() {
        navigateTo(8);
        m_settingsPage->selectCategory(7); // Local Servers category
    });
    connect(m_settingsPage, &SettingsPage::openAccountsRequested, this, &MainWindow::openAccountManager);
    connect(m_settingsPage, &SettingsPage::openDiagnosticsRequested, this, &MainWindow::openDiagnostics);
    connect(m_settingsPage, &SettingsPage::openUpdateDialogRequested, this, [this]() { openUpdatePreview(false); });

    // State reactivity
    connect(m_state, &AppState::settingsChanged, this, [this]() {
        m_theme->applyTheme(qApp, m_state->settings());
        refreshTopAndSidebar();
        refreshNavIcons();
    });
    connect(m_state, &AppState::accountsChanged, this, &MainWindow::refreshTopAndSidebar);
    connect(m_state, &AppState::serversChanged, this, &MainWindow::refreshTopAndSidebar);
    connect(m_state, &AppState::tasksChanged, this, &MainWindow::refreshTopAndSidebar);
    connect(m_state, &AppState::offlineModeChanged, this, &MainWindow::refreshTopAndSidebar);

    navigateTo(0);
    refreshTopAndSidebar();
    refreshNavIcons();
}

void MainWindow::navigateTo(int index) {
    if (index < 0 || index >= m_stack->count()) return;
    m_stack->setCurrentIndex(index);
    m_pageTitleLbl->setText(m_pageTitles[index]);
    m_pageSubtitleLbl->setText(m_pageSubtitles[index]);

    for (int i = 0; i < m_navButtons.size(); ++i) {
        m_navButtons[i]->setProperty("active", i == index);
        m_navButtons[i]->style()->unpolish(m_navButtons[i]);
        m_navButtons[i]->style()->polish(m_navButtons[i]);
    }
    refreshNavIcons();
}

void MainWindow::openAccountManager() {
    AccountManagerDialog dlg(m_state, this);
    dlg.exec();
}

void MainWindow::openDiagnostics() {
    DiagnosticsDialog dlg(m_state, this);
    dlg.exec();
}

void MainWindow::openUpdatePreview(bool startupMode) {
    UpdateDialog dlg(startupMode, this);
    dlg.exec();
}

void MainWindow::forceCloseWithoutPrompt() {
    m_forceExit = true;
    close();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (m_forceExit) {
        m_state->saveSettings();
        event->accept();
        return;
    }

    const int running = m_state->runningServerCount();
    const auto beh = m_state->settings().closeBehavior;

    if (beh == CloseBehavior::CloseCompletely && running == 0) {
        m_state->saveSettings();
        event->accept();
        return;
    }
    if (beh == CloseBehavior::KeepInBackground && m_tray->isAvailable()) {
        hide();
        m_tray->showBackgroundNotice();
        event->ignore();
        return;
    }

    CloseBehaviorDialog dlg(running, m_tray->isAvailable(), this);
    if (dlg.exec() == QDialog::Accepted) {
        if (dlg.choice() == CloseBehaviorDialog::KeepBackgroundChoice) {
            if (dlg.rememberChoice()) {
                m_state->settings().closeBehavior = CloseBehavior::KeepInBackground;
                m_state->saveSettings();
            }
            if (m_tray->isAvailable()) {
                hide();
                m_tray->showBackgroundNotice();
                event->ignore();
            } else {
                showMinimized();
                event->ignore();
            }
            return;
        }
        if (dlg.choice() == CloseBehaviorDialog::CloseCompletelyChoice) {
            if (dlg.rememberChoice()) {
                m_state->settings().closeBehavior = CloseBehavior::CloseCompletely;
            }
            m_state->stopAllServersMock();
            m_state->saveSettings();
            event->accept();
            qApp->quit();
            return;
        }
    }
    event->ignore();
}

void MainWindow::refreshTopAndSidebar() {
    // Offline indicator
    if (m_state->isOfflineMode()) {
        m_offlineBtn->setText("○ Offline Mode");
        m_offlineBtn->setStyleSheet("border-color: #E6B86A; color: #E6B86A;");
    } else {
        m_offlineBtn->setText("● Online (Mock)");
        m_offlineBtn->setStyleSheet("border-color: #72D6A0; color: #72D6A0;");
    }

    const int srvCnt = m_state->runningServerCount();
    m_serversPillBtn->setText(srvCnt > 0 ? QString("Servers: %1 Running").arg(srvCnt) : "Servers: 0");
    if (m_navButtons.size() > 5) {
        m_navButtons[5]->setText(srvCnt > 0 ? QString("Local Servers (%1)").arg(srvCnt) : "Local Servers");
    }

    const int taskCnt = m_state->activeTaskCount();
    m_tasksPillBtn->setText(taskCnt > 0 ? QString("Tasks: %1").arg(taskCnt) : "Tasks");
    if (m_navButtons.size() > 6) {
        m_navButtons[6]->setText(taskCnt > 0 ? QString("Downloads && Tasks (%1)").arg(taskCnt) : "Downloads && Tasks");
    }

    m_themeToggleBtn->setText(m_theme->currentPalette().isDark ? "Light Theme" : "Dark Theme");

    if (const auto* a = m_state->activeAccount()) {
        m_sidebarAccountBtn->setIcon(QIcon(IconFactory::avatarPixmap(a->username, a->avatarColor, a->type == AccountType::Microsoft, 24)));
        m_sidebarAccountBtn->setIconSize(QSize(24, 24));
        m_sidebarAccountBtn->setText(QString(" %1\n %2")
                                         .arg(a->username, a->type == AccountType::Local ? "Local Profile" : "Microsoft (Mock)"));
    } else {
        m_sidebarAccountBtn->setText("No Account — Sign In");
    }
}

void MainWindow::refreshNavIcons() {
    const auto& p = m_theme->currentPalette();
    const int cur = m_stack->currentIndex();
    for (int i = 0; i < m_navButtons.size(); ++i) {
        const QColor c = (i == cur) ? QColor(p.accentPink) : QColor(p.textSecondary);
        m_navButtons[i]->setIcon(QIcon(IconFactory::navIcon(m_navKeys[i], c, 18)));
    }
}

} // namespace hiko
