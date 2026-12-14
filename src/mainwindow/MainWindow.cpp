#include "MainWindow.h"

#include "../dialogs/DependencyDialog.h"
#include "../dialogs/JavaInstallDialog.h"
#include "../dialogs/SecondaryManagerDialogs.h"
#include "../dialogs/SystemDialogs.h"
#include "../pages/ContentBrowserPage.h"
#include "../pages/HomePlayPage.h"
#include "../pages/LocalServersPage.h"
#include "../pages/SettingsPage.h"
#include "../widgets/IconFactory.h"
#include "../widgets/SkinPreviewWidget.h"

#include <QApplication>
#include <QCloseEvent>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QShowEvent>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace hiko {

MainWindow::MainWindow(AppState* state, ThemeManager* themeManager, QWidget* parent)
    : QMainWindow(parent), m_state(state), m_theme(themeManager) {
    setWindowTitle("hikoLauncher");
    setWindowIcon(IconFactory::appLogoIcon(48));
    setMinimumSize(1024, 640);
    resize(1320, 780);

    // Native Desktop System Tray Integration (Milestone 4.0A, §§4-8, §25)
    m_tray = new TrayManager(m_state, this);
    syncTraySettings();
    connect(m_tray, &TrayManager::openLauncherRequested, this, [this]() {
        m_trayPolicy.onUserRestoredWindow();
        restoreFromTray(true);
    });
    connect(m_tray, &TrayManager::hideToTrayRequested, this, [this]() {
        if (m_trayPolicy.onUserRequestedHideToTray(m_state->settings().tray, m_tray->isActive())) {
            hideToTray(false);
        } else if (!m_trayPolicy.lastDiagnostic().isEmpty()) {
            m_state->addLog(LogSeverity::Warning, "Tray", m_trayPolicy.lastDiagnostic());
        }
    });
    connect(m_tray, &TrayManager::openServersPageRequested, this, [this]() {
        m_trayPolicy.onUserRestoredWindow();
        restoreFromTray(true);
        navigateTo(PageLocalServers);
    });
    connect(m_tray, &TrayManager::openServerManagerRequested, this, [this](const QString& sid) {
        m_trayPolicy.onUserRestoredWindow();
        restoreFromTray(true);
        navigateTo(PageLocalServers);
        if (auto* sp = localServersPage()) sp->openServerManager(sid, 0);
    });
    connect(m_tray, &TrayManager::openDownloadsRequested, this, [this]() {
        m_trayPolicy.onUserRestoredWindow();
        restoreFromTray(true);
        openDownloadsManager();
    });
    connect(m_tray, &TrayManager::openGameLogsRequested, this, [this](const QString& pid) {
        m_trayPolicy.onUserRestoredWindow();
        restoreFromTray(true);
        navigateTo(PageHome);
        if (!pid.isEmpty()) m_state->setSelectedTarget(pid);
    });
    connect(m_tray, &TrayManager::availabilityChanged, this, [this](bool avail) {
        qApp->setQuitOnLastWindowClosed(!m_tray->isActive());
        const auto act = m_trayPolicy.onTrayStateChanged(m_state->settings().tray.enableSystemTray, avail);
        if (act == TrayVisibilityAction::RestoreWindow) {
            if (!m_trayPolicy.lastDiagnostic().isEmpty()) {
                m_state->addLog(LogSeverity::Warning, "Tray", m_trayPolicy.lastDiagnostic());
            }
            restoreFromTray(false);
        }
    });
    connect(m_tray, &TrayManager::quitRequested, this, &MainWindow::requestQuitWithConfirmation);

    auto* central = new QWidget(this);
    auto* rootV = new QVBoxLayout(central);
    rootV->setContentsMargins(0, 0, 0, 0);
    rootV->setSpacing(0);

    // ================= Upper Body: Left Sidebar + Main Content Area =================
    auto* bodyH = new QHBoxLayout();
    bodyH->setContentsMargins(0, 0, 0, 0);
    bodyH->setSpacing(0);

    // 1. Permanent Left Sidebar — ONLY FOUR main navigation tabs (§2, §4)
    auto* sidebar = new QFrame(central);
    sidebar->setObjectName("Sidebar");
    sidebar->setFixedWidth(196);
    auto* sbLay = new QVBoxLayout(sidebar);
    sbLay->setContentsMargins(12, 16, 12, 14);
    sbLay->setSpacing(6);

    auto* brandRow = new QHBoxLayout();
    brandRow->setSpacing(9);
    auto* logoLbl = new QLabel(sidebar);
    logoLbl->setPixmap(IconFactory::appLogoPixmap(32));
    auto* brandTitle = new QLabel("hikoLauncher", sidebar);
    brandTitle->setStyleSheet("font-size: 15px; font-weight: 800;");
    brandRow->addWidget(logoLbl);
    brandRow->addWidget(brandTitle, 1);
    sbLay->addLayout(brandRow);
    sbLay->addSpacing(14);

    struct NavDef { QString key; QString label; };
    const QVector<NavDef> navs = {
        {"home",     "Home / Play"},
        {"browse",   "Browse"},
        {"servers",  "Local Servers"},
        {"settings", "Settings"}
    };

    for (int i = 0; i < navs.size(); ++i) {
        m_navKeys << navs[i].key;
        auto* btn = new QPushButton(navs[i].label, sidebar);
        btn->setObjectName("NavBtn");
        btn->setIconSize(QSize(18, 18));
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, i]() { navigateTo(i); });
        m_navButtons.push_back(btn);
        sbLay->addWidget(btn);
    }
    sbLay->addStretch();
    bodyH->addWidget(sidebar);

    // 2. Main Content Area (ONLY 4 pages; Browse, Local Servers & Settings constructed lazily on first visit — Milestone 5.0D)
    m_stack = new QStackedWidget(central);
    m_homePage = new HomePlayPage(m_state, m_stack);
    m_stack->addWidget(m_homePage);              // index 0: PageHome (immediate)
    m_stack->addWidget(new QWidget(m_stack));    // index 1: PageBrowse (lazy placeholder)
    m_stack->addWidget(new QWidget(m_stack));    // index 2: PageLocalServers (lazy placeholder)
    m_stack->addWidget(new QWidget(m_stack));    // index 3: PageSettings (lazy placeholder)

    bodyH->addWidget(m_stack, 1);
    rootV->addLayout(bodyH, 1);

    // ================= 3. Persistent Bottom Launch Panel (§4, §6, §20) =================
    auto* launchBar = new QFrame(central);
    launchBar->setObjectName("LaunchDock");
    launchBar->setFixedHeight(64);
    auto* lbLay = new QHBoxLayout(launchBar);
    lbLay->setContentsMargins(12, 8, 16, 8);
    lbLay->setSpacing(12);

    // Active Account Button -> navigates directly to Settings -> Accounts
    m_accountBtn = new QPushButton(launchBar);
    m_accountBtn->setObjectName("AccountDockBtn");
    m_accountBtn->setFixedWidth(184);
    m_accountBtn->setFixedHeight(46);
    m_accountBtn->setIconSize(QSize(28, 28));
    m_accountBtn->setCursor(Qt::PointingHandCursor);
    m_accountBtn->setToolTip("Open Account Settings (Settings → Accounts)");
    connect(m_accountBtn, &QPushButton::clicked, this, [this]() {
        navigateToSettingsCategory(SettingsPage::CatAccounts);
    });
    lbLay->addWidget(m_accountBtn);

    auto* vSep = new QFrame(launchBar);
    vSep->setFrameShape(QFrame::VLine);
    vSep->setFixedHeight(32);
    lbLay->addWidget(vSep);

    // Selected Profile Info + Compact Launch Status
    m_profileIconLbl = new QLabel(launchBar);
    m_profileIconLbl->setFixedSize(34, 34);
    lbLay->addWidget(m_profileIconLbl);

    auto* profCol = new QVBoxLayout();
    profCol->setSpacing(1);
    m_profileNameLbl = new QLabel(launchBar);
    m_profileNameLbl->setStyleSheet("font-weight: 700; font-size: 13px;");
    m_profileMetaLbl = new QLabel(launchBar);
    m_profileMetaLbl->setObjectName("SecondaryText");
    profCol->addWidget(m_profileNameLbl);
    profCol->addWidget(m_profileMetaLbl);
    lbLay->addLayout(profCol, 1);

    m_launchBar = new QProgressBar(launchBar);
    m_launchBar->setRange(0, 100);
    m_launchBar->setFixedWidth(140);
    m_launchBar->setFixedHeight(10);
    m_launchBar->setTextVisible(false);
    m_launchBar->hide();

    m_cancelLaunchBtn = new QPushButton("Cancel", launchBar);
    m_cancelLaunchBtn->hide();
    connect(m_cancelLaunchBtn, &QPushButton::clicked, m_state, &AppState::cancelActiveLaunch);

    lbLay->addWidget(m_launchBar);
    lbLay->addWidget(m_cancelLaunchBtn);

    // Compact Downloads Indicator Button (§20)
    m_downloadsBtn = new QPushButton("Downloads", launchBar);
    m_downloadsBtn->setIconSize(QSize(15, 15));
    m_downloadsBtn->setToolTip("Open Downloads & Tasks Manager");
    m_downloadsBtn->setCursor(Qt::PointingHandCursor);
    connect(m_downloadsBtn, &QPushButton::clicked, this, &MainWindow::openDownloadsManager);
    lbLay->addWidget(m_downloadsBtn);

    // Main Play / Install & Play / Stop Button (Real Milestone 2.2 Vanilla Launch Pipeline)
    m_playBtn = new QPushButton("Play", launchBar);
    m_playBtn->setObjectName("PlayBtn");
    m_playBtn->setMinimumSize(148, 42);
    m_playBtn->setCursor(Qt::PointingHandCursor);
    connect(m_playBtn, &QPushButton::clicked, this, [this]() {
        auto& ls = m_state->launcherService();
        if (ls.isRunningGame()) {
            if (QMessageBox::question(this, "Stop Minecraft",
                                      "Terminate the running Minecraft process?") == QMessageBox::Yes) {
                ls.stopRunningGame(false);
            }
            return;
        }
        if (ls.isBusy()) return;

        const auto* t = m_state->selectedTarget();
        if (!t) return;

        // Opt-in confirmation before adding CustomSkinLoader to an existing user profile (§19)
        if (!m_suppressModalPopups && !m_state->isOfflineMode()
            && m_state->settings().enableCustomLocalSkins
            && t->customSkinMode != CustomSkinProfileMode::Disabled
            && t->loader != LoaderType::Vanilla) {
            const Account* effAcc = !t->accountOverrideId.isEmpty()
                                        ? m_state->accountRepository().findById(t->accountOverrideId)
                                        : m_state->activeAccount();
            if (!effAcc) effAcc = m_state->activeAccount();
            if (effAcc && effAcc->type == AccountType::Local && effAcc->hasExplicitSkinSelection()) {
                const auto snap = m_state->installedContentService().snapshot(t->id).loaded
                                      ? m_state->installedContentService().snapshot(t->id)
                                      : m_state->installedContentService().refreshProfileSync(t->id, false);
                const auto rep = LocalSkinService::evaluateProfileSkinSupport(
                    *t, effAcc, snap.mods, m_state->settings().enableCustomLocalSkins);
                if (rep.status == SkinIntegrationStatus::SupportedNeedsMod && !rep.customSkinLoaderDisabled) {
                    const auto effSkin = m_state->localSkinService().resolveEffectiveSkin(*effAcc, t->mcVersion);
                    QMessageBox mb(this);
                    mb.setWindowTitle("Enable In-Game Local Skin Support?");
                    mb.setIcon(QMessageBox::Question);
                    mb.setText(QString("Local account '%1' uses %2, and '%3' (%4 %5) does not have CustomSkinLoader installed yet.")
                                   .arg(effAcc->username, effSkin.displayLabel,
                                        t->name, loaderName(t->loader), t->mcVersion));
                    mb.setInformativeText(
                        "To render local skins inside Minecraft offline, hikoLauncher can install the open-source "
                        "CustomSkinLoader mod from Modrinth (GPL-3.0-only, zero dependencies, LocalSkin offline mode).\n\n"
                        "Your existing mods and configs are never removed. You can disable this at any time in Profile Editor or Settings → Accounts.");
                    auto* instBtn = mb.addButton("Install CustomSkinLoader && Play", QMessageBox::AcceptRole);
                    auto* skipBtn = mb.addButton("Play Without Custom Skin", QMessageBox::RejectRole);
                    auto* disBtn = mb.addButton("Disable for This Profile && Play", QMessageBox::DestructiveRole);
                    mb.setDefaultButton(instBtn);
                    mb.exec();
                    if (mb.clickedButton() == instBtn) {
                        RemoteProjectSummary cslProj;
                        cslProj.providerId = ProviderId::Modrinth;
                        cslProj.projectId = LocalSkinService::customSkinLoaderModrinthProjectId();
                        cslProj.slug = "customskinloader";
                        cslProj.name = "CustomSkinLoader";
                        cslProj.contentType = ContentType::Mod;
                        DependencyDialog depDlg(cslProj, m_state, t->id,
                                                LocalSkinService::recommendedCustomSkinLoaderVersionId(*t), this);
                        if (depDlg.exec() != QDialog::Accepted) return;
                        m_state->installedContentService().refreshProfileSync(t->id, false);
                    } else if (mb.clickedButton() == disBtn) {
                        GameProfile updated = *t;
                        updated.customSkinMode = CustomSkinProfileMode::Disabled;
                        m_state->profileRepository().updateProfile(updated);
                    } else if (mb.clickedButton() != skipBtn) {
                        return; // Dialog closed with X
                    }
                }
            }
        }

        QString err;
        if (!m_state->startInstallAndPlay(t->id, &err)) {
            QMessageBox::warning(this, "Cannot Launch Profile", err);
        }
    });
    lbLay->addWidget(m_playBtn);

    rootV->addWidget(launchBar);
    setCentralWidget(central);

    // Real launcher service user notifications & Java install offer
    connect(&m_state->launcherService(), &MinecraftLauncherService::javaInstallRequired,
            this, [this](const QString& profileId, int recommendedMajor, const QString& reason) {
        const auto ans = QMessageBox::question(
            this, "Compatible Java Runtime Required",
            QString("%1\n\nWould you like to open the Eclipse Adoptium Java %2 installer now?")
                .arg(reason).arg(recommendedMajor),
            QMessageBox::Yes | QMessageBox::No);
        if (ans == QMessageBox::Yes) {
            JavaInstallDialog dlg(m_state, recommendedMajor, this);
            if (dlg.exec() == QDialog::Accepted) {
                QString err;
                if (!m_state->startInstallAndPlay(profileId, &err)) {
                    QMessageBox::warning(this, "Cannot Launch Profile", err);
                }
            }
        }
    });
    connect(&m_state->launcherService(), &MinecraftLauncherService::gameProcessStarted,
            this, [this](const QString& profileId, qint64) {
        const auto act = m_trayPolicy.onGameProcessStarted(
            profileId, m_state->settings().tray, m_tray && m_tray->isActive());
        if (!m_trayPolicy.lastDiagnostic().isEmpty()) {
            m_state->addLog(LogSeverity::Info, "Tray", m_trayPolicy.lastDiagnostic());
        }
        const auto* prof = m_state->findTarget(profileId);
        const QString profName = prof ? prof->name : QStringLiteral("Minecraft");
        if (act == TrayVisibilityAction::HideToTray) {
            hideToTray(true, profName);
        } else if (act == TrayVisibilityAction::MinimizeFallback) {
            m_ignoreNextMinimizeEvent = true;
            showMinimized();
        }
    });
    connect(&m_state->launcherService(), &MinecraftLauncherService::operationFailed,
            this, [this](const QString& profileId, const QString& title, const QString& msg) {
        const auto act = m_trayPolicy.onGameLaunchFailed(profileId);
        if (act == TrayVisibilityAction::RestoreWindowAndShowError) {
            if (!m_trayPolicy.lastDiagnostic().isEmpty()) {
                m_state->addLog(LogSeverity::Warning, "Tray", m_trayPolicy.lastDiagnostic());
            }
            restoreFromTray(true);
        }
        if (!m_suppressModalPopups) QMessageBox::warning(this, title, msg);
    });
    connect(&m_state->launcherService(), &MinecraftLauncherService::repairFinished,
            this, [this](const QString&, bool ok, const QString& summary) {
        if (ok && !m_suppressModalPopups) QMessageBox::information(this, "Files Verified", summary);
    });
    connect(&m_state->launcherService(), &MinecraftLauncherService::gameExited,
            this, [this](const QString& profileId, const CrashDiagnosticReport& rep) {
        const auto act = m_trayPolicy.onGameExited(profileId, rep.crashed, m_state->settings().tray);
        if (act == TrayVisibilityAction::RestoreWindow || act == TrayVisibilityAction::RestoreWindowAndShowError) {
            if (!m_trayPolicy.lastDiagnostic().isEmpty()) {
                m_state->addLog(LogSeverity::Info, "Tray", m_trayPolicy.lastDiagnostic());
            }
            restoreFromTray(true);
        }
        if (!rep.crashed || m_suppressModalPopups) return;
        QString msg = QString("Category: %1\nExit Code: %2\n\n%3")
                          .arg(rep.category).arg(rep.exitCode).arg(rep.summary);
        if (!rep.crashReportPath.isEmpty()) {
            msg += QString("\n\nCrash Report:\n%1").arg(rep.crashReportPath);
        }
        QMessageBox::warning(this, "Minecraft Exited Unexpectedly", msg);
    });

    // Reactive state updates (cross-page signals connected lazily as each secondary page is instantiated)
    connect(m_state, &AppState::settingsChanged, this, [this]() {
        m_theme->applyTheme(qApp, m_state->settings());
        syncTraySettings();
        refreshChrome();
        refreshNavIcons();
    });
    connect(m_state, &AppState::accountsChanged, this, &MainWindow::refreshChrome);
    connect(m_state, &AppState::targetsChanged, this, &MainWindow::refreshChrome);
    connect(m_state, &AppState::selectionChanged, this, &MainWindow::refreshChrome);
    connect(m_state, &AppState::launchStateChanged, this, &MainWindow::refreshChrome);
    connect(m_state, &AppState::serversChanged, this, &MainWindow::refreshChrome);
    connect(m_state, &AppState::tasksChanged, this, &MainWindow::refreshChrome);

    navigateTo(PageHome);
    refreshChrome();
    refreshNavIcons();
}

