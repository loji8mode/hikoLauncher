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
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QStyle>
#include <QVBoxLayout>

namespace hiko {

MainWindow::MainWindow(AppState* state, ThemeManager* themeManager, QWidget* parent)
    : QMainWindow(parent), m_state(state), m_theme(themeManager) {
    setWindowTitle("hikoLauncher");
    setWindowIcon(IconFactory::appLogoIcon(48));
    setMinimumSize(1024, 640);
    resize(1320, 780);

    // Desktop Tray Background Mode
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
        navigateTo(PageLocalServers);
    });
    connect(m_tray, &TrayManager::openServerManagerRequested, this, [this](const QString& sid) {
        showNormal();
        raise();
        activateWindow();
        navigateTo(PageLocalServers);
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

    // 2. Main Content Area (ONLY 4 pages)
    m_stack = new QStackedWidget(central);
    m_homePage = new HomePlayPage(m_state, m_stack);
    m_browsePage = new ContentBrowserPage(m_state, m_stack);
    m_serversPage = new LocalServersPage(m_state, m_stack);
    m_settingsPage = new SettingsPage(m_state, m_stack);

    m_stack->addWidget(m_homePage);
    m_stack->addWidget(m_browsePage);
    m_stack->addWidget(m_serversPage);
    m_stack->addWidget(m_settingsPage);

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
    connect(m_cancelLaunchBtn, &QPushButton::clicked, m_state, &AppState::cancelMockLaunch);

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
    connect(&m_state->launcherService(), &MinecraftLauncherService::operationFailed,
            this, [this](const QString&, const QString& title, const QString& msg) {
        if (!m_suppressModalPopups) QMessageBox::warning(this, title, msg);
    });
    connect(&m_state->launcherService(), &MinecraftLauncherService::repairFinished,
            this, [this](const QString&, bool ok, const QString& summary) {
        if (ok && !m_suppressModalPopups) QMessageBox::information(this, "Files Verified", summary);
    });
    connect(&m_state->launcherService(), &MinecraftLauncherService::gameExited,
            this, [this](const QString&, const CrashDiagnosticReport& rep) {
        if (!rep.crashed || m_suppressModalPopups) return;
        QString msg = QString("Category: %1\nExit Code: %2\n\n%3")
                          .arg(rep.category).arg(rep.exitCode).arg(rep.summary);
        if (!rep.crashReportPath.isEmpty()) {
            msg += QString("\n\nCrash Report:\n%1").arg(rep.crashReportPath);
        }
        QMessageBox::warning(this, "Minecraft Exited Unexpectedly", msg);
    });

    // Cross-page & dialog signals
    connect(m_serversPage, &LocalServersPage::openServerPolicySettingsRequested, this, [this]() {
        navigateToSettingsCategory(SettingsPage::CatLocalServers);
    });
    connect(m_settingsPage, &SettingsPage::openDownloadsRequested, this, &MainWindow::openDownloadsManager);
    connect(m_settingsPage, &SettingsPage::openBackupsRequested, this, &MainWindow::openBackupManager);
    connect(m_settingsPage, &SettingsPage::openDiagnosticsRequested, this, &MainWindow::openDiagnostics);
    connect(m_settingsPage, &SettingsPage::openUpdateDialogRequested, this, [this]() { openUpdatePreview(false); });

    // Reactive state updates
    connect(m_state, &AppState::settingsChanged, this, [this]() {
        m_theme->applyTheme(qApp, m_state->settings());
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

void MainWindow::navigateTo(int index) {
    if (index < 0 || index >= m_stack->count()) return;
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
    if (m_settingsPage) m_settingsPage->selectCategory(categoryIndex);
}

void MainWindow::openDownloadsManager() {
    DownloadsManagerDialog dlg(m_state, this);
    dlg.exec();
}

void MainWindow::openBackupManager() {
    BackupManagerDialog dlg(m_state, this);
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

void MainWindow::refreshChrome() {
    // 1. Active Account in Bottom Launch Panel (real persistent account + authentic skin head avatar)
    if (const auto* a = m_state->activeAccount()) {
        const QString mcVerHint = m_state->selectedTarget() ? m_state->selectedTarget()->mcVersion : QString();
        const auto effSkin = m_state->localSkinService().resolveEffectiveSkin(*a, mcVerHint);
        QPixmap avPm = effSkin.hasTextureFile ? SkinPreviewWidget::extractSkinHeadAvatar(effSkin.pngFilePath, 28) : QPixmap();
        if (avPm.isNull()) {
            avPm = IconFactory::avatarPixmap(a->username, a->avatarColor, a->type == AccountType::Microsoft, 28);
        }
        m_accountBtn->setIcon(QIcon(avPm));
        m_accountBtn->setText(QString(" %1\n %2").arg(a->username, accountTypeName(a->type)));
    } else {
        m_accountBtn->setIcon(QIcon(IconFactory::avatarPixmap("+", "#4B525C", false, 28)));
        m_accountBtn->setText(" No Account\n Click to add");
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
