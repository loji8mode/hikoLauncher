#include "HomePlayPage.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/InstanceVersionEditorDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"
#include "../widgets/VersionSelectorWidget.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollArea>

namespace hiko {

static void clearLayout(QLayout* lay) {
    if (!lay) return;
    while (QLayoutItem* item = lay->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        if (QLayout* child = item->layout()) clearLayout(child);
        delete item;
    }
}

HomePlayPage::HomePlayPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // Scrollable main content (NO news, NO ads, NO promotional banners)
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* content = new QWidget(scroll);
    auto* lay = new QVBoxLayout(content);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(14);

    // ---- 1. Selected Launch Target Hero Card ----
    auto* hero = new QFrame(content);
    hero->setObjectName("SelectedCard");
    auto* heroLay = new QVBoxLayout(hero);
    heroLay->setContentsMargins(18, 16, 18, 16);
    heroLay->setSpacing(12);

    auto* heroTop = new QHBoxLayout();
    heroTop->setSpacing(14);

    m_heroIcon = new QLabel(hero);
    m_heroIcon->setFixedSize(56, 56);
    heroTop->addWidget(m_heroIcon);

    auto* heroInfo = new QVBoxLayout();
    heroInfo->setSpacing(4);
    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);
    m_heroTitle = new QLabel(hero);
    m_heroTitle->setObjectName("HeroTitle");
    m_heroTypeBadge = new Badge("Instance", BadgeTone::Pink, hero);
    m_heroStatusBadge = new Badge("Installed", BadgeTone::Green, hero);
    titleRow->addWidget(m_heroTitle);
    titleRow->addWidget(m_heroTypeBadge);
    titleRow->addWidget(m_heroStatusBadge);
    titleRow->addStretch();
    heroInfo->addLayout(titleRow);

    m_heroMeta = new QLabel(hero);
    m_heroMeta->setObjectName("SecondaryText");
    m_heroSpecs = new QLabel(hero);
    m_heroSpecs->setObjectName("MutedText");
    heroInfo->addWidget(m_heroMeta);
    heroInfo->addWidget(m_heroSpecs);
    heroTop->addLayout(heroInfo, 1);

    // Quick Hero Actions
    auto* heroBtns = new QHBoxLayout();
    heroBtns->setSpacing(6);
    auto* switchBtn = new QPushButton("Switch Version / Instance", hero);
    auto* editHeroBtn = new QPushButton("Edit", hero);
    editHeroBtn->setObjectName("PinkBtn");
    auto* modsQuickBtn = new QPushButton("Mods", hero);
    auto* worldsQuickBtn = new QPushButton("Worlds", hero);
    auto* folderQuickBtn = new QPushButton("Folder", hero);
    auto* logsQuickBtn = new QPushButton("Logs", hero);
    auto* errPreviewBtn = new QPushButton("Test Error State", hero);
    errPreviewBtn->setToolTip("Preview how hikoLauncher presents launch errors without interrupting normal workflow.");

    heroBtns->addWidget(switchBtn);
    heroBtns->addWidget(editHeroBtn);
    heroBtns->addWidget(modsQuickBtn);
    heroBtns->addWidget(worldsQuickBtn);
    heroBtns->addWidget(folderQuickBtn);
    heroBtns->addWidget(logsQuickBtn);
    heroBtns->addStretch();
    heroBtns->addWidget(errPreviewBtn);

    heroLay->addLayout(heroTop);
    heroLay->addLayout(heroBtns);
    lay->addWidget(hero);

    // ---- 2. Launch Progress / Running / Error Strip ----
    m_launchStrip = new QFrame(content);
    m_launchStrip->setObjectName("BannerInfo");
    auto* lsLay = new QHBoxLayout(m_launchStrip);
    lsLay->setContentsMargins(12, 8, 12, 8);
    lsLay->setSpacing(10);

    m_launchMsg = new QLabel(m_launchStrip);
    m_launchMsg->setWordWrap(true);
    m_launchBar = new QProgressBar(m_launchStrip);
    m_launchBar->setRange(0, 100);
    m_launchBar->setFixedWidth(180);
    m_cancelLaunchBtn = new QPushButton("Cancel", m_launchStrip);
    m_stopGameBtn = new QPushButton("Stop Mock Game", m_launchStrip);
    m_stopGameBtn->setObjectName("DangerBtn");
    m_viewLogsInlineBtn = new QPushButton("View Logs", m_launchStrip);

    lsLay->addWidget(m_launchMsg, 1);
    lsLay->addWidget(m_launchBar);
    lsLay->addWidget(m_cancelLaunchBtn);
    lsLay->addWidget(m_stopGameBtn);
    lsLay->addWidget(m_viewLogsInlineBtn);
    m_launchStrip->hide();
    lay->addWidget(m_launchStrip);

    // ---- 3. Two-Column Useful Launcher Workspace ----
    auto* cols = new QHBoxLayout();
    cols->setSpacing(14);

    // Left Column: Quick Launch Targets (Recent Instances & Installed Versions)
    auto* leftCard = new QFrame(content);
    leftCard->setObjectName("Card");
    auto* leftRoot = new QVBoxLayout(leftCard);
    leftRoot->setContentsMargins(14, 12, 14, 12);
    leftRoot->setSpacing(10);

    auto* lHdr = new QHBoxLayout();
    auto* lTitle = new QLabel("Quick Launch Targets", leftCard);
    lTitle->setObjectName("SectionTitle");
    auto* newInstBtn = new QPushButton("+ New Instance", leftCard);
    newInstBtn->setObjectName("PrimaryBtn");
    auto* allInstBtn = new QPushButton("All Instances →", leftCard);
    allInstBtn->setObjectName("GhostBtn");
    lHdr->addWidget(lTitle);
    lHdr->addStretch();
    lHdr->addWidget(allInstBtn);
    lHdr->addWidget(newInstBtn);
    leftRoot->addLayout(lHdr);

    auto* worldNote = new QLabel("Saved launch target = your selected Minecraft version or instance. Worlds are selected normally inside Minecraft.", leftCard);
    worldNote->setObjectName("MutedText");
    worldNote->setWordWrap(true);
    leftRoot->addWidget(worldNote);

    m_quickTargetsLay = new QVBoxLayout();
    m_quickTargetsLay->setSpacing(6);
    leftRoot->addLayout(m_quickTargetsLay);
    leftRoot->addStretch();
    cols->addWidget(leftCard, 3);

    // Right Column: Local Servers & System Snapshot
    auto* rightCol = new QVBoxLayout();
    rightCol->setSpacing(14);

    auto* srvCard = new QFrame(content);
    srvCard->setObjectName("Card");
    auto* srvRoot = new QVBoxLayout(srvCard);
    srvRoot->setContentsMargins(14, 12, 14, 12);
    srvRoot->setSpacing(10);

    auto* sHdr = new QHBoxLayout();
    auto* sTitle = new QLabel("Local Servers", srvCard);
    sTitle->setObjectName("SectionTitle");
    auto* openSrvPageBtn = new QPushButton("Manage Servers →", srvCard);
    openSrvPageBtn->setObjectName("GhostBtn");
    sHdr->addWidget(sTitle);
    sHdr->addStretch();
    sHdr->addWidget(openSrvPageBtn);
    srvRoot->addLayout(sHdr);

    m_serversSnapLay = new QVBoxLayout();
    m_serversSnapLay->setSpacing(8);
    srvRoot->addLayout(m_serversSnapLay);
    rightCol->addWidget(srvCard);

    auto* sysCard = new QFrame(content);
    sysCard->setObjectName("Card");
    auto* sysRoot = new QVBoxLayout(sysCard);
    sysRoot->setContentsMargins(14, 12, 14, 12);
    sysRoot->setSpacing(8);

    auto* sysTitle = new QLabel("System & Launcher Readiness", sysCard);
    sysTitle->setObjectName("SectionTitle");
    m_sysSnapLbl = new QLabel(sysCard);
    m_sysSnapLbl->setObjectName("SecondaryText");
    m_sysSnapLbl->setWordWrap(true);
    m_ramSnapBar = new QProgressBar(sysCard);
    m_ramSnapBar->setRange(0, 100);
    m_ramSnapBar->setTextVisible(false);
    m_ramSnapBar->setFixedHeight(9);
    auto* tasksLink = new QPushButton("View Downloads && Tasks →", sysCard);
    tasksLink->setObjectName("GhostBtn");

    sysRoot->addWidget(sysTitle);
    sysRoot->addWidget(m_sysSnapLbl);
    sysRoot->addWidget(m_ramSnapBar);
    sysRoot->addWidget(tasksLink, 0, Qt::AlignRight);
    rightCol->addWidget(sysCard);
    rightCol->addStretch();

    cols->addLayout(rightCol, 2);
    lay->addLayout(cols, 1);

    scroll->setWidget(content);
    outer->addWidget(scroll, 1);

    // ---- 4. Bottom TLauncher-Inspired Launch Dock (§10, §11) ----
    auto* dock = new QFrame(this);
    dock->setObjectName("LaunchDock");
    auto* dLay = new QHBoxLayout(dock);
    dLay->setContentsMargins(18, 12, 18, 12);
    dLay->setSpacing(10);

    // Account Selector
    auto* accCol = new QVBoxLayout();
    accCol->setSpacing(3);
    auto* accLbl = new QLabel("Account", dock);
    accLbl->setObjectName("MutedText");
    auto* accRow = new QHBoxLayout();
    accRow->setSpacing(4);
    m_accountCombo = new QComboBox(dock);
    m_accountCombo->setMinimumWidth(165);
    auto* manageAccBtn = new QPushButton("Manage", dock);
    manageAccBtn->setToolTip("Open Account Manager");
    accRow->addWidget(m_accountCombo);
    accRow->addWidget(manageAccBtn);
    accCol->addWidget(accLbl);
    accCol->addLayout(accRow);
    dLay->addLayout(accCol);

    // Version / Instance Selector
    auto* verCol = new QVBoxLayout();
    verCol->setSpacing(3);
    auto* verLbl = new QLabel("Selected Minecraft Version / Instance", dock);
    verLbl->setObjectName("MutedText");
    auto* verRow = new QHBoxLayout();
    verRow->setSpacing(6);
    m_selectorBtn = new QPushButton(dock);
    m_selectorBtn->setMinimumWidth(290);
    m_selectorBtn->setStyleSheet("text-align: left; padding: 7px 12px;");
    m_editDockBtn = new QPushButton("Edit", dock);
    m_editDockBtn->setToolTip("Edit selected version or instance (Mods, Worlds, Java, Settings)");
    verRow->addWidget(m_selectorBtn, 1);
    verRow->addWidget(m_editDockBtn);
    verCol->addWidget(verLbl);
    verCol->addLayout(verRow);
    dLay->addLayout(verCol, 1);

    // Prominent Play / Install Button
    m_playBtn = new QPushButton("Play (Mock)", dock);
    m_playBtn->setObjectName("PlayBtn");
    m_playBtn->setMinimumSize(168, 46);
    dLay->addWidget(m_playBtn, 0, Qt::AlignBottom);

    outer->addWidget(dock);

    // Connections
    auto openSelector = [this]() {
        VersionSelectorPopup pop(m_state, this);
        pop.exec();
    };
    auto openEditor = [this](int section) {
        if (auto* t = m_state->selectedTarget()) {
            InstanceVersionEditorDialog dlg(m_state, t->id, section, this);
            dlg.exec();
        }
    };

    connect(switchBtn, &QPushButton::clicked, this, openSelector);
    connect(m_selectorBtn, &QPushButton::clicked, this, openSelector);
    connect(editHeroBtn, &QPushButton::clicked, this, [openEditor]() { openEditor(0); });
    connect(m_editDockBtn, &QPushButton::clicked, this, [openEditor]() { openEditor(0); });
    connect(modsQuickBtn, &QPushButton::clicked, this, [openEditor]() { openEditor(1); });
    connect(worldsQuickBtn, &QPushButton::clicked, this, [openEditor]() { openEditor(2); });
    connect(folderQuickBtn, &QPushButton::clicked, this, [this]() {
        if (auto* t = m_state->selectedTarget()) {
            QMessageBox::information(this, "Open Folder (Mock)", "Game folder:\n" + t->installPath);
        }
    });
    connect(logsQuickBtn, &QPushButton::clicked, this, [openEditor]() { openEditor(11); });
    connect(errPreviewBtn, &QPushButton::clicked, this, [this]() { m_state->triggerMockLaunchError(); });

    connect(m_cancelLaunchBtn, &QPushButton::clicked, m_state, &AppState::cancelMockLaunch);
    connect(m_stopGameBtn, &QPushButton::clicked, m_state, &AppState::stopMockRunningGame);
    connect(m_viewLogsInlineBtn, &QPushButton::clicked, this, &HomePlayPage::openDiagnosticsRequested);

    connect(newInstBtn, &QPushButton::clicked, this, [this]() {
        CreateInstanceDialog dlg(m_state, "", this);
        dlg.exec();
    });
    connect(allInstBtn, &QPushButton::clicked, this, [this]() { emit navigateRequested(2); });
    connect(openSrvPageBtn, &QPushButton::clicked, this, [this]() { emit navigateRequested(5); });
    connect(tasksLink, &QPushButton::clicked, this, [this]() { emit navigateRequested(6); });
    connect(manageAccBtn, &QPushButton::clicked, this, &HomePlayPage::openAccountsRequested);

    connect(m_accountCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx >= 0) m_state->setActiveAccount(m_accountCombo->itemData(idx).toString());
    });
    connect(m_playBtn, &QPushButton::clicked, this, [this]() {
        if (m_state->launchPhase() == LaunchPhase::Running) {
            m_state->stopMockRunningGame();
        } else {
            m_state->startMockLaunch();
        }
    });

    connect(m_state, &AppState::targetsChanged, this, &HomePlayPage::refreshAll);
    connect(m_state, &AppState::selectionChanged, this, &HomePlayPage::refreshAll);
    connect(m_state, &AppState::accountsChanged, this, &HomePlayPage::refreshAll);
    connect(m_state, &AppState::serversChanged, this, &HomePlayPage::refreshAll);
    connect(m_state, &AppState::launchStateChanged, this, &HomePlayPage::refreshAll);
    connect(m_state, &AppState::tasksChanged, this, &HomePlayPage::refreshAll);

    refreshAll();
}