ContentBrowserPage* MainWindow::browsePage() {
    if (!m_browsePage && m_stack) {
        m_browsePage = new ContentBrowserPage(m_state, m_stack);
        QWidget* old = m_stack->widget(PageBrowse);
        m_stack->removeWidget(old);
        if (old) old->deleteLater();
        m_stack->insertWidget(PageBrowse, m_browsePage);
    }
    return m_browsePage;
}

LocalServersPage* MainWindow::localServersPage() {
    if (!m_serversPage && m_stack) {
        m_serversPage = new LocalServersPage(m_state, m_stack);
        QWidget* old = m_stack->widget(PageLocalServers);
        m_stack->removeWidget(old);
        if (old) old->deleteLater();
        m_stack->insertWidget(PageLocalServers, m_serversPage);
        connect(m_serversPage, &LocalServersPage::openServerPolicySettingsRequested, this, [this]() {
            navigateToSettingsCategory(SettingsPage::CatLocalServers);
        });
    }
    return m_serversPage;
}

SettingsPage* MainWindow::settingsPage() {
    if (!m_settingsPage && m_stack) {
        m_settingsPage = new SettingsPage(m_state, m_stack);
        QWidget* old = m_stack->widget(PageSettings);
        m_stack->removeWidget(old);
        if (old) old->deleteLater();
        m_stack->insertWidget(PageSettings, m_settingsPage);
        connect(m_settingsPage, &SettingsPage::openDownloadsRequested, this, &MainWindow::openDownloadsManager);
        connect(m_settingsPage, &SettingsPage::openBackupsRequested, this, &MainWindow::openBackupManager);
        connect(m_settingsPage, &SettingsPage::openDiagnosticsRequested, this, &MainWindow::openDiagnostics);
        connect(m_settingsPage, &SettingsPage::openUpdateDialogRequested, this, [this]() { openUpdatePreview(false); });
    }
    return m_settingsPage;
}

void MainWindow::navigateTo(int index) {
    if (index < 0 || index >= m_stack->count()) return;
    if (index == PageBrowse) browsePage();
    else if (index == PageLocalServers) localServersPage();
    else if (index == PageSettings) settingsPage();
    m_stack->setCurrentIndex(index);

    for (int i = 0; i < m_navButtons.size(); ++i) {
        m_navButtons[i]->setProperty("active", i == index);
        m_navButtons[i]->style()->unpolish(m_navButtons[i]);
        m_navButtons[i]->style()->polish(m_navButtons[i]);
    }
    refreshNavIcons();
}

void MainWindow::navigateToSettingsCategory(int categoryIndex) {
    navigateTo(PageSettings);
    if (auto* sp = settingsPage()) sp->selectCategory(categoryIndex);
}

void MainWindow::openDownloadsManager() {
    if (!m_downloadsDialog) {
        m_downloadsDialog = new DownloadsManagerDialog(m_state, this);
        m_downloadsDialog->setAttribute(Qt::WA_DeleteOnClose, true);
    }
    m_downloadsDialog->show();
    m_downloadsDialog->raise();
    m_downloadsDialog->activateWindow();
}

void MainWindow::openBackupManager() {
    navigateToSettingsCategory(SettingsPage::CatBackups);
}