void HomePlayPage::refreshAll() {
    // 1. Selected Launch Target Hero + Dock
    if (const auto* t = m_state->selectedTarget()) {
        m_heroIcon->setPixmap(IconFactory::targetIcon(*t, 52));
        m_heroTitle->setText(t->name);
        static_cast<Badge*>(m_heroTypeBadge)->setBadge(
            t->isInstance ? "Custom Instance" : versionCategoryName(t->category),
            t->isInstance ? BadgeTone::Pink : BadgeTone::Info);

        if (t->running) {
            static_cast<Badge*>(m_heroStatusBadge)->setBadge("Running (Mock)", BadgeTone::Pink);
        } else if (t->installed) {
            static_cast<Badge*>(m_heroStatusBadge)->setBadge("Installed", BadgeTone::Green);
        } else {
            static_cast<Badge*>(m_heroStatusBadge)->setBadge("Not Installed", BadgeTone::Warning);
        }

        m_heroMeta->setText(
            QString("Minecraft %1  •  %2%3  •  Last played: %4")
                .arg(t->mcVersion, loaderName(t->loader),
                     t->loaderVersion.isEmpty() ? "" : (" " + t->loaderVersion),
                     t->lastPlayed));

        const int ram = t->useGlobalMemory ? m_state->settings().globalMaxRamMb : t->maxRamMb;
        m_heroSpecs->setText(
            QString("Mods: %1  •  Worlds: %2  •  RAM: %3 MB (%4)  •  Size: %5")
                .arg(t->mods.size()).arg(t->worlds.size()).arg(ram)
                .arg(t->useGlobalMemory ? "Global" : "Custom", t->sizeText));

        m_selectorBtn->setIcon(QIcon(IconFactory::targetIcon(*t, 22)));
        m_selectorBtn->setText(QString("%1  [%2 • %3]  ▾")
                                   .arg(t->name, t->mcVersion, loaderName(t->loader)));

        if (m_state->launchPhase() == LaunchPhase::Preparing) {
            m_playBtn->setText("Preparing...");
            m_playBtn->setEnabled(false);
        } else if (m_state->launchPhase() == LaunchPhase::Running) {
            m_playBtn->setText("Running (Stop Mock)");
            m_playBtn->setEnabled(true);
        } else if (!t->installed) {
            m_playBtn->setText("Install (Mock)");
            m_playBtn->setEnabled(true);
        } else {
            m_playBtn->setText("Play (Mock)");
            m_playBtn->setEnabled(true);
        }
    }

    // 2. Launch Feedback Strip
    const auto phase = m_state->launchPhase();
    if (phase == LaunchPhase::Idle) {
        m_launchStrip->hide();
    } else {
        m_launchStrip->show();
        if (phase == LaunchPhase::Preparing) {
            m_launchStrip->setObjectName("BannerInfo");
            m_launchMsg->setText(m_state->launchStatusText());
            m_launchBar->setValue(m_state->launchProgress());
            m_launchBar->show();
            m_cancelLaunchBtn->show();
            m_stopGameBtn->hide();
        } else if (phase == LaunchPhase::Running) {
            m_launchStrip->setObjectName("BannerSuccess");
            m_launchMsg->setText(m_state->launchStatusText());
            m_launchBar->hide();
            m_cancelLaunchBtn->hide();
            m_stopGameBtn->show();
        } else if (phase == LaunchPhase::Error) {
            m_launchStrip->setObjectName("BannerError");
            m_launchMsg->setText(m_state->launchErrorText());
            m_launchBar->hide();
            m_cancelLaunchBtn->hide();
            m_stopGameBtn->hide();
        }
        m_launchStrip->style()->unpolish(m_launchStrip);
        m_launchStrip->style()->polish(m_launchStrip);
    }

    // 3. Accounts Combo
    m_accountCombo->blockSignals(true);
    m_accountCombo->clear();
    int activeIdx = 0;
    for (int i = 0; i < m_state->accounts().size(); ++i) {
        const auto& a = m_state->accounts()[i];
        m_accountCombo->addItem(
            QIcon(IconFactory::avatarPixmap(a.username, a.avatarColor, a.type == AccountType::Microsoft, 18)),
            QString("%1 (%2)").arg(a.username, a.type == AccountType::Local ? "Local" : "MS Mock"),
            a.id);
        if (a.id == m_state->activeAccountId()) activeIdx = i;
    }
    m_accountCombo->setCurrentIndex(activeIdx);
    m_accountCombo->blockSignals(false);

    // 4. Quick Launch Targets List
    clearLayout(m_quickTargetsLay);
    int shown = 0;
    for (const auto& t : m_state->targets()) {
        if (!t.isInstance && !t.installed) continue;
        if (shown >= 5) break;

        auto* rowFrame = new QFrame(this);
        rowFrame->setObjectName(t.id == m_state->selectedTargetId() ? "SelectedCard" : "SubPanel");
        auto* rl = new QHBoxLayout(rowFrame);
        rl->setContentsMargins(10, 7, 10, 7);
        rl->setSpacing(10);

        auto* ic = new QLabel(rowFrame);
        ic->setPixmap(IconFactory::targetIcon(t, 30));
        rl->addWidget(ic);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(1);
        auto* n = new QLabel(t.name, rowFrame);
        n->setStyleSheet("font-weight: 600;");
        auto* sub = new QLabel(QString("MC %1 • %2 • %3").arg(t.mcVersion, loaderName(t.loader), t.lastPlayed), rowFrame);
        sub->setObjectName("MutedText");
        mid->addWidget(n);
        mid->addWidget(sub);
        rl->addLayout(mid, 1);

        const QString tid = t.id;
        auto* selBtn = new QPushButton(t.id == m_state->selectedTargetId() ? "Selected" : "Select", rowFrame);
        selBtn->setEnabled(t.id != m_state->selectedTargetId());
        connect(selBtn, &QPushButton::clicked, this, [this, tid]() { m_state->setSelectedTarget(tid); });

        auto* edBtn = new QPushButton("Edit", rowFrame);
        connect(edBtn, &QPushButton::clicked, this, [this, tid]() {
            InstanceVersionEditorDialog dlg(m_state, tid, 0, this);
            dlg.exec();
        });

        rl->addWidget(selBtn);
        rl->addWidget(edBtn);
        m_quickTargetsLay->addWidget(rowFrame);
        ++shown;
    }

    // 5. Local Servers Snapshot
    clearLayout(m_serversSnapLay);
    for (int i = 0; i < qMin(2, m_state->servers().size()); ++i) {
        const auto& s = m_state->servers()[i];
        auto* sc = new QFrame(this);
        sc->setObjectName("SubPanel");
        auto* sl = new QVBoxLayout(sc);
        sl->setContentsMargins(10, 8, 10, 8);
        sl->setSpacing(5);

        auto* top = new QHBoxLayout();
        auto* sn = new QLabel(s.name, sc);
        sn->setStyleSheet("font-weight: 600;");
        top->addWidget(sn);
        top->addStretch();
        top->addWidget(new Badge(serverStatusName(s.status),
                                 s.status == ServerStatus::Running ? BadgeTone::Green : BadgeTone::Neutral, sc));
        sl->addLayout(top);

        auto* meta = new QLabel(
            QString("%1 %2  •  %3:%4 (%5)  •  Players: %6/%7")
                .arg(s.mcVersion, loaderName(s.loader), s.address).arg(s.port)
                .arg(networkModeName(s.networkMode)).arg(s.onlinePlayers).arg(s.maxPlayers), sc);
        meta->setObjectName("MutedText");
        sl->addWidget(meta);

        auto* btns = new QHBoxLayout();
        const QString sid = s.id;
        auto* conBtn = new QPushButton("Console", sc);
        auto* copyBtn = new QPushButton("Copy IP", sc);
        connect(conBtn, &QPushButton::clicked, this, [this, sid]() { emit openServerManagerRequested(sid, 1); });
        connect(copyBtn, &QPushButton::clicked, this, [s]() {
            QApplication::clipboard()->setText(QString("%1:%2").arg(s.address).arg(s.port));
        });
        btns->addWidget(conBtn);
        btns->addWidget(copyBtn);
        btns->addStretch();
        sl->addLayout(btns);
        m_serversSnapLay->addWidget(sc);
    }

    // 6. System Readiness Snapshot
    const auto& sys = m_state->systemInfo();
    const int usedRam = qMax(0, sys.totalRamMb - sys.availableRamMb);
    const int ramPct = sys.totalRamMb > 0 ? qBound(0, usedRam * 100 / sys.totalRamMb, 100) : 0;
    m_sysSnapLbl->setText(
        QString("CPU: %1 (%2 threads)\nRAM: %3 / %4 MB used (%5%)  •  Java Runtimes: %6  •  Active Tasks: %7")
            .arg(sys.cpuModel).arg(sys.cpuCores)
            .arg(usedRam).arg(sys.totalRamMb).arg(ramPct)
            .arg(m_state->javaRuntimes().size())
            .arg(m_state->activeTaskCount()));
    m_ramSnapBar->setValue(ramPct);
}

} // namespace hiko