void MainWindow::openDiagnostics() {
    DiagnosticsDialog dlg(m_state, this);
    dlg.exec();
}

void MainWindow::openUpdatePreview(bool /*startupMode*/) {
    navigateToSettingsCategory(SettingsPage::CatUpdates);
}

void MainWindow::forceCloseWithoutPrompt() {
    m_forceExit = true;
    qApp->setQuitOnLastWindowClosed(true);
    close();
}

void MainWindow::syncTraySettings() {
    if (!m_tray || !m_state) return;
    const auto& tp = m_state->settings().tray;
    m_tray->applyPreferences(tp);
    const bool trayActive = m_tray->isActive();
    qApp->setQuitOnLastWindowClosed(!trayActive);

    const auto act = m_trayPolicy.onTrayStateChanged(tp.enableSystemTray, m_tray->isSystemTrayAvailable());
    if (act == TrayVisibilityAction::RestoreWindow) {
        if (!m_trayPolicy.lastDiagnostic().isEmpty()) {
            m_state->addLog(LogSeverity::Warning, "Tray", m_trayPolicy.lastDiagnostic());
        }
        restoreFromTray(false);
    }
}

void MainWindow::hideToTray(bool autoHiddenByGame, const QString& profileName) {
    if (!m_tray || !m_tray->isActive()) return;
    if (isVisible()) {
        m_wasMaximized = isMaximized();
        if (!m_wasMaximized) {
            m_savedGeometry = saveGeometry();
        }
    }
    hide();
    m_tray->setMainWindowVisible(false);
    m_state->setUiSuspendedForTray(true);
    // Silently hide to the system tray without desktop notification popups or gameplay interruption (v0.5.2 §5).
    if (autoHiddenByGame) {
        m_state->addLog(LogSeverity::Info, "Tray",
                        QString("Silently hid hikoLauncher to system tray after Minecraft (%1) started.")
                            .arg(profileName.isEmpty() ? QStringLiteral("Game") : profileName));
    }
}

void MainWindow::restoreFromTray(bool activate) {
    m_state->setUiSuspendedForTray(false);
    if (!m_savedGeometry.isEmpty() && !m_wasMaximized) {
        restoreGeometry(m_savedGeometry);
    }
    if (m_wasMaximized) {
        showMaximized();
    } else {
        showNormal();
    }
    if (activate) {
        raise();
        activateWindow();
    }
    if (m_tray) m_tray->setMainWindowVisible(true);
    if (m_chromeDirtyWhileHidden) {
        m_chromeDirtyWhileHidden = false;
        refreshChrome();
        refreshNavIcons();
    }
}

bool MainWindow::confirmShutdownIfActive(const QString& actionTitle,
                                         bool allowHideToTrayOption,
                                         bool* choseHideToTray,
                                         bool* keepBackgroundServersOut) {
    if (choseHideToTray) *choseHideToTray = false;
    if (keepBackgroundServersOut) *keepBackgroundServersOut = false;

    const int games = m_state->launcherService().runningGameCount();
    const int servers = m_state->runningServerCount();
    const int bgServers = m_state->serverProcessManager().backgroundHostedServerCount();
    const int localServers = m_state->serverProcessManager().localInProcessServerCount();
    const int txns = m_state->activeTransactionCount();

    if (!TrayVisibilityPolicy::requiresQuitConfirmation(games, servers, txns)) {
        return true;
    }

    // Honor explicit persistent exit policy when ONLY background-hosted servers are active (0 games, 0 txns)
    const auto bgPolicy = m_state->settings().backgroundHosting.exitPolicy;
    if (games == 0 && txns == 0 && localServers == 0 && bgServers > 0) {
        if (bgPolicy == BackgroundHostingExitPolicy::KeepServersRunning) {
            if (keepBackgroundServersOut) *keepBackgroundServersOut = true;
            return true;
        }
        if (bgPolicy == BackgroundHostingExitPolicy::StopServersGracefully) {
            if (keepBackgroundServersOut) *keepBackgroundServersOut = false;
            return true;
        }
    }

    if (m_suppressModalPopups) {
        if (bgServers > 0 && bgPolicy == BackgroundHostingExitPolicy::KeepServersRunning) {
            if (keepBackgroundServersOut) *keepBackgroundServersOut = true;
        }
        return true;
    }

    QStringList activeLines;
    if (games > 0) {
        activeLines << QString("• %1 running Minecraft game%2 (quitting stops launcher monitoring and log capture)")
                           .arg(games).arg(games == 1 ? "" : "s");
    }
    if (bgServers > 0) {
        activeLines << QString("• %1 dedicated server%2 hosted in the background supervisor (can keep running after hikoLauncher exits)")
                           .arg(bgServers).arg(bgServers == 1 ? "" : "s");
    }
    if (localServers > 0) {
        activeLines << QString("• %1 in-process local dedicated server%2 (quitting will stop it gracefully)")
                           .arg(localServers).arg(localServers == 1 ? "" : "s");
    }
    if (txns > 0) {
        activeLines << QString("• %1 active download or installation transaction%2 (cannot be safely transferred; exiting will cancel it)")
                           .arg(txns).arg(txns == 1 ? "" : "s");
    }

    QMessageBox mb(this);
    mb.setWindowTitle(actionTitle);
    mb.setIcon(QMessageBox::Warning);
    mb.setText("Active Minecraft processes or operations are currently running:");
    mb.setInformativeText(activeLines.join("\n") + "\n\nWhat would you like to do?");

    QPushButton* keepBgExitBtn = nullptr;
    if (bgServers > 0 && txns == 0) {
        keepBgExitBtn = mb.addButton("Keep Servers Running && Exit", QMessageBox::AcceptRole);
    }
    QPushButton* hideBtn = nullptr;
    if (allowHideToTrayOption && m_tray && m_tray->isActive()) {
        hideBtn = mb.addButton("Keep Running in Tray", QMessageBox::ActionRole);
    }
    auto* stopQuitBtn = mb.addButton(servers > 0 ? "Stop Servers && Exit" : "Exit Anyway", QMessageBox::DestructiveRole);
    auto* cancelBtn = mb.addButton(QMessageBox::Cancel);
    mb.setDefaultButton(keepBgExitBtn ? keepBgExitBtn : (hideBtn ? hideBtn : cancelBtn));
    mb.exec();

    if (keepBgExitBtn && mb.clickedButton() == keepBgExitBtn) {
        if (keepBackgroundServersOut) *keepBackgroundServersOut = true;
        return true;
    }
    if (hideBtn && mb.clickedButton() == hideBtn) {
        if (choseHideToTray) *choseHideToTray = true;
        return false;
    }
    return mb.clickedButton() == stopQuitBtn;
}

void MainWindow::requestQuitWithConfirmation() {
    if (!isVisible()) {
        const int games = m_state->launcherService().runningGameCount();
        const int servers = m_state->runningServerCount();
        const int txns = m_state->activeTransactionCount();
        if (TrayVisibilityPolicy::requiresQuitConfirmation(games, servers, txns) && !m_suppressModalPopups) {
            m_trayPolicy.onUserRestoredWindow();
            restoreFromTray(true);
        }
    }
    bool keepBgServers = false;
    if (!confirmShutdownIfActive("Quit hikoLauncher?", false, nullptr, &keepBgServers)) {
        return;
    }
    if (keepBgServers) {
        m_state->serverSupervisorClient().disconnectCleanly();
        if (m_state->launcherService().hasStartedGameProcess()) {
            m_state->launcherService().detachRunningGameForGuiExit();
        }
    } else {
        m_state->stopAllDedicatedServersGracefully();
    }
    m_state->saveSettings();
    m_forceExit = true;
    qApp->setQuitOnLastWindowClosed(true);
    close();
    qApp->quit();
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event && event->type() == QEvent::WindowStateChange) {
        if (m_state && !isHidden()) {
            m_state->setUiSuspendedForTray(isMinimized());
        }
        if (isMinimized()) {
            if (m_ignoreNextMinimizeEvent) {
                m_ignoreNextMinimizeEvent = false;
                return;
            }
            const auto act = m_trayPolicy.onWindowMinimized(
                m_state->settings().tray, m_tray && m_tray->isActive());
            if (act == TrayVisibilityAction::HideToTray) {
                QTimer::singleShot(0, this, [this]() {
                    if (isMinimized()) hideToTray(false);
                });
            }
        }
    }
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (m_tray) m_tray->setMainWindowVisible(true);
    m_state->setUiSuspendedForTray(false);
    if (m_chromeDirtyWhileHidden) {
        m_chromeDirtyWhileHidden = false;
        refreshChrome();
        refreshNavIcons();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (m_forceExit) {
        m_state->saveSettings();
        event->accept();
        return;
    }

    const int games = m_state->launcherService().runningGameCount();
    const int servers = m_state->runningServerCount();
    const int txns = m_state->activeTransactionCount();
    const bool trayActive = m_tray && m_tray->isActive();

    const auto decision = TrayVisibilityPolicy::evaluateCloseRequest(
        m_state->settings().tray, trayActive, games, servers, txns);

    if (decision == CloseWindowDecision::HideToTray) {
        if (m_trayPolicy.onUserRequestedHideToTray(m_state->settings().tray, trayActive)) {
            hideToTray(false);
            event->ignore();
            return;
        }
    }

    bool keepBgServers = false;
    if (decision == CloseWindowDecision::PromptUserConfirmation) {
        bool choseHide = false;
        if (!confirmShutdownIfActive("Close hikoLauncher?", true, &choseHide, &keepBgServers)) {
            if (choseHide && m_trayPolicy.onUserRequestedHideToTray(m_state->settings().tray, trayActive)) {
                hideToTray(false);
            }
            event->ignore();
            return;
        }
    }

    if (keepBgServers) {
        m_state->serverSupervisorClient().disconnectCleanly();
        if (m_state->launcherService().hasStartedGameProcess()) {
            m_state->launcherService().detachRunningGameForGuiExit();
        }
    } else {
        m_state->stopAllDedicatedServersGracefully();
    }
    m_state->saveSettings();
    m_forceExit = true;
    qApp->setQuitOnLastWindowClosed(true);
    event->accept();
    qApp->quit();
}

void MainWindow::refreshChrome() {
    if (!isVisible()) {
        m_chromeDirtyWhileHidden = true;
        return;
    }
    // 1. Active Account in Bottom Launch Panel (real persistent account + authentic skin head avatar)
    if (const auto* a = m_state->activeAccount()) {
        const QString mcVerHint = m_state->selectedTarget() ? m_state->selectedTarget()->mcVersion : QString();
        const auto effSkin = m_state->localSkinService().resolveEffectiveSkin(*a, mcVerHint);
        QPixmap avPm = effSkin.hasTextureFile ? SkinPreviewWidget::extractSkinHeadAvatar(effSkin.pngFilePath, 28) : QPixmap();
        if (avPm.isNull()) {
            avPm = IconFactory::avatarPixmap(a->username, a->avatarColor, a->type == AccountType::Microsoft, 28);
        }
        m_accountBtn->setIcon(QIcon(avPm));
        const QString roleLbl = (a->type == AccountType::Microsoft)
                                    ? QStringLiteral("Microsoft Account")
                                    : QStringLiteral("Legacy Local (Sign in)");
        m_accountBtn->setText(QString(" %1\n %2").arg(a->username, roleLbl));
    } else {
        m_accountBtn->setIcon(QIcon(IconFactory::avatarPixmap("+", "#4B525C", false, 28)));
        m_accountBtn->setText(" Sign in\n Microsoft Account");
    }

    // 2. Selected Profile + Real Install/Launch Progress in Bottom Launch Panel (§15)
    const auto& lp = m_state->launcherService().progress();
    const bool busy = m_state->launcherService().isBusy();
    const bool running = m_state->launcherService().isRunningGame();

    if (const auto* t = m_state->selectedTarget()) {
        m_profileIconLbl->setPixmap(IconFactory::targetIcon(*t, 34));
        m_profileNameLbl->setText(t->name);

        if (busy || running) {
            m_profileMetaLbl->setText(lp.statusText);
        } else {
            const QString loaderStr = t->loaderVersion.isEmpty()
                                          ? loaderName(t->loader)
                                          : QString("%1 %2").arg(loaderName(t->loader), t->loaderVersion);
            m_profileMetaLbl->setText(QString("MC %1  •  %2  •  %3")
                                          .arg(t->mcVersion, loaderStr, profileInstallStateName(t->installState)));
        }

        const bool showProgress = (lp.phase == LaunchWorkflowPhase::Checking ||
                                   lp.phase == LaunchWorkflowPhase::Downloading ||
                                   lp.phase == LaunchWorkflowPhase::DownloadingLoader ||
                                   lp.phase == LaunchWorkflowPhase::PreparingInstaller ||
                                   lp.phase == LaunchWorkflowPhase::ProcessingLoader ||
                                   lp.phase == LaunchWorkflowPhase::Verifying ||
                                   lp.phase == LaunchWorkflowPhase::Preparing ||
                                   lp.phase == LaunchWorkflowPhase::Launching);
        m_launchBar->setVisible(showProgress);
        if (showProgress) {
            if (lp.phase == LaunchWorkflowPhase::Checking || lp.phase == LaunchWorkflowPhase::DownloadingLoader ||
                lp.phase == LaunchWorkflowPhase::PreparingInstaller || lp.phase == LaunchWorkflowPhase::ProcessingLoader ||
                lp.phase == LaunchWorkflowPhase::Launching) {
                m_launchBar->setRange(0, 0);
            } else {
                m_launchBar->setRange(0, 100);
                m_launchBar->setValue(lp.percent);
            }
        }
        m_cancelLaunchBtn->setVisible(busy && !running);

        if (lp.phase == LaunchWorkflowPhase::Running) {
            m_playBtn->setText("Stop Game");
            m_playBtn->setEnabled(true);
        } else if (lp.phase == LaunchWorkflowPhase::Launching) {
            m_playBtn->setText("Launching...");
            m_playBtn->setEnabled(true);
        } else if (lp.phase == LaunchWorkflowPhase::Checking) {
            m_playBtn->setText("Checking...");
            m_playBtn->setEnabled(false);
        } else if (lp.phase == LaunchWorkflowPhase::Downloading) {
            m_playBtn->setText(QString("Downloading %1%").arg(lp.percent));
            m_playBtn->setEnabled(false);
        } else if (lp.phase == LaunchWorkflowPhase::DownloadingLoader) {
            m_playBtn->setText("Loader Meta...");
            m_playBtn->setEnabled(false);
        } else if (lp.phase == LaunchWorkflowPhase::PreparingInstaller) {
            m_playBtn->setText("Installer...");
            m_playBtn->setEnabled(false);
        } else if (lp.phase == LaunchWorkflowPhase::ProcessingLoader) {
            m_playBtn->setText("Processing...");
            m_playBtn->setEnabled(false);
        } else if (lp.phase == LaunchWorkflowPhase::Verifying) {
            m_playBtn->setText("Verifying...");
            m_playBtn->setEnabled(false);
        } else if (lp.phase == LaunchWorkflowPhase::Preparing) {
            m_playBtn->setText("Preparing...");
            m_playBtn->setEnabled(false);
        } else {
            m_playBtn->setText(t->installed ? "Play" : "Install && Play");
            m_playBtn->setEnabled(true);
        }
    } else {
        m_launchBar->hide();
        m_cancelLaunchBtn->hide();
        m_profileIconLbl->setPixmap(IconFactory::instanceEmblem("cube", 34));
        m_profileNameLbl->setText("No Profile Selected");
        m_profileMetaLbl->setText("Create a profile on Home / Play to get started");
        m_playBtn->setText("No Profile");
        m_playBtn->setEnabled(false);
    }

    // 3. Running Server count badge on sidebar item
    const int srvCnt = m_state->runningServerCount();
    if (m_navButtons.size() > PageLocalServers) {
        m_navButtons[PageLocalServers]->setText(srvCnt > 0 ? QString("Local Servers (%1)").arg(srvCnt) : "Local Servers");
    }

    // 4. Compact Downloads indicator
    const int taskCnt = m_state->activeTaskCount();
    m_downloadsBtn->setText(taskCnt > 0 ? QString("Downloads (%1)").arg(taskCnt) : "Downloads");
}

void MainWindow::refreshNavIcons() {
    const auto& p = m_theme->currentPalette();
    const int cur = m_stack->currentIndex();
    for (int i = 0; i < m_navButtons.size(); ++i) {
        const QColor c = (i == cur) ? QColor(p.accentGreen) : QColor(p.textSecondary);
        m_navButtons[i]->setIcon(QIcon(IconFactory::navIcon(m_navKeys[i], c, 18)));
    }
    m_downloadsBtn->setIcon(QIcon(IconFactory::navIcon("downloads", QColor(p.textSecondary), 15)));
}

} // namespace hiko
