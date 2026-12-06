#include "LocalServersPage.h"

#include "../core/DirectoryOpener.h"
#include "../core/MissingDependencyService.h"
#include "../core/ServerConfigService.h"
#include "../dialogs/CreateServerWizard.h"
#include "../dialogs/ServerCompatibilityDialog.h"
#include "../dialogs/ServerNetworkDialogs.h"
#include "../widgets/Badge.h"

#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTimer>
#include <QVBoxLayout>

namespace hiko {

static BadgeTone toneForServerState(DedicatedServerState st) {
    switch (st) {
        case DedicatedServerState::Running: return BadgeTone::Green;
        case DedicatedServerState::Starting:
        case DedicatedServerState::Installing:
        case DedicatedServerState::Stopping: return BadgeTone::Pink;
        case DedicatedServerState::Failed: return BadgeTone::Warning;
        case DedicatedServerState::NotInstalled:
        case DedicatedServerState::Stopped: return BadgeTone::Neutral;
    }
    return BadgeTone::Neutral;
}

LocalServersPage::LocalServersPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 10);
    root->setSpacing(10);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // ================= LEFT PANE: Server List =================
    auto* leftPane = new QFrame(splitter);
    leftPane->setObjectName("Card");
    leftPane->setMinimumWidth(232);
    leftPane->setMaximumWidth(285);
    auto* lLay = new QVBoxLayout(leftPane);
    lLay->setContentsMargins(10, 10, 10, 10);
    lLay->setSpacing(8);

    auto* lHdr = new QHBoxLayout();
    auto* lTitle = new QLabel("Local Servers", leftPane);
    lTitle->setObjectName("SectionTitle");
    lHdr->addWidget(lTitle);
    lHdr->addStretch();
    lLay->addLayout(lHdr);

    auto* lBtns = new QHBoxLayout();
    lBtns->setSpacing(6);
    m_createBtn = new QPushButton("+ New Server", leftPane);
    m_createBtn->setObjectName("PrimaryBtn");
    m_createBtn->setStyleSheet("padding: 5px 8px;");
    m_stopAllBtn = new QPushButton("Stop All", leftPane);
    m_stopAllBtn->setObjectName("DangerBtn");
    m_stopAllBtn->setStyleSheet("padding: 5px 8px;");
    lBtns->addWidget(m_createBtn, 1);
    lBtns->addWidget(m_stopAllBtn);
    lLay->addLayout(lBtns);

    m_serverList = new QListWidget(leftPane);
    m_serverList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_serverList->setSpacing(3);
    lLay->addWidget(m_serverList, 1);

    splitter->addWidget(leftPane);

    // ================= RIGHT PANE: Selected Server Management =================
    auto* rightWrap = new QWidget(splitter);
    auto* rLay = new QVBoxLayout(rightWrap);
    rLay->setContentsMargins(0, 0, 0, 0);
    rLay->setSpacing(8);

    // Empty state
    m_emptyStateWidget = new QFrame(rightWrap);
    m_emptyStateWidget->setObjectName("Card");
    auto* esLay = new QVBoxLayout(m_emptyStateWidget);
    esLay->setContentsMargins(24, 36, 24, 36);
    esLay->setSpacing(10);
    esLay->setAlignment(Qt::AlignCenter);
    auto* esTitle = new QLabel("No Local Dedicated Servers Yet", m_emptyStateWidget);
    esTitle->setObjectName("SectionTitle");
    esTitle->setAlignment(Qt::AlignCenter);
    auto* esSub = new QLabel(
        "Create an independent Vanilla, Fabric, Forge, or NeoForge dedicated Minecraft server\n"
        "from scratch, from an existing client profile, or from a copy of an existing world.",
        m_emptyStateWidget);
    esSub->setObjectName("SecondaryText");
    esSub->setAlignment(Qt::AlignCenter);
    esSub->setWordWrap(true);
    auto* esBtn = new QPushButton("+ Create Dedicated Server", m_emptyStateWidget);
    esBtn->setObjectName("PrimaryBtn");
    connect(esBtn, &QPushButton::clicked, this, [this]() { m_createBtn->click(); });
    esLay->addWidget(esTitle);
    esLay->addWidget(esSub);
    esLay->addWidget(esBtn, 0, Qt::AlignCenter);
    rLay->addWidget(m_emptyStateWidget, 1);

    // Active detail container
    m_detailContainer = new QWidget(rightWrap);
    auto* dLay = new QVBoxLayout(m_detailContainer);
    dLay->setContentsMargins(0, 0, 0, 0);
    dLay->setSpacing(8);

    // --- Header Card ---
    auto* hdrCard = new QFrame(m_detailContainer);
    hdrCard->setObjectName("Card");
    auto* hcLay = new QVBoxLayout(hdrCard);
    hcLay->setContentsMargins(12, 10, 12, 10);
    hcLay->setSpacing(8);

    auto* hRow1 = new QHBoxLayout();
    hRow1->setSpacing(8);
    m_srvTitleLbl = new QLabel(hdrCard);
    m_srvTitleLbl->setStyleSheet("font-size: 16px; font-weight: 800;");
    m_srvStatusBadge = new Badge("Stopped", BadgeTone::Neutral, hdrCard);
    m_srvAddrLbl = new QLabel(hdrCard);
    m_srvAddrLbl->setObjectName("SecondaryText");
    m_copyAddrBtn = new QPushButton("Copy Address", hdrCard);
    m_copyAddrBtn->setStyleSheet("padding: 4px 8px;");
    m_shareInviteBtn = new QPushButton("Share...", hdrCard);
    m_shareInviteBtn->setToolTip("Share Connection Details & Multiplayer Invitation");
    m_shareInviteBtn->setStyleSheet("padding: 4px 8px;");
    hRow1->addWidget(m_srvTitleLbl);
    hRow1->addWidget(m_srvStatusBadge);
    hRow1->addStretch();
    hRow1->addWidget(m_srvAddrLbl);
    hRow1->addWidget(m_copyAddrBtn);
    hRow1->addWidget(m_shareInviteBtn);
    hcLay->addLayout(hRow1);

    m_srvMetaLbl = new QLabel(hdrCard);
    m_srvMetaLbl->setObjectName("SecondaryText");
    hcLay->addWidget(m_srvMetaLbl);

    auto* hRow2 = new QHBoxLayout();
    hRow2->setSpacing(4);
    m_installBtn = new QPushButton("Install Server", hdrCard);
    m_installBtn->setObjectName("PrimaryBtn");
    m_startBtn = new QPushButton("Start", hdrCard);
    m_startBtn->setObjectName("PrimaryBtn");
    m_connectBtn = new QPushButton("Connect", hdrCard);
    m_connectBtn->setObjectName("AccentPinkBtn");
    m_connectBtn->setToolTip("Launch a compatible client profile and connect to this running server");
    m_stopBtn = new QPushButton("Stop", hdrCard);
    m_stopBtn->setObjectName("DangerBtn");
    m_restartBtn = new QPushButton("Restart", hdrCard);
    m_forceStopBtn = new QPushButton("Force", hdrCard);
    m_forceStopBtn->setToolTip("Force Stop — immediately terminates ONLY this dedicated server PID");
    m_openFolderBtn = new QPushButton("Folder", hdrCard);
    m_openFolderBtn->setToolTip("Open dedicated server directory in file manager");
    m_renameBtn = new QPushButton("Rename", hdrCard);
    m_dupBtn = new QPushButton("Copy", hdrCard);
    m_dupBtn->setToolTip("Duplicate this dedicated server into a new isolated server directory");
    m_deleteBtn = new QPushButton("Delete", hdrCard);
    for (QPushButton* b : {m_installBtn, m_startBtn, m_connectBtn, m_stopBtn, m_restartBtn, m_forceStopBtn,
                           m_openFolderBtn, m_renameBtn, m_dupBtn, m_deleteBtn}) {
        b->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        b->setStyleSheet("padding: 4px 6px;");
    }

    hRow2->addWidget(m_installBtn);
    hRow2->addWidget(m_startBtn);
    hRow2->addWidget(m_connectBtn);
    hRow2->addWidget(m_stopBtn);
    hRow2->addWidget(m_restartBtn);
    hRow2->addWidget(m_forceStopBtn);
    hRow2->addStretch();
    hRow2->addWidget(m_openFolderBtn);
    hRow2->addWidget(m_renameBtn);
    hRow2->addWidget(m_dupBtn);
    hRow2->addWidget(m_deleteBtn);
    hcLay->addLayout(hRow2);

    // Install progress bar
    m_installBarWrap = new QWidget(hdrCard);
    auto* ibLay = new QHBoxLayout(m_installBarWrap);
    ibLay->setContentsMargins(0, 2, 0, 0);
    ibLay->setSpacing(8);
    m_installBar = new QProgressBar(m_installBarWrap);
    m_installBar->setRange(0, 100);
    m_installBar->setFixedHeight(12);
    m_installLbl = new QLabel(m_installBarWrap);
    m_installLbl->setObjectName("SecondaryText");
    m_cancelInstallBtn = new QPushButton("Cancel Install", m_installBarWrap);
    ibLay->addWidget(m_installBar, 1);
    ibLay->addWidget(m_installLbl);
    ibLay->addWidget(m_cancelInstallBtn);
    m_installBarWrap->setVisible(false);
    hcLay->addWidget(m_installBarWrap);

    // EULA / Error banner
    m_bannerWrap = new QFrame(hdrCard);
    m_bannerWrap->setStyleSheet("QFrame { background: rgba(245,158,11,0.12); border: 1px solid rgba(245,158,11,0.45); border-radius: 6px; }");
    auto* bLay = new QHBoxLayout(m_bannerWrap);
    bLay->setContentsMargins(10, 6, 10, 6);
    m_bannerLbl = new QLabel(m_bannerWrap);
    m_bannerLbl->setWordWrap(true);
    m_bannerEulaBtn = new QPushButton("Accept Minecraft EULA...", m_bannerWrap);
    m_bannerEulaBtn->setObjectName("PrimaryBtn");
    m_bannerDiagActionBtn = new QPushButton("Inspect", m_bannerWrap);
    m_bannerDiagActionBtn->setObjectName("AccentPinkBtn");
    m_bannerDiagActionBtn->setVisible(false);
    bLay->addWidget(m_bannerLbl, 1);
    bLay->addWidget(m_bannerDiagActionBtn);
    bLay->addWidget(m_bannerEulaBtn);
    m_bannerWrap->setVisible(false);
    hcLay->addWidget(m_bannerWrap);

    dLay->addWidget(hdrCard);

    // ================= MANAGEMENT TABS =================
    m_tabs = new QTabWidget(m_detailContainer);

    // --- TAB 0: Interactive Console (§16) ---
    auto* tabCon = new QWidget(m_tabs);
    auto* tcLay = new QVBoxLayout(tabCon);
    tcLay->setContentsMargins(10, 10, 10, 10);
    tcLay->setSpacing(8);

    auto* conTools = new QHBoxLayout();
    m_autoScrollChk = new QCheckBox("Auto-scroll", tabCon);
    m_autoScrollChk->setChecked(true);
    auto* clearConBtn = new QPushButton("Clear Display", tabCon);
    auto* copyConBtn = new QPushButton("Copy Selected", tabCon);
    auto* openLogBtn = new QPushButton("Open Full Log File", tabCon);
    conTools->addWidget(m_autoScrollChk);
    conTools->addStretch();
    conTools->addWidget(clearConBtn);
    conTools->addWidget(copyConBtn);
    conTools->addWidget(openLogBtn);
    tcLay->addLayout(conTools);

    m_consoleOut = new QPlainTextEdit(tabCon);
    m_consoleOut->setReadOnly(true);
    m_consoleOut->setMaximumBlockCount(ServerProcessManager::kMaxConsoleLines);
    m_consoleOut->setStyleSheet("font-family: monospace; font-size: 12px;");
    tcLay->addWidget(m_consoleOut, 1);

    auto* cmdRow = new QHBoxLayout();
    m_consoleInput = new QLineEdit(tabCon);
    m_consoleInput->setPlaceholderText("Enter Minecraft server console command (e.g., list, say Hello, time set day, save-all, stop)...");
    m_consoleSendBtn = new QPushButton("Send Command", tabCon);
    m_consoleSendBtn->setObjectName("PrimaryBtn");
    cmdRow->addWidget(m_consoleInput, 1);
    cmdRow->addWidget(m_consoleSendBtn);
    tcLay->addLayout(cmdRow);
    m_tabs->addTab(tabCon, "Console");

    // --- TAB 1: Configuration (server.properties, §18) ---
    auto* tabCfgScroll = new QScrollArea(m_tabs);
    tabCfgScroll->setWidgetResizable(true);
    tabCfgScroll->setFrameShape(QFrame::NoFrame);
    auto* tabCfg = new QWidget(tabCfgScroll);
    auto* cfgLay = new QVBoxLayout(tabCfg);
    cfgLay->setContentsMargins(10, 10, 14, 10);
    cfgLay->setSpacing(8);

    m_cfgRunningNotice = new QLabel(
        "Server is currently active — changes saved to server.properties require restarting the server to take effect.",
        tabCfg);
    m_cfgRunningNotice->setStyleSheet("color: #F59E0B; font-weight: 600;");
    m_cfgRunningNotice->setWordWrap(true);
    m_cfgRunningNotice->setVisible(false);
    cfgLay->addWidget(m_cfgRunningNotice);

    auto* cf = new QFormLayout();
    cf->setSpacing(8);
    m_motdEdit = new QLineEdit(tabCfg); cf->addRow("Server MOTD:", m_motdEdit);
    m_portSpin = new QSpinBox(tabCfg); m_portSpin->setRange(1024, 65535); cf->addRow("Server Port:", m_portSpin);
    m_bindCombo = new QComboBox(tabCfg);
    m_bindCombo->addItem("Localhost Only — 127.0.0.1 (Safe Default)", static_cast<int>(ServerNetworkMode::Localhost));
    m_bindCombo->addItem("LAN — Local Network Interface", static_cast<int>(ServerNetworkMode::Lan));
    m_bindCombo->addItem("ZeroTier — Private Virtual Network", static_cast<int>(ServerNetworkMode::ZeroTier));
    m_bindCombo->addItem("Manual / Advanced Bind IP", static_cast<int>(ServerNetworkMode::Manual));
    cf->addRow("Network Mode:", m_bindCombo);

    auto* ifaceWrap = new QWidget(tabCfg);
    auto* ifh = new QHBoxLayout(ifaceWrap);
    ifh->setContentsMargins(0, 0, 0, 0);
    ifh->setSpacing(6);
    m_netIfaceCombo = new QComboBox(ifaceWrap);
    m_netRefreshBtn = new QPushButton("Refresh", ifaceWrap);
    ifh->addWidget(m_netIfaceCombo, 1);
    ifh->addWidget(m_netRefreshBtn);
    cf->addRow("Interface / IP:", ifaceWrap);

    m_customBindEdit = new QLineEdit(tabCfg);
    m_customBindEdit->setPlaceholderText("e.g., 192.168.0.200 or 10.x.y.z");
    m_customBindEdit->setVisible(false);
    cf->addRow("Manual Bind IP:", m_customBindEdit);

    m_netEffectiveLbl = new QLabel(tabCfg);
    m_netEffectiveLbl->setWordWrap(true);
    m_netEffectiveLbl->setObjectName("SecondaryText");
    cf->addRow("Effective Address:", m_netEffectiveLbl);
    m_maxPlayersSpin = new QSpinBox(tabCfg); m_maxPlayersSpin->setRange(1, 500); cf->addRow("Max Players:", m_maxPlayersSpin);
    m_diffCombo = new QComboBox(tabCfg); m_diffCombo->addItems({"peaceful", "easy", "normal", "hard"}); cf->addRow("Difficulty:", m_diffCombo);
    m_gmCombo = new QComboBox(tabCfg); m_gmCombo->addItems({"survival", "creative", "adventure", "spectator"}); cf->addRow("Game Mode:", m_gmCombo);

    auto* flagsRow = new QWidget(tabCfg);
    auto* flh = new QHBoxLayout(flagsRow); flh->setContentsMargins(0, 0, 0, 0); flh->setSpacing(14);
    m_hardcoreChk = new QCheckBox("Hardcore", flagsRow);
    m_pvpChk = new QCheckBox("PvP", flagsRow);
    m_whitelistChk = new QCheckBox("Whitelist", flagsRow);
    m_allowFlightChk = new QCheckBox("Allow Flight", flagsRow);
    flh->addWidget(m_hardcoreChk); flh->addWidget(m_pvpChk); flh->addWidget(m_whitelistChk); flh->addWidget(m_allowFlightChk); flh->addStretch();
    cf->addRow("Gameplay Rules:", flagsRow);

    auto* dists = new QWidget(tabCfg);
    auto* dlh = new QHBoxLayout(dists); dlh->setContentsMargins(0, 0, 0, 0); dlh->setSpacing(10);
    m_spawnProtSpin = new QSpinBox(dists); m_spawnProtSpin->setRange(0, 256);
    m_viewDistSpin = new QSpinBox(dists); m_viewDistSpin->setRange(3, 32);
    m_simDistSpin = new QSpinBox(dists); m_simDistSpin->setRange(3, 32);
    dlh->addWidget(new QLabel("Spawn Prot:", dists)); dlh->addWidget(m_spawnProtSpin);
    dlh->addWidget(new QLabel("View:", dists)); dlh->addWidget(m_viewDistSpin);
    dlh->addWidget(new QLabel("Simulation:", dists)); dlh->addWidget(m_simDistSpin);
    dlh->addStretch();
    cf->addRow("Distances:", dists);

    m_onlineModeChk = new QCheckBox("Online Mode (Verify official Minecraft accounts)", tabCfg);
    cf->addRow("Authentication:", m_onlineModeChk);
    m_offlineWarnLbl = new QLabel(
        "WARNING: Online authentication is disabled (online-mode=false). ZeroTier membership does NOT authenticate "
        "Minecraft player identities, and ordinary offline whitelists only check usernames. Bind only to 127.0.0.1 or a private authorized ZeroTier/LAN network.",
        tabCfg);
    m_offlineWarnLbl->setStyleSheet("color: #F59E0B; font-size: 11px;");
    m_offlineWarnLbl->setWordWrap(true);
    m_offlineWarnLbl->setVisible(false);
    cf->addRow("", m_offlineWarnLbl);

    auto* skinSyncBox = new QWidget(tabCfg);
    auto* ssv = new QVBoxLayout(skinSyncBox);
    ssv->setContentsMargins(0, 0, 0, 0);
    ssv->setSpacing(4);
    auto* ssh = new QHBoxLayout();
    ssh->setContentsMargins(0, 0, 0, 0);
    ssh->setSpacing(8);
    m_skinSyncChk = new QCheckBox("Synchronize Local Account Skins (CustomSkinAPI)", skinSyncBox);
    m_copySkinExtraListBtn = new QPushButton("Copy ExtraList JSON", skinSyncBox);
    m_copySkinExtraListBtn->setToolTip("Copy a secret-free CustomSkinLoader ExtraList JSON for players using other launchers.");
    ssh->addWidget(m_skinSyncChk);
    ssh->addWidget(m_copySkinExtraListBtn);
    ssh->addStretch();
    ssv->addLayout(ssh);
    m_skinSyncInfoLbl = new QLabel(
        "Serves validated 64×64 local skins strictly on this server's bound IP (works over Localhost, LAN & ZeroTier, "
        "even after the GUI exits). Requires CustomSkinLoader on modded clients; unmodified Vanilla clients cannot display unsigned offline skins.",
        skinSyncBox);
    m_skinSyncInfoLbl->setObjectName("MutedText");
    m_skinSyncInfoLbl->setWordWrap(true);
    ssv->addWidget(m_skinSyncInfoLbl);
    cf->addRow("Multiplayer Skins:", skinSyncBox);

    connect(m_copySkinExtraListBtn, &QPushButton::clicked, this, [this]() {
        const auto* srv = m_state ? m_state->serverRepository().findById(m_selectedServerId) : nullptr;
        if (!srv) return;
        const auto st = m_state->serverProcessManager().skinSyncStatus(srv->id);
        const QString url = !st.rootUrl.isEmpty() ? st.rootUrl : srv->displaySkinSyncRootUrl();
        const QString json = QString::fromUtf8(ServerSkinSyncService::buildExtraListJson(srv->name, url));
        QApplication::clipboard()->setText(json);
        emit m_state->toastRequested("ExtraList Copied", "Drop into CustomSkinLoader/ExtraList/ on compatible launchers.");
    });

    m_levelNameEdit = new QLineEdit(tabCfg); cf->addRow("Level Name:", m_levelNameEdit);
    m_levelSeedEdit = new QLineEdit(tabCfg); cf->addRow("World Seed:", m_levelSeedEdit);
    m_levelTypeEdit = new QLineEdit(tabCfg); cf->addRow("World Type:", m_levelTypeEdit);
    cfgLay->addLayout(cf);

    auto* cfgBtns = new QHBoxLayout();
    auto* savePropsBtn = new QPushButton("Save server.properties", tabCfg);
    savePropsBtn->setObjectName("PrimaryBtn");
    auto* reloadPropsBtn = new QPushButton("Reload from Disk", tabCfg);
    cfgBtns->addWidget(savePropsBtn);
    cfgBtns->addWidget(reloadPropsBtn);
    cfgBtns->addStretch();
    cfgLay->addLayout(cfgBtns);
    cfgLay->addStretch();
    tabCfgScroll->setWidget(tabCfg);
    m_tabs->addTab(tabCfgScroll, "Configuration");

    // --- TAB 2: Java & Memory (§20) ---
    auto* tabJava = new QWidget(m_tabs);
    auto* tjLay = new QVBoxLayout(tabJava);
    tjLay->setContentsMargins(12, 12, 12, 12);
    tjLay->setSpacing(10);
    auto* jf = new QFormLayout();
    jf->setSpacing(8);
    m_javaCombo = new QComboBox(tabJava);
    jf->addRow("Java Runtime:", m_javaCombo);
    auto* mjRow = new QWidget(tabJava);
    auto* mjh = new QHBoxLayout(mjRow); mjh->setContentsMargins(0, 0, 0, 0);
    m_manualJavaEdit = new QLineEdit(mjRow);
    m_browseJavaBtn = new QPushButton("Browse...", mjRow);
    mjh->addWidget(m_manualJavaEdit, 1); mjh->addWidget(m_browseJavaBtn);
    jf->addRow("Manual Java Path:", mjRow);

    auto* rRow = new QWidget(tabJava);
    auto* rh = new QHBoxLayout(rRow); rh->setContentsMargins(0, 0, 0, 0); rh->setSpacing(8);
    m_minRamSpin = new QSpinBox(rRow); m_minRamSpin->setRange(256, 32768); m_minRamSpin->setSingleStep(256); m_minRamSpin->setSuffix(" MiB");
    m_maxRamSpin = new QSpinBox(rRow); m_maxRamSpin->setRange(512, 32768); m_maxRamSpin->setSingleStep(256); m_maxRamSpin->setSuffix(" MiB");
    rh->addWidget(new QLabel("Min:", rRow)); rh->addWidget(m_minRamSpin);
    rh->addWidget(new QLabel("Max:", rRow)); rh->addWidget(m_maxRamSpin);
    rh->addStretch();
    jf->addRow("Memory Allocation:", rRow);
    m_ramWarnLbl = new QLabel(tabJava);
    m_ramWarnLbl->setWordWrap(true);
    m_ramWarnLbl->setObjectName("SecondaryText");
    jf->addRow("", m_ramWarnLbl);

    m_jvmArgsEdit = new QLineEdit(tabJava);
    jf->addRow("Additional JVM Args:", m_jvmArgsEdit);
    tjLay->addLayout(jf);
    m_saveJavaBtn = new QPushButton("Save Java & Memory Settings", tabJava);
    m_saveJavaBtn->setObjectName("PrimaryBtn");
    tjLay->addWidget(m_saveJavaBtn, 0, Qt::AlignLeft);
    tjLay->addStretch();
    m_tabs->addTab(tabJava, "Java && Memory");

    // --- TAB 3: Worlds (§22) ---
    auto* tabWorlds = new QWidget(m_tabs);
    auto* twLay = new QVBoxLayout(tabWorlds);
    twLay->setContentsMargins(10, 10, 10, 10);
    twLay->setSpacing(8);
    auto* wBar = new QHBoxLayout();
    m_worldSetActiveBtn = new QPushButton("Set Active", tabWorlds);
    m_worldNewBtn = new QPushButton("+ New World", tabWorlds);
    m_worldImportBtn = new QPushButton("Import World...", tabWorlds);
    m_worldExportBtn = new QPushButton("Export (.zip)...", tabWorlds);
    m_worldOpenBtn = new QPushButton("Open Folder", tabWorlds);
    m_worldDeleteBtn = new QPushButton("Delete", tabWorlds);
    m_worldDeleteBtn->setObjectName("DangerBtn");
    wBar->addWidget(m_worldSetActiveBtn);
    wBar->addWidget(m_worldNewBtn);
    wBar->addWidget(m_worldImportBtn);
    wBar->addWidget(m_worldExportBtn);
    wBar->addWidget(m_worldOpenBtn);
    wBar->addStretch();
    wBar->addWidget(m_worldDeleteBtn);
    twLay->addLayout(wBar);

    m_worldsTable = new QTableWidget(0, 5, tabWorlds);
    m_worldsTable->setHorizontalHeaderLabels({"World Folder", "Active", "MC Version", "Dimensions", "Size"});
    m_worldsTable->horizontalHeader()->setStretchLastSection(true);
    m_worldsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_worldsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_worldsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_worldsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_worldsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    twLay->addWidget(m_worldsTable, 1);
    m_tabs->addTab(tabWorlds, "Worlds");

    // --- TAB 4: Mods (§21) ---
    auto* tabMods = new QWidget(m_tabs);
    auto* tmLay = new QVBoxLayout(tabMods);
    tmLay->setContentsMargins(10, 10, 10, 10);
    tmLay->setSpacing(8);
    m_modsNoticeLbl = new QLabel(tabMods);
    m_modsNoticeLbl->setObjectName("SecondaryText");
    m_modsNoticeLbl->setWordWrap(true);
    tmLay->addWidget(m_modsNoticeLbl);

    auto* mBar1 = new QHBoxLayout();
    mBar1->setSpacing(6);
    m_modAnalyzeBtn = new QPushButton("Analyze Compatibility", tabMods);
    m_modAnalyzeBtn->setObjectName("PrimaryBtn");
    m_modAnalyzeBtn->setToolTip("Analyze Server Compatibility (detect client-only mods, missing deps, conflicts & repair safely)");
    m_modClientCompatBtn = new QPushButton("Client Compatibility...", tabMods);
    m_modClientCompatBtn->setToolTip("Advisory check of whether a client profile can connect to this dedicated server");
    m_modInstallDepsBtn = new QPushButton("Missing Deps (None)", tabMods);
    m_modInstallDepsBtn->setObjectName("AccentPinkBtn");
    m_modInstallDepsBtn->setToolTip("Install Missing Dependencies");
    mBar1->addWidget(m_modAnalyzeBtn);
    mBar1->addWidget(m_modClientCompatBtn);
    mBar1->addWidget(m_modInstallDepsBtn);
    mBar1->addStretch();
    tmLay->addLayout(mBar1);

    auto* mBar2 = new QHBoxLayout();
    mBar2->setSpacing(6);
    m_modInstallOnlineBtn = new QPushButton("Modrinth...", tabMods);
    m_modInstallOnlineBtn->setToolTip("Install server-compatible mod from Modrinth");
    m_modAddLocalBtn = new QPushButton("+ Local JAR...", tabMods);
    m_modToggleBtn = new QPushButton("Enable / Disable", tabMods);
    m_modRemoveBtn = new QPushButton("Remove", tabMods);
    m_modRemoveBtn->setObjectName("DangerBtn");
    m_modOpenDirBtn = new QPushButton("Folder", tabMods);
    m_modOpenDirBtn->setToolTip("Open Server Mods Folder");
    for (QPushButton* b : {m_modAnalyzeBtn, m_modInstallOnlineBtn, m_modInstallDepsBtn, m_modClientCompatBtn,
                           m_modAddLocalBtn, m_modToggleBtn, m_modRemoveBtn, m_modOpenDirBtn}) {
        b->setStyleSheet("padding: 4px 8px;");
    }
    mBar2->addWidget(m_modInstallOnlineBtn);
    mBar2->addWidget(m_modAddLocalBtn);
    mBar2->addWidget(m_modToggleBtn);
    mBar2->addWidget(m_modRemoveBtn);
    mBar2->addStretch();
    mBar2->addWidget(m_modOpenDirBtn);
    tmLay->addLayout(mBar2);

    m_modsTable = new QTableWidget(0, 5, tabMods);
    m_modsTable->setHorizontalHeaderLabels({"Mod", "Mod ID", "Version", "State", "Compatibility / Dependencies"});
    m_modsTable->verticalHeader()->setVisible(false);
    m_modsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_modsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_modsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tmLay->addWidget(m_modsTable, 1);
    m_tabs->addTab(tabMods, "Mods");

    // --- TAB 5: Logs (§15-16) ---
    auto* tabLogs = new QWidget(m_tabs);
    auto* tlLay = new QVBoxLayout(tabLogs);
    tlLay->setContentsMargins(10, 10, 10, 10);
    tlLay->setSpacing(8);
    auto* logBar = new QHBoxLayout();
    m_diskLogPathLbl = new QLabel(tabLogs);
    m_diskLogPathLbl->setObjectName("SecondaryText");
    auto* refreshLogBtn = new QPushButton("Refresh", tabLogs);
    auto* copyAllLogBtn = new QPushButton("Copy All", tabLogs);
    auto* openLogsDirBtn = new QPushButton("Open Logs Folder", tabLogs);
    logBar->addWidget(m_diskLogPathLbl, 1);
    logBar->addWidget(refreshLogBtn);
    logBar->addWidget(copyAllLogBtn);
    logBar->addWidget(openLogsDirBtn);
    tlLay->addLayout(logBar);
    m_diskLogView = new QPlainTextEdit(tabLogs);
    m_diskLogView->setReadOnly(true);
    m_diskLogView->setStyleSheet("font-family: monospace; font-size: 12px;");
    tlLay->addWidget(m_diskLogView, 1);
    m_tabs->addTab(tabLogs, "Logs");

    // --- TAB 6: Real-Time Resource Monitoring (Milestone 4.2A, §§5-9) ---
    auto* tabMonScroll = new QScrollArea(m_tabs);
    tabMonScroll->setWidgetResizable(true);
    tabMonScroll->setFrameShape(QFrame::NoFrame);
    auto* tabMon = new QWidget(tabMonScroll);
    auto* monLay = new QVBoxLayout(tabMon);
    monLay->setContentsMargins(10, 10, 12, 10);
    monLay->setSpacing(8);

    auto* monTools = new QHBoxLayout();
    monTools->setSpacing(8);
    auto* rangeLbl = new QLabel("History:", tabMon);
    m_monRangeCombo = new QComboBox(tabMon);
    m_monRangeCombo->addItem("Last 1 min", static_cast<int>(MetricsHistoryRange::Last1Min));
    m_monRangeCombo->addItem("Last 5 min", static_cast<int>(MetricsHistoryRange::Last5Min));
    m_monRangeCombo->addItem("Last 15 min", static_cast<int>(MetricsHistoryRange::Last15Min));
    m_monRangeCombo->addItem("Last 1 hour", static_cast<int>(MetricsHistoryRange::Last1Hour));
    m_monRangeCombo->setCurrentIndex(1); // 5 min default
    m_monSampleTpsBtn = new QPushButton("Sample TPS/MSPT (/tick query)", tabMon);
    m_monSampleTpsBtn->setToolTip("Sends one explicit Minecraft 1.20.3+ '/tick query' command to measure real MSPT & TPS (never spams automatically).");
    m_monSampleTpsBtn->setStyleSheet("padding: 4px 9px;");
    auto* defLbl = new QLabel("Host % = total CPU • Core % = 100%/core • RSS ≠ JVM heap", tabMon);
    defLbl->setObjectName("MutedText");
    monTools->addWidget(rangeLbl);
    monTools->addWidget(m_monRangeCombo);
    monTools->addWidget(m_monSampleTpsBtn);
    monTools->addStretch();
    monTools->addWidget(defLbl);
    monLay->addLayout(monTools);

    // Compact 2x3 metric summary cards
    auto* cardsGrid = new QGridLayout();
    cardsGrid->setSpacing(6);
    auto makeCard = [&](const QString& title, QLabel** valOut) -> QFrame* {
        auto* card = new QFrame(tabMon);
        card->setObjectName("Card");
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 6, 8, 6);
        cl->setSpacing(2);
        auto* t = new QLabel(title, card);
        t->setObjectName("MutedText");
        t->setStyleSheet("font-size: 10px; font-weight: 600;");
        auto* v = new QLabel("—", card);
        v->setStyleSheet("font-size: 12px; font-weight: 700;");
        v->setWordWrap(true);
        cl->addWidget(t);
        cl->addWidget(v);
        *valOut = v;
        return card;
    };
    cardsGrid->addWidget(makeCard("State & Process", &m_monStateCardLbl), 0, 0);
    cardsGrid->addWidget(makeCard("Players", &m_monPlayersCardLbl), 0, 1);
    cardsGrid->addWidget(makeCard("CPU (Host / Core)", &m_monCpuCardLbl), 0, 2);
    cardsGrid->addWidget(makeCard("Process RSS vs -Xmx", &m_monRamCardLbl), 1, 0);
    cardsGrid->addWidget(makeCard("Uptime, Threads & Disk", &m_monUptimeCardLbl), 1, 1);
    cardsGrid->addWidget(makeCard("TPS & MSPT", &m_monTpsCardLbl), 1, 2);
    monLay->addLayout(cardsGrid);

    // Debounced resource warnings strip (§9)
    m_monWarnBanner = new QFrame(tabMon);
    m_monWarnBanner->setStyleSheet(
        "QFrame { background: rgba(245, 158, 11, 0.14); border: 1px solid rgba(245, 158, 11, 0.45); border-radius: 6px; }");
    auto* mwLay = new QHBoxLayout(m_monWarnBanner);
    mwLay->setContentsMargins(10, 6, 10, 6);
    m_monWarnLbl = new QLabel(m_monWarnBanner);
    m_monWarnLbl->setWordWrap(true);
    m_monWarnLbl->setStyleSheet("font-size: 11px; font-weight: 600;");
    mwLay->addWidget(m_monWarnLbl);
    m_monWarnBanner->setVisible(false);
    monLay->addWidget(m_monWarnBanner);

    // 2x2 native QPainter resource graphs (§8)
    auto* graphGrid = new QGridLayout();
    graphGrid->setSpacing(8);
    m_monCpuGraph = new ServerResourceGraphWidget(m_state, MetricChartKind::CpuCoreAndHost, tabMon);
    m_monRamGraph = new ServerResourceGraphWidget(m_state, MetricChartKind::MemoryRssVsHeap, tabMon);
    m_monTpsGraph = new ServerResourceGraphWidget(m_state, MetricChartKind::Tps, tabMon);
    m_monMsptGraph = new ServerResourceGraphWidget(m_state, MetricChartKind::Mspt, tabMon);
    graphGrid->addWidget(m_monCpuGraph, 0, 0);
    graphGrid->addWidget(m_monRamGraph, 0, 1);
    graphGrid->addWidget(m_monTpsGraph, 1, 0);
    graphGrid->addWidget(m_monMsptGraph, 1, 1);
    monLay->addLayout(graphGrid, 1);

    tabMonScroll->setWidget(tabMon);
    m_tabs->addTab(tabMonScroll, "Monitoring");

    dLay->addWidget(m_tabs, 1);
    rLay->addWidget(m_detailContainer, 1);
    splitter->addWidget(rightWrap);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    // ================= CONNECTIONS =================
    connect(m_createBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 0, {}, this);
        if (wiz.exec() == QDialog::Accepted && !wiz.createdServerId().isEmpty()) {
            selectServer(wiz.createdServerId());
        }
    });
    connect(m_stopAllBtn, &QPushButton::clicked, this, [this]() {
        if (m_state->runningServerCount() == 0) return;
        if (QMessageBox::question(this, "Stop All Dedicated Servers",
                                  "Send graceful 'stop' command to all active local dedicated servers?") == QMessageBox::Yes) {
            m_state->stopAllDedicatedServersGracefully(10000);
        }
    });
    connect(m_serverList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_serverList->count()) {
            const QString id = m_serverList->item(row)->data(Qt::UserRole).toString();
            if (!id.isEmpty() && id != m_selectedServerId) {
                m_selectedServerId = id;
                refreshSelectedServerDetail();
            }
        }
    });
    connect(m_serverList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (auto* it = m_serverList->itemAt(pos)) {
            showServerContextMenu(it->data(Qt::UserRole).toString(), m_serverList->viewport()->mapToGlobal(pos));
        }
    });

    connect(m_copyAddrBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) {
            const QString host = (s->bindAddress.isEmpty() || s->bindAddress == "0.0.0.0") ? QStringLiteral("127.0.0.1") : s->bindAddress;
            QApplication::clipboard()->setText(QString("%1:%2").arg(host).arg(s->port));
        }
    });
    connect(m_installBtn, &QPushButton::clicked, this, [this]() {
        if (m_selectedServerId.isEmpty()) return;
        QString err;
        if (!m_state->serverInstaller().startInstall(m_selectedServerId, m_state->isOfflineMode(), &err)) {
            QMessageBox::warning(this, "Cannot Install Server", err);
        }
    });
    connect(m_cancelInstallBtn, &QPushButton::clicked, this, [this]() {
        m_state->serverInstaller().cancelInstall();
    });
    connect(m_startBtn, &QPushButton::clicked, this, &LocalServersPage::startSelectedServer);
    connect(m_connectBtn, &QPushButton::clicked, this, [this]() {
        if (m_selectedServerId.isEmpty()) return;
        ConnectToServerDialog dlg(m_state, m_selectedServerId, this);
        dlg.exec();
    });
    connect(m_shareInviteBtn, &QPushButton::clicked, this, [this]() {
        if (m_selectedServerId.isEmpty()) return;
        ServerInvitationDialog dlg(m_state, m_selectedServerId, this);
        dlg.exec();
    });
    connect(m_stopBtn, &QPushButton::clicked, this, &LocalServersPage::stopSelectedServer);
    connect(m_restartBtn, &QPushButton::clicked, this, &LocalServersPage::restartSelectedServer);
    connect(m_forceStopBtn, &QPushButton::clicked, this, &LocalServersPage::forceStopSelectedServer);
    connect(m_openFolderBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) {
            const auto res = DirectoryOpener::openDirectory(s->runtimeDir, true);
            if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
        }
    });
    connect(m_renameBtn, &QPushButton::clicked, this, [this]() { renameServerInteractive(m_selectedServerId); });
    connect(m_dupBtn, &QPushButton::clicked, this, [this]() {
        if (m_selectedServerId.isEmpty()) return;
        if (m_state->serverProcessManager().isServerLocked(m_selectedServerId)) {
            QMessageBox::warning(this, "Server Active", "Stop the server before duplicating it so world files are consistent.");
            return;
        }
        QString err;
        const QString newId = m_state->serverRepository().duplicateServer(m_selectedServerId, {}, &err);
        if (newId.isEmpty()) QMessageBox::warning(this, "Duplicate Failed", err);
        else selectServer(newId);
    });
    connect(m_deleteBtn, &QPushButton::clicked, this, [this]() { deleteServerInteractive(m_selectedServerId); });
    connect(m_bannerEulaBtn, &QPushButton::clicked, this, [this]() {
        if (ensureEulaAcceptedInteractively(m_selectedServerId)) refreshSelectedServerDetail();
    });

    // Console actions
    auto doSendCmd = [this]() {
        if (m_selectedServerId.isEmpty()) return;
        const QString cmd = m_consoleInput->text();
        QString err;
        if (!m_state->serverProcessManager().sendCommand(m_selectedServerId, cmd, &err)) {
            QMessageBox::warning(this, "Console Command", err);
            return;
        }
        m_consoleInput->clear();
    };
    connect(m_consoleSendBtn, &QPushButton::clicked, this, doSendCmd);
    connect(m_consoleInput, &QLineEdit::returnPressed, this, doSendCmd);
    connect(clearConBtn, &QPushButton::clicked, this, [this]() {
        if (!m_selectedServerId.isEmpty()) {
            m_state->serverProcessManager().clearConsoleDisplay(m_selectedServerId);
            m_consoleOut->clear();
        }
    });
    connect(copyConBtn, &QPushButton::clicked, this, [this]() { m_consoleOut->copy(); });
    connect(openLogBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) {
            DirectoryOpener::openDirectory(s->runtimeDir + "/logs", true);
        }
    });

    // Config tab actions
    connect(m_bindCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        refreshNetworkInterfacePicker(s);
        updateNetworkBindingPreview();
    });
    connect(m_netIfaceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        updateNetworkBindingPreview();
    });
    connect(m_netRefreshBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        refreshNetworkInterfacePicker(s);
        updateNetworkBindingPreview();
    });
    connect(m_customBindEdit, &QLineEdit::textChanged, this, [this]() { updateNetworkBindingPreview(); });
    connect(m_portSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { updateNetworkBindingPreview(); });
    connect(m_onlineModeChk, &QCheckBox::toggled, this, [this](bool on) { m_offlineWarnLbl->setVisible(!on); });
    connect(savePropsBtn, &QPushButton::clicked, this, &LocalServersPage::savePropertiesFromForm);
    connect(reloadPropsBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) loadPropertiesIntoForm(*s);
    });

    // Java tab actions
    connect(m_javaCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const bool man = m_javaCombo->currentData().toString() == "__manual__";
        m_manualJavaEdit->setEnabled(man);
        m_browseJavaBtn->setEnabled(man);
    });
    connect(m_browseJavaBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Select Java Executable");
        if (!p.isEmpty()) m_manualJavaEdit->setText(p);
    });
    connect(m_maxRamSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int maxMb) {
        if (m_minRamSpin->value() > maxMb) m_minRamSpin->setValue(maxMb);
        const int rem = m_state->systemInfo().totalRamMb - maxMb;
        if (rem < 4096) {
            m_ramWarnLbl->setStyleSheet("color: #F59E0B; font-size: 11px;");
            m_ramWarnLbl->setText(QString("Warning: leaves only %1 MiB for client & OS (out of %2 MiB total).").arg(qMax(0, rem)).arg(m_state->systemInfo().totalRamMb));
        } else {
            m_ramWarnLbl->setStyleSheet("font-size: 11px;");
            m_ramWarnLbl->setText(QString("Safe allocation: leaves %1 MiB headroom for Minecraft client & OS.").arg(rem));
        }
    });
    connect(m_saveJavaBtn, &QPushButton::clicked, this, &LocalServersPage::saveJavaFromForm);

    // Worlds tab actions
    connect(m_worldSetActiveBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s || m_worldsTable->currentRow() < 0) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before switching the active world.");
            return;
        }
        const QString wName = m_worldsTable->item(m_worldsTable->currentRow(), 0)->text();
        ServerPropertiesDocument doc;
        ServerConfigService::loadPropertiesFile(s->runtimeDir, &doc);
        doc.setValue("level-name", wName);
        ServerConfigService::savePropertiesFile(s->runtimeDir, doc);
        DedicatedServerRecord upd = *s;
        upd.worldName = wName;
        m_state->serverRepository().updateServer(upd);
        refreshSelectedServerDetail();
    });
    connect(m_worldNewBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before creating a new world.");
            return;
        }
        bool ok = false;
        const QString wName = QInputDialog::getText(this, "Create New Server World",
                                                    "New world folder name (level-name):",
                                                    QLineEdit::Normal, "world_new", &ok).trimmed();
        if (!ok || wName.isEmpty() || !DataPaths::isSafeSingleFileName(wName)) return;
        ServerPropertiesDocument doc;
        ServerConfigService::loadPropertiesFile(s->runtimeDir, &doc);
        doc.setValue("level-name", wName);
        ServerConfigService::savePropertiesFile(s->runtimeDir, doc);
        DedicatedServerRecord upd = *s;
        upd.worldName = wName;
        m_state->serverRepository().updateServer(upd);
        QMessageBox::information(this, "New World Configured",
                                 QString("Active level-name set to '%1'. Minecraft will generate it fresh on next server start.").arg(wName));
        refreshSelectedServerDetail();
    });
    connect(m_worldImportBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before importing a world.");
            return;
        }
        const QString src = QFileDialog::getOpenFileName(this, "Import World Archive (.zip) — or cancel to pick folder", {}, "World ZIP (*.zip)");
        QString chosen = src;
        if (chosen.isEmpty()) chosen = QFileDialog::getExistingDirectory(this, "Select Minecraft World Folder");
        if (chosen.isEmpty()) return;
        const auto insp = ServerConfigService::inspectWorldSource(chosen, s->mcVersion);
        if (!insp.valid) {
            QMessageBox::warning(this, "Invalid World", insp.errorMessage);
            return;
        }
        if (insp.isUnsafeDowngrade) {
            if (QMessageBox::warning(this, "Unsafe World Downgrade",
                                     insp.warnings.join("\n") + "\n\nContinue importing anyway?",
                                     QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) return;
        }
        QString targetName = insp.levelName;
        targetName.replace(QRegularExpression("[^A-Za-z0-9._-]"), "_");
        if (targetName.isEmpty() || !DataPaths::isSafeSingleFileName(targetName)) targetName = "imported_world";
        const bool exists = QDir(s->runtimeDir + "/" + targetName).exists();
        if (exists && QMessageBox::question(this, "Replace Existing World?",
                                            QString("Server world '%1' already exists. Replace it?").arg(targetName)) != QMessageBox::Yes) {
            return;
        }
        QString err;
        if (!ServerConfigService::copyWorldToServer(chosen, s->runtimeDir, targetName, true, &err)) {
            QMessageBox::warning(this, "World Import Failed", err);
            return;
        }
        refreshWorldsTable(*s);
    });
    connect(m_worldExportBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s || m_worldsTable->currentRow() < 0) return;
        const QString wName = m_worldsTable->item(m_worldsTable->currentRow(), 0)->text();
        const QString dest = QFileDialog::getSaveFileName(this, "Export Server World", wName + ".zip", "ZIP Archive (*.zip)");
        if (dest.isEmpty()) return;
        QString err;
        if (!ServerConfigService::exportServerWorldToZip(s->runtimeDir, wName, dest, &err)) {
            QMessageBox::warning(this, "Export Failed", err);
        } else {
            QMessageBox::information(this, "World Exported", "Exported world cleanly to:\n" + dest);
        }
    });
    connect(m_worldOpenBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) {
            DirectoryOpener::openDirectory(s->runtimeDir, true);
        }
    });
    connect(m_worldDeleteBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s || m_worldsTable->currentRow() < 0) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before deleting a world.");
            return;
        }
        const QString wName = m_worldsTable->item(m_worldsTable->currentRow(), 0)->text();
        if (QMessageBox::warning(this, "Delete Server World",
                                 QString("Permanently delete server world '%1'?\nThis cannot be undone.").arg(wName),
                                 QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) return;
        QString err;
        if (!DataPaths::safeRemoveDirectoryInside(s->runtimeDir, s->runtimeDir + "/" + wName, &err)) {
            QMessageBox::warning(this, "Delete Failed", err);
        }
        refreshWorldsTable(*s);
    });

    // Mods tab actions (§21)
    connect(m_modAddLocalBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before adding mods.");
            return;
        }
        const QStringList files = QFileDialog::getOpenFileNames(this, "Add Local Server Mod JAR(s)", {}, "Minecraft Mods (*.jar)");
        for (const QString& f : files) {
            QString err;
            if (!ServerConfigService::addLocalServerMod(*s, f, nullptr, &err)) {
                QMessageBox::warning(this, "Add Mod Failed", err);
            }
        }
        refreshModsTable(*s);
    });
    connect(m_modInstallOnlineBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before installing mods.");
            return;
        }
        installModrinthModForServer(*s);
    });
    connect(m_modInstallDepsBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before installing dependencies.");
            return;
        }
        installMissingDepsForServer(*s);
    });
    connect(m_modToggleBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s || m_modsTable->currentRow() < 0) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before toggling mods.");
            return;
        }
        const QString rel = m_modsTable->item(m_modsTable->currentRow(), 0)->data(Qt::UserRole).toString();
        const bool wasEnabled = !rel.endsWith(".disabled", Qt::CaseInsensitive);
        QString err;
        if (!ServerConfigService::setServerModEnabled(*s, rel, !wasEnabled, nullptr, &err)) {
            QMessageBox::warning(this, "Toggle Failed", err);
        }
        refreshModsTable(*s);
    });
    connect(m_modRemoveBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s || m_modsTable->currentRow() < 0) return;
        if (m_state->serverProcessManager().isServerLocked(s->id)) {
            QMessageBox::warning(this, "Server Running", "Stop the server before removing mods.");
            return;
        }
        const QString rel = m_modsTable->item(m_modsTable->currentRow(), 0)->data(Qt::UserRole).toString();
        const QString name = m_modsTable->item(m_modsTable->currentRow(), 0)->text();
        if (QMessageBox::question(this, "Remove Server Mod", QString("Remove '%1' from this server?").arg(name)) != QMessageBox::Yes) return;
        QString err;
        if (!ServerConfigService::removeServerMod(*s, rel, &err)) {
            QMessageBox::warning(this, "Remove Failed", err);
        }
        refreshModsTable(*s);
    });
    connect(m_modAnalyzeBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        ServerCompatibilityDialog dlg(m_state, s->id, this);
        dlg.exec();
        if (dlg.changesApplied()) refreshSelectedServerDetail();
    });
    connect(m_modClientCompatBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        ClientServerCompatDialog dlg(m_state, s->id, s->sourceProfileId, this);
        dlg.exec();
    });
    connect(m_bannerDiagActionBtn, &QPushButton::clicked, this, [this]() {
        const auto* s = m_state->serverRepository().findById(m_selectedServerId);
        if (!s) return;
        if (m_bannerDiagAction == "Analyze Server Compatibility") {
            m_tabs->setCurrentIndex(4);
            m_modAnalyzeBtn->click();
        } else if (m_bannerDiagAction == "Install Missing Dependencies") {
            m_tabs->setCurrentIndex(4);
            installMissingDepsForServer(*s);
        } else if (m_bannerDiagTab >= 0) {
            m_tabs->setCurrentIndex(m_bannerDiagTab);
        }
    });
    connect(m_modOpenDirBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) {
            DirectoryOpener::openDirectory(s->runtimeDir + "/mods", true);
        }
    });

    // Logs tab actions
    connect(refreshLogBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) refreshDiskLogs(*s);
    });
    connect(copyAllLogBtn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_diskLogView->toPlainText());
    });
    connect(openLogsDirBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* s = m_state->serverRepository().findById(m_selectedServerId)) {
            DirectoryOpener::openDirectory(s->runtimeDir + "/logs", true);
        }
    });

    // Reactive backend signals
    connect(m_state, &AppState::serversChanged, this, &LocalServersPage::rebuildView);
    connect(&m_state->serverInstaller(), &ServerInstallerService::installProgress,
            this, [this](const ServerInstallProgress& p) {
        if (p.serverId == m_selectedServerId) {
            m_installBarWrap->setVisible(true);
            m_installBar->setValue(p.percent);
            m_installLbl->setText(p.phaseText);
        }
    });
    connect(&m_state->serverInstaller(), &ServerInstallerService::installFinished,
            this, [this](const ServerInstallResult& res) {
        rebuildView();
        if (res.serverId == m_selectedServerId) {
            m_installBarWrap->setVisible(false);
            refreshSelectedServerDetail();
        }
    });
    connect(&m_state->serverProcessManager(), &ServerProcessManager::consoleLineAdded,
            this, [this](const QString& sid, const ServerConsoleLine& line) {
        if (sid == m_selectedServerId) appendConsoleEntryToView(line);
    });
    connect(&m_state->serverProcessManager(), &ServerProcessManager::serverStateChanged,
            this, [this](const QString& sid, DedicatedServerState, const QString&) {
        rebuildView();
        if (sid == m_selectedServerId) refreshSelectedServerDetail();
    });

    // Monitoring controls & reactive live updates (zero unnecessary work when hidden!)
    connect(m_monRangeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        const auto rng = static_cast<MetricsHistoryRange>(m_monRangeCombo->itemData(idx).toInt());
        for (auto* g : {m_monCpuGraph, m_monRamGraph, m_monTpsGraph, m_monMsptGraph}) {
            if (g) g->setHistoryRange(rng);
        }
    });
    connect(m_monSampleTpsBtn, &QPushButton::clicked, this, [this]() {
        if (m_selectedServerId.isEmpty()) return;
        QString err;
        if (!m_state->serverProcessManager().requestTpsSample(m_selectedServerId, &err)) {
            QMessageBox::information(this, "TPS / MSPT Check", err);
        }
    });
    connect(&m_state->serverMetricsService(), &ServerMetricsService::serverMetricsUpdated,
            this, [this](const QString& sid, const ServerMetricsSnapshot&) {
        if (!isVisible() || m_state->isUiSuspendedForTray()) return;
        if (sid == m_selectedServerId) {
            if (const auto* s = m_state->serverRepository().findById(sid)) {
                refreshMonitoringPanel(*s);
            }
        }
    });

    rebuildView();
}

void LocalServersPage::selectServer(const QString& serverId) {
    m_selectedServerId = serverId;
    rebuildView();
}

void LocalServersPage::selectDetailTab(int tabIndex) {
    if (m_tabs && tabIndex >= 0 && tabIndex < m_tabs->count()) {
        m_tabs->setCurrentIndex(tabIndex);
    }
}

void LocalServersPage::openServerManager(const QString& serverId, int initialTab) {
    selectServer(serverId);
    selectDetailTab(initialTab);
}

void LocalServersPage::rebuildView() {
    const auto& servers = m_state->dedicatedServers();
    m_stopAllBtn->setEnabled(m_state->runningServerCount() > 0);

    if (servers.isEmpty()) {
        m_selectedServerId.clear();
        m_serverList->clear();
        m_emptyStateWidget->setVisible(true);
        m_detailContainer->setVisible(false);
        return;
    }

    if (m_selectedServerId.isEmpty() || !m_state->serverRepository().findById(m_selectedServerId)) {
        m_selectedServerId = servers.first().id;
    }

    m_emptyStateWidget->setVisible(false);
    m_detailContainer->setVisible(true);

    m_serverList->blockSignals(true);
    m_serverList->clear();
    int selRow = 0;
    for (int i = 0; i < servers.size(); ++i) {
        const auto& s = servers[i];
        const auto st = m_state->serverProcessManager().serverState(s.id);
        const QString sub = QString("%1 %2 • %3 • :%4")
                                .arg(loaderName(s.loader), s.mcVersion,
                                     dedicatedServerStateName(st)).arg(s.port);
        auto* item = new QListWidgetItem(s.name + "\n" + sub, m_serverList);
        item->setData(Qt::UserRole, s.id);
        item->setSizeHint(QSize(196, 48));
        if (s.id == m_selectedServerId) selRow = i;
    }
    m_serverList->setCurrentRow(selRow);
    m_serverList->blockSignals(false);

    refreshSelectedServerDetail();
}

void LocalServersPage::refreshSelectedServerDetail() {
    const auto* s = m_state->serverRepository().findById(m_selectedServerId);
    if (!s) return;

    const auto st = m_state->serverProcessManager().serverState(s->id);
    const bool locked = m_state->serverProcessManager().isServerLocked(s->id);
    const bool installed = (s->installState == ServerInstallState::Installed);
    const bool isInstalling = (st == DedicatedServerState::Installing);
    const bool isRunningOrStarting = (st == DedicatedServerState::Starting || st == DedicatedServerState::Running);

    m_srvTitleLbl->setText(s->name);
    static_cast<Badge*>(m_srvStatusBadge)->setBadge(dedicatedServerStateName(st), toneForServerState(st));
    m_srvAddrLbl->setText(s->displayConnectAddress());

    QString meta = QString("Minecraft %1 • %2%3 • RAM %4–%5 MiB")
                       .arg(s->mcVersion, loaderName(s->loader),
                            s->loaderVersion.isEmpty() ? QString() : (" " + s->loaderVersion))
                       .arg(s->minRamMb).arg(s->maxRamMb);
    if (!s->lastLaunchedAt.isEmpty()) meta += " • Last launched: " + s->lastLaunchedAt.left(19).replace('T', ' ');
    m_srvMetaLbl->setText(meta);

    m_installBtn->setVisible(!installed && !isInstalling);
    m_installBtn->setText(st == DedicatedServerState::Failed ? "Retry Install" : "Install Server");
    m_startBtn->setVisible(installed && !isRunningOrStarting && st != DedicatedServerState::Stopping);
    m_connectBtn->setVisible(st == DedicatedServerState::Running);
    m_stopBtn->setVisible(isRunningOrStarting);
    m_restartBtn->setVisible(isRunningOrStarting);
    m_forceStopBtn->setVisible(isRunningOrStarting || st == DedicatedServerState::Stopping);
    m_installBarWrap->setVisible(isInstalling);

    m_dupBtn->setEnabled(!locked);
    m_deleteBtn->setEnabled(!locked);
    m_cfgRunningNotice->setVisible(locked);
    m_saveJavaBtn->setEnabled(!locked);

    // EULA, startup diagnostics, or error banner (§14, §16)
    const bool eulaOk = s->eulaAccepted && ServerConfigService::isEulaAcceptedOnDisk(s->runtimeDir);
    const QString lastErr = m_state->serverProcessManager().lastErrorForServer(s->id);
    m_bannerDiagActionBtn->setVisible(false);
    m_bannerDiagTab = -1;
    m_bannerDiagAction.clear();

    if (st == DedicatedServerState::Failed || !lastErr.isEmpty()) {
        const auto srvMods = ServerConfigService::scanServerMods(*s);
        const auto diag = ServerCompatibilityService::analyzeStartupFailure(
            *s, m_state->serverProcessManager().consoleLines(s->id), srvMods);
        m_bannerWrap->setVisible(true);
        if (diag.detected) {
            m_bannerLbl->setText(QString("Startup Diagnosis — %1: %2").arg(diag.title, diag.explanation));
            if (!diag.suggestedActionLabel.isEmpty()) {
                m_bannerDiagAction = diag.suggestedActionLabel;
                m_bannerDiagTab = diag.suggestedTabIndex;
                m_bannerDiagActionBtn->setText(diag.suggestedActionLabel);
                m_bannerDiagActionBtn->setVisible(true);
            }
        } else {
            m_bannerLbl->setText("Error: " + lastErr);
        }
        m_bannerEulaBtn->setVisible(!eulaOk);
    } else if (!eulaOk) {
        m_bannerWrap->setVisible(true);
        m_bannerLbl->setText(QString("Minecraft EULA has not been accepted yet (%1). Accept it before starting this server.")
                                 .arg(QString::fromLatin1(ServerConfigService::kMinecraftEulaUrl)));
        m_bannerEulaBtn->setVisible(true);
    } else {
        m_bannerWrap->setVisible(false);
    }

    m_consoleInput->setEnabled(st == DedicatedServerState::Running || st == DedicatedServerState::Starting);
    m_consoleSendBtn->setEnabled(m_consoleInput->isEnabled());

    refreshConsoleForSelected();
    loadPropertiesIntoForm(*s);
    loadJavaIntoForm(*s);
    refreshWorldsTable(*s);
    refreshModsTable(*s);
    refreshDiskLogs(*s);
    refreshMonitoringPanel(*s);
}

void LocalServersPage::refreshConsoleForSelected() {
    m_consoleOut->clear();
    const auto& lines = m_state->serverProcessManager().consoleLines(m_selectedServerId);
    for (const auto& l : lines) {
        appendConsoleEntryToView(l);
    }
}

void LocalServersPage::appendConsoleEntryToView(const ServerConsoleLine& line) {
    QTextCursor cur(m_consoleOut->document());
    cur.movePosition(QTextCursor::End);
    QTextCharFormat fmt;
    if (line.severity == LogSeverity::Error) fmt.setForeground(QColor("#F87171"));
    else if (line.severity == LogSeverity::Warning) fmt.setForeground(QColor("#FBBF24"));
    cur.insertText(QString("[%1] %2\n").arg(line.timestamp, line.text), fmt);
    if (m_autoScrollChk->isChecked()) {
        m_consoleOut->verticalScrollBar()->setValue(m_consoleOut->verticalScrollBar()->maximum());
    }
}

void LocalServersPage::refreshNetworkInterfacePicker(const DedicatedServerRecord* srv) {
    if (!m_netIfaceCombo || !m_bindCombo) return;
    const auto mode = static_cast<ServerNetworkMode>(m_bindCombo->currentData().toInt());
    m_netIfaceCombo->blockSignals(true);
    m_netIfaceCombo->clear();

    const bool showPicker = (mode == ServerNetworkMode::Lan || mode == ServerNetworkMode::ZeroTier);
    m_netIfaceCombo->setVisible(showPicker);
    m_netRefreshBtn->setVisible(showPicker);
    m_customBindEdit->setVisible(mode == ServerNetworkMode::Manual);

    if (mode == ServerNetworkMode::Lan) {
        const auto all = ZeroTierService::enumerateLocalInterfaces();
        int matchIdx = 0;
        for (const auto& i : all) {
            if (i.isLoopback || i.isZeroTier || i.isIpv6) continue;
            if (i.interfaceName.startsWith("docker") || i.interfaceName.startsWith("virbr")) continue;
            m_netIfaceCombo->addItem(QString("%1 — %2").arg(i.interfaceName, i.ipAddress),
                                     QVariantList{i.ipAddress, i.interfaceName, QString()});
            if (srv && srv->bindAddress == i.ipAddress) matchIdx = m_netIfaceCombo->count() - 1;
        }
        m_netIfaceCombo->addItem("All Local Interfaces — 0.0.0.0 (Explicit Wide LAN)",
                                 QVariantList{QStringLiteral("0.0.0.0"), QString(), QString()});
        if (srv && srv->bindAddress == QStringLiteral("0.0.0.0")) matchIdx = m_netIfaceCombo->count() - 1;
        if (m_netIfaceCombo->count() > 0) m_netIfaceCombo->setCurrentIndex(matchIdx);
    } else if (mode == ServerNetworkMode::ZeroTier) {
        const auto ztStatus = m_state->zeroTierService().inspectSystemStatus(true);
        int matchIdx = -1;
        for (const auto& net : ztStatus.networks) {
            for (const QString& ip : net.assignedIpv4) {
                const QString lbl = QString("%1%2 — %3 (%4)")
                                        .arg(net.name.isEmpty() ? net.interfaceName : net.name,
                                             net.networkId.isEmpty() ? QString() : (" [" + net.networkId + "]"),
                                             ip, zeroTierNetworkAuthStateName(net.authState));
                m_netIfaceCombo->addItem(lbl, QVariantList{ip, net.interfaceName, net.networkId});
                if (srv && srv->bindAddress == ip) matchIdx = m_netIfaceCombo->count() - 1;
            }
            for (const QString& ip : net.assignedIpv6) {
                const QString lbl = QString("%1 [IPv6] — %2 (%3)")
                                        .arg(net.name.isEmpty() ? net.interfaceName : net.name,
                                             ip, zeroTierNetworkAuthStateName(net.authState));
                m_netIfaceCombo->addItem(lbl, QVariantList{ip, net.interfaceName, net.networkId});
                if (srv && srv->bindAddress == ip) matchIdx = m_netIfaceCombo->count() - 1;
            }
        }
        if (m_netIfaceCombo->count() == 0) {
            m_netIfaceCombo->addItem("No active ZeroTier managed IP detected — check Settings → Network & ZeroTier",
                                     QVariantList{QString(), QString(), QString()});
        } else {
            m_netIfaceCombo->setCurrentIndex(matchIdx >= 0 ? matchIdx : 0);
        }
    }
    m_netIfaceCombo->blockSignals(false);
}

void LocalServersPage::updateNetworkBindingPreview() {
    if (!m_netEffectiveLbl || !m_bindCombo) return;
    DedicatedServerRecord probe;
    probe.networkMode = static_cast<ServerNetworkMode>(m_bindCombo->currentData().toInt());
    probe.port = m_portSpin ? m_portSpin->value() : 25565;
    if (probe.networkMode == ServerNetworkMode::Localhost) {
        probe.bindAddress = QStringLiteral("127.0.0.1");
    } else if (probe.networkMode == ServerNetworkMode::Lan || probe.networkMode == ServerNetworkMode::ZeroTier) {
        const QVariantList vals = m_netIfaceCombo->currentData().toList();
        probe.bindAddress = vals.size() >= 1 ? vals[0].toString() : QString();
        probe.zeroTierInterface = vals.size() >= 2 ? vals[1].toString() : QString();
        probe.zeroTierNetworkId = vals.size() >= 3 ? vals[2].toString() : QString();
    } else {
        probe.bindAddress = m_customBindEdit->text().trimmed();
    }
    const auto liveIfaces = ZeroTierService::enumerateLocalInterfaces();
    const auto val = ZeroTierService::validateServerNetworkBinding(probe, liveIfaces, false);
    if (!val.valid) {
        m_netEffectiveLbl->setStyleSheet("color: #F59E0B; font-size: 11px; font-weight: 600;");
        m_netEffectiveLbl->setText(val.errorMessage);
    } else {
        m_netEffectiveLbl->setStyleSheet("font-size: 11px;");
        QString txt = QString("Listen: %1  •  Players Connect To: %2")
                          .arg(ZeroTierService::formatHostPort(val.effectiveBindIp, probe.port),
                               ZeroTierService::formatHostPort(val.effectiveConnectHost, probe.port));
        if (!val.warningMessage.isEmpty()) txt += "\nNote: " + val.warningMessage;
        m_netEffectiveLbl->setText(txt);
    }
}

void LocalServersPage::loadPropertiesIntoForm(const DedicatedServerRecord& srv) {
    ServerPropertiesDocument doc;
    ServerConfigService::loadPropertiesFile(srv.runtimeDir, &doc);
    const auto c = doc.toConfig();
    m_motdEdit->setText(c.motd);
    m_portSpin->setValue(doc.hasKey("server-port") ? c.serverPort : srv.port);

    m_bindCombo->blockSignals(true);
    const int modeIdx = m_bindCombo->findData(static_cast<int>(srv.networkMode));
    m_bindCombo->setCurrentIndex(modeIdx >= 0 ? modeIdx : 0);
    m_bindCombo->blockSignals(false);
    const QString ip = doc.hasKey("server-ip") ? c.serverIp : srv.bindAddress;
    m_customBindEdit->setText(ip);
    refreshNetworkInterfacePicker(&srv);
    updateNetworkBindingPreview();

    m_maxPlayersSpin->setValue(c.maxPlayers);
    m_diffCombo->setCurrentText(c.difficulty);
    m_gmCombo->setCurrentText(c.gameMode);
    m_hardcoreChk->setChecked(c.hardcore);
    m_pvpChk->setChecked(c.pvp);
    m_spawnProtSpin->setValue(c.spawnProtection);
    m_viewDistSpin->setValue(c.viewDistance);
    m_simDistSpin->setValue(c.simulationDistance);
    m_whitelistChk->setChecked(c.whiteList);
    m_onlineModeChk->setChecked(c.onlineMode);
    m_offlineWarnLbl->setVisible(!c.onlineMode);
    if (m_skinSyncChk) {
        m_skinSyncChk->setChecked(srv.skinSyncEnabled);
        const auto ss = m_state->serverProcessManager().skinSyncStatus(srv.id);
        if (m_copySkinExtraListBtn) m_copySkinExtraListBtn->setEnabled(srv.skinSyncEnabled);
        if (m_skinSyncInfoLbl) {
            if (srv.skinSyncEnabled && ss.running) {
                m_skinSyncInfoLbl->setText(
                    QString("Active at %1 (%2 synchronized skin%3). Modded clients with CustomSkinLoader display all synchronized skins; unmodified Vanilla clients cannot display unsigned offline skins.")
                        .arg(ss.rootUrl).arg(ss.skinCount).arg(ss.skinCount == 1 ? "" : "s"));
            } else if (srv.skinSyncEnabled) {
                m_skinSyncInfoLbl->setText(
                    QString("Enabled — will listen at %1 when server starts. Modded clients with CustomSkinLoader display synchronized skins; unmodified Vanilla clients cannot display unsigned offline skins.")
                        .arg(srv.displaySkinSyncRootUrl()));
            } else {
                m_skinSyncInfoLbl->setText(
                    "Disabled. Enable to host a private CustomSkinAPI endpoint alongside this server (works over Localhost, LAN & ZeroTier, even when the launcher GUI is closed).");
            }
        }
    }
    m_levelNameEdit->setText(c.levelName);
    m_levelSeedEdit->setText(c.levelSeed);
    m_levelTypeEdit->setText(c.levelType);
    m_allowFlightChk->setChecked(c.allowFlight);
}

void LocalServersPage::savePropertiesFromForm() {
    const auto* s = m_state->serverRepository().findById(m_selectedServerId);
    if (!s) return;

    DedicatedServerRecord upd = *s;
    upd.networkMode = static_cast<ServerNetworkMode>(m_bindCombo->currentData().toInt());
    upd.port = m_portSpin->value();
    upd.zeroTierInterface.clear();
    upd.zeroTierNetworkId.clear();

    if (upd.networkMode == ServerNetworkMode::Localhost) {
        upd.bindAddress = QStringLiteral("127.0.0.1");
    } else if (upd.networkMode == ServerNetworkMode::Lan || upd.networkMode == ServerNetworkMode::ZeroTier) {
        const QVariantList vals = m_netIfaceCombo->currentData().toList();
        upd.bindAddress = vals.size() >= 1 ? vals[0].toString() : QString();
        upd.zeroTierInterface = vals.size() >= 2 ? vals[1].toString() : QString();
        upd.zeroTierNetworkId = vals.size() >= 3 ? vals[2].toString() : QString();
    } else {
        upd.bindAddress = m_customBindEdit->text().trimmed();
    }

    const auto liveIfaces = ZeroTierService::enumerateLocalInterfaces();
    const auto val = ZeroTierService::validateServerNetworkBinding(upd, liveIfaces, false);
    if (!val.valid) {
        QMessageBox::warning(this, "Invalid Server Network Configuration", val.errorMessage);
        return;
    }

    const bool running = m_state->serverProcessManager().isServerRunningOrBusy(s->id);
    if (m_skinSyncChk) upd.skinSyncEnabled = m_skinSyncChk->isChecked();
    const bool bindChanged = (upd.bindAddress != s->bindAddress || upd.port != s->port
                              || upd.networkMode != s->networkMode
                              || upd.skinSyncEnabled != s->skinSyncEnabled);
    bool shouldRestartNow = false;
    if (running && bindChanged) {
        const auto ans = QMessageBox::question(
            this, "Restart Server to Apply Network Binding?",
            QString("Changing the server network binding (%1 → %2) requires restarting '%3'.\n\n"
                    "Save and restart the server now?")
                .arg(s->displayConnectAddress(), upd.displayConnectAddress(), s->name),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (ans == QMessageBox::Cancel) return;
        shouldRestartNow = (ans == QMessageBox::Yes);
    }

    ServerPropertiesDocument doc;
    ServerConfigService::loadPropertiesFile(s->runtimeDir, &doc);
    ServerPropertiesConfig c = doc.toConfig();
    c.motd = m_motdEdit->text().trimmed();
    c.serverPort = upd.port;
    c.serverIp = val.effectiveBindIp;
    c.maxPlayers = m_maxPlayersSpin->value();
    c.difficulty = m_diffCombo->currentText();
    c.gameMode = m_gmCombo->currentText();
    c.hardcore = m_hardcoreChk->isChecked();
    c.pvp = m_pvpChk->isChecked();
    c.spawnProtection = m_spawnProtSpin->value();
    c.viewDistance = m_viewDistSpin->value();
    c.simulationDistance = m_simDistSpin->value();
    c.whiteList = m_whitelistChk->isChecked();
    c.onlineMode = m_onlineModeChk->isChecked();
    c.levelName = m_levelNameEdit->text().trimmed().isEmpty() ? QStringLiteral("world") : m_levelNameEdit->text().trimmed();
    c.levelSeed = m_levelSeedEdit->text().trimmed();
    c.levelType = m_levelTypeEdit->text().trimmed();
    c.allowFlight = m_allowFlightChk->isChecked();
    doc.applyConfig(c);

    QString err;
    if (!ServerConfigService::savePropertiesFile(s->runtimeDir, doc, &err)) {
        QMessageBox::warning(this, "Save Failed", err);
        return;
    }

    upd.bindAddress = val.effectiveBindIp;
    upd.worldName = c.levelName;
    m_state->serverRepository().updateServer(upd);

    if (shouldRestartNow) {
        QString rErr;
        if (!m_state->serverProcessManager().restartServer(s->id, &rErr)) {
            QMessageBox::warning(this, "Restart Failed", rErr);
        }
    } else {
        QMessageBox::information(this, "Configuration Saved",
                                 running ? "Saved server.properties (comments & unknown properties preserved).\nRestart the server to apply changes."
                                         : "Saved server.properties cleanly (comments & unknown properties preserved).");
    }
}

void LocalServersPage::loadJavaIntoForm(const DedicatedServerRecord& srv) {
    m_javaCombo->blockSignals(true);
    m_javaCombo->clear();
    m_javaCombo->addItem("Automatic (Select compatible installed Java)", "__auto__");
    for (const auto& rt : m_state->javaRuntimes()) {
        if (!rt.verified) continue;
        m_javaCombo->addItem(QString("Java %1 (%2) — %3").arg(rt.majorVersion).arg(rt.version, rt.path), rt.path);
    }
    m_javaCombo->addItem("Manual Java Path...", "__manual__");

    if (srv.javaOverrideMode == JavaOverrideMode::ManualPath && !srv.javaPath.isEmpty()) {
        const int idx = m_javaCombo->findData(srv.javaPath);
        if (idx >= 0) {
            m_javaCombo->setCurrentIndex(idx);
            m_manualJavaEdit->setEnabled(false);
            m_browseJavaBtn->setEnabled(false);
        } else {
            m_javaCombo->setCurrentIndex(m_javaCombo->count() - 1);
            m_manualJavaEdit->setText(srv.javaPath);
            m_manualJavaEdit->setEnabled(true);
            m_browseJavaBtn->setEnabled(true);
        }
    } else {
        m_javaCombo->setCurrentIndex(0);
        m_manualJavaEdit->setEnabled(false);
        m_browseJavaBtn->setEnabled(false);
    }
    m_javaCombo->blockSignals(false);

    m_minRamSpin->setValue(srv.minRamMb);
    m_maxRamSpin->setValue(srv.maxRamMb);
    m_jvmArgsEdit->setText(srv.jvmArgs);
}

void LocalServersPage::saveJavaFromForm() {
    const auto* s = m_state->serverRepository().findById(m_selectedServerId);
    if (!s) return;
    DedicatedServerRecord upd = *s;
    const QString choice = m_javaCombo->currentData().toString();
    if (choice == "__auto__") {
        upd.javaOverrideMode = JavaOverrideMode::AutoForProfile;
        upd.javaPath.clear();
    } else if (choice == "__manual__") {
        upd.javaOverrideMode = JavaOverrideMode::ManualPath;
        upd.javaPath = m_manualJavaEdit->text().trimmed();
    } else {
        upd.javaOverrideMode = JavaOverrideMode::ManualPath;
        upd.javaPath = choice;
    }
    upd.minRamMb = m_minRamSpin->value();
    upd.maxRamMb = m_maxRamSpin->value();
    upd.jvmArgs = m_jvmArgsEdit->text().trimmed();
    m_state->serverRepository().updateServer(upd);
    QMessageBox::information(this, "Java & Memory Saved", "Updated server Java and memory settings.");
}

void LocalServersPage::refreshWorldsTable(const DedicatedServerRecord& srv) {
    const auto worlds = ServerConfigService::listServerWorlds(srv.runtimeDir, srv.mcVersion);
    m_worldsTable->setRowCount(worlds.size());
    for (int i = 0; i < worlds.size(); ++i) {
        const auto& w = worlds[i];
        QStringList dims;
        if (w.hasOverworld) dims << "Overworld";
        if (w.hasNether) dims << "Nether";
        if (w.hasEnd) dims << "End";
        if (!w.customDimensions.isEmpty()) dims << w.customDimensions;
        m_worldsTable->setItem(i, 0, new QTableWidgetItem(w.levelName));
        m_worldsTable->setItem(i, 1, new QTableWidgetItem(w.levelName == srv.worldName ? "Active" : ""));
        m_worldsTable->setItem(i, 2, new QTableWidgetItem(w.mcVersionName.isEmpty() ? "Unknown" : w.mcVersionName));
        m_worldsTable->setItem(i, 3, new QTableWidgetItem(dims.join(", ")));
        m_worldsTable->setItem(i, 4, new QTableWidgetItem(QString("%1 MB").arg(w.totalSizeBytes / (1024.0 * 1024.0), 0, 'f', 2)));
    }
    const bool locked = m_state->serverProcessManager().isServerLocked(srv.id);
    m_worldSetActiveBtn->setEnabled(!locked);
    m_worldNewBtn->setEnabled(!locked);
    m_worldImportBtn->setEnabled(!locked);
    m_worldDeleteBtn->setEnabled(!locked);
}

void LocalServersPage::refreshModsTable(const DedicatedServerRecord& srv) {
    const bool isVanilla = (srv.loader == LoaderType::Vanilla);
    const bool locked = m_state->serverProcessManager().isServerLocked(srv.id);
    m_modsNoticeLbl->setText(
        isVanilla
            ? "This is a Vanilla dedicated server — mods require a Fabric, Forge, or NeoForge server."
            : QString("Independent server mods folder for %1 %2 (%3/mods). Client profile mods are never modified.")
                  .arg(loaderName(srv.loader), srv.mcVersion, srv.runtimeDir));

    m_modAnalyzeBtn->setEnabled(!isVanilla);
    m_modClientCompatBtn->setEnabled(!m_state->targets().isEmpty());
    m_modAddLocalBtn->setEnabled(!isVanilla && !locked);
    m_modInstallOnlineBtn->setEnabled(!isVanilla && !locked);
    m_modToggleBtn->setEnabled(!isVanilla && !locked);
    m_modRemoveBtn->setEnabled(!isVanilla && !locked);

    const auto mods = ServerConfigService::scanServerMods(srv);
    m_modsTable->setRowCount(mods.size());
    for (int i = 0; i < mods.size(); ++i) {
        const auto& m = mods[i];
        auto* nameItem = new QTableWidgetItem(m.displayName.isEmpty() ? m.fileName : m.displayName);
        nameItem->setData(Qt::UserRole, m.relativePath);
        m_modsTable->setItem(i, 0, nameItem);
        m_modsTable->setItem(i, 1, new QTableWidgetItem(m.modId));
        m_modsTable->setItem(i, 2, new QTableWidgetItem(m.version));
        m_modsTable->setItem(i, 3, new QTableWidgetItem(m.enabled ? "Enabled" : "Disabled"));
        m_modsTable->setItem(i, 4, new QTableWidgetItem(m.compatSummary.isEmpty() ? localCompatStatusName(m.compatStatus) : m.compatSummary));
    }

    ProfileContentSnapshot snap;
    snap.loaded = true;
    snap.mods = mods;
    const auto miss = MissingDependencyService::analyzeProfileMissingDependencies(
        ServerConfigService::makeSyntheticServerProfile(srv), snap);
    const int missCnt = miss.missingCount() + miss.disabledCount();
    m_modInstallDepsBtn->setEnabled(!isVanilla && !locked && missCnt > 0);
    m_modInstallDepsBtn->setText(missCnt > 0
                                     ? QString("Missing Deps (%1)").arg(missCnt)
                                     : QStringLiteral("Missing Deps (None)"));
}

void LocalServersPage::refreshDiskLogs(const DedicatedServerRecord& srv) {
    const QString logPath = m_state->serverProcessManager().consoleLogFilePath(srv.id);
    m_diskLogPathLbl->setText("Log file: " + logPath);
    QFile f(logPath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        m_diskLogView->setPlainText("No server log file written yet. Start the server to generate logs.");
        return;
    }
    // Bound disk log preview to the last 256 KiB so massive logs never spike RAM (§16)
    const qint64 maxBytes = 256 * 1024;
    if (f.size() > maxBytes) f.seek(f.size() - maxBytes);
    m_diskLogView->setPlainText(QString::fromUtf8(f.readAll()));
    m_diskLogView->verticalScrollBar()->setValue(m_diskLogView->verticalScrollBar()->maximum());
}

void LocalServersPage::refreshMonitoringPanel(const DedicatedServerRecord& srv) {
    if (!m_monCpuGraph) return;
    for (auto* g : {m_monCpuGraph, m_monRamGraph, m_monTpsGraph, m_monMsptGraph}) {
        if (g) g->setServerId(srv.id);
    }

    const auto snap = m_state->serverMetricsService().snapshotForServer(srv.id);
    const auto st = m_state->serverProcessManager().serverState(srv.id);
    const bool running = (st == DedicatedServerState::Running);
    const bool active = (st == DedicatedServerState::Starting || running || st == DedicatedServerState::Stopping);

    m_monSampleTpsBtn->setEnabled(running);

    QString stateTxt = dedicatedServerStateName(st);
    if (active && snap.pid > 0) {
        stateTxt += QString(" • PID %1").arg(snap.pid);
        stateTxt += snap.hostedInBackground ? " (Background)" : " (In-App)";
    } else if (snap.pidReuseDetected) {
        stateTxt += " • Process identity lost";
    }
    m_monStateCardLbl->setText(stateTxt);

    if (snap.hasPlayerCount) {
        QString plTxt = QString("%1 / %2 online").arg(snap.playerCount).arg(qMax(1, snap.maxPlayers));
        if (!snap.onlinePlayers.isEmpty()) plTxt += QString(" (%1)").arg(snap.onlinePlayers.join(", "));
        m_monPlayersCardLbl->setText(plTxt);
    } else {
        m_monPlayersCardLbl->setText(active ? QString("0 / %1 (starting)").arg(qMax(1, snap.maxPlayers)) : "Offline");
    }

    if (snap.hasCpuMetrics) {
        m_monCpuCardLbl->setText(QString("%1% host • %2% core")
                                     .arg(snap.hostCpuPercent, 0, 'f', 1)
                                     .arg(snap.processCpuCorePercent, 0, 'f', 1));
    } else {
        m_monCpuCardLbl->setText(active ? "Sampling..." : "0.0% (Stopped)");
    }

    if (snap.hasRssMetrics) {
        QString ramTxt = QString("%1 MiB RSS • -Xmx %2 MiB")
                             .arg(snap.rssMb, 0, 'f', 0)
                             .arg(snap.configuredMaxHeapMb > 0 ? snap.configuredMaxHeapMb : srv.maxRamMb);
        if (snap.hasJvmHeap) {
            ramTxt += QString(" (Heap %1 MiB)").arg(snap.jvmHeapUsedMb, 0, 'f', 0);
        }
        m_monRamCardLbl->setText(ramTxt);
        m_monRamCardLbl->setToolTip(snap.jvmHeapUnavailableReason);
    } else {
        m_monRamCardLbl->setText(QString("0 MiB RSS • -Xmx %1 MiB").arg(srv.maxRamMb));
        m_monRamCardLbl->setToolTip(snap.jvmHeapUnavailableReason);
    }

    if (active) {
        QString upTxt = ServerMetricsService::formatUptime(snap.uptimeSeconds);
        if (snap.threadCount > 0) upTxt += QString(" • %1 thr").arg(snap.threadCount);
        if (snap.diskFreeMb >= 0) upTxt += QString(" • %1 GiB free").arg(snap.diskFreeMb / 1024.0, 0, 'f', 1);
        m_monUptimeCardLbl->setText(upTxt);
    } else {
        m_monUptimeCardLbl->setText("0s (Stopped)");
    }

    if (snap.hasTps || snap.hasMspt) {
        QString tpsTxt;
        if (snap.hasTps) tpsTxt += QString("%1 TPS").arg(snap.tps, 0, 'f', 1);
        if (snap.hasMspt) {
            if (!tpsTxt.isEmpty()) tpsTxt += " • ";
            tpsTxt += QString("%1 ms/tick").arg(snap.mspt, 0, 'f', 1);
        }
        m_monTpsCardLbl->setText(tpsTxt);
        m_monTpsCardLbl->setToolTip(QString("Measured via %1").arg(snap.tpsSource));
    } else {
        m_monTpsCardLbl->setText("Unavailable");
        m_monTpsCardLbl->setToolTip(snap.tpsUnavailableReason);
    }

    if (!snap.warnings.isEmpty()) {
        QStringList lines;
        for (const auto& w : snap.warnings) {
            lines << QString("• %1: %2").arg(w.title, w.detail);
        }
        m_monWarnLbl->setText(lines.join("\n"));
        m_monWarnBanner->setVisible(true);
    } else {
        m_monWarnBanner->setVisible(false);
    }

    QString meta = QString("Minecraft %1 • %2%3 • -Xmx %4 MiB")
                       .arg(srv.mcVersion, loaderName(srv.loader),
                            srv.loaderVersion.isEmpty() ? QString() : (" " + srv.loaderVersion))
                       .arg(srv.maxRamMb);
    if (active) {
        if (snap.hasPlayerCount) meta += QString(" • %1/%2 players").arg(snap.playerCount).arg(qMax(1, snap.maxPlayers));
        if (snap.hasCpuMetrics) meta += QString(" • CPU %1%").arg(snap.hostCpuPercent, 0, 'f', 1);
        if (snap.hasRssMetrics) meta += QString(" • RSS %1 MiB").arg(snap.rssMb, 0, 'f', 0);
        meta += " • Up " + ServerMetricsService::formatUptime(snap.uptimeSeconds);
    } else if (!srv.lastLaunchedAt.isEmpty()) {
        meta += " • Last launched: " + srv.lastLaunchedAt.left(19).replace('T', ' ');
    }
    m_srvMetaLbl->setText(meta);
}

bool LocalServersPage::ensureEulaAcceptedInteractively(const QString& serverId) {
    const auto* s = m_state->serverRepository().findById(serverId);
    if (!s) return false;
    if (s->eulaAccepted && ServerConfigService::isEulaAcceptedOnDisk(s->runtimeDir)) return true;

    QMessageBox mb(this);
    mb.setWindowTitle("Minecraft EULA Acceptance Required");
    mb.setIcon(QMessageBox::Information);
    mb.setTextFormat(Qt::RichText);
    mb.setText(QString("Before starting <b>%1</b>, you must accept Mojang's official Minecraft End User License Agreement:<br><br>"
                       "<a style=\"color:#10B981; text-decoration:underline; font-weight:600;\" href=\"%2\">%2</a><br><br>"
                       "Do you explicitly accept the official Minecraft EULA?")
                   .arg(s->name.toHtmlEscaped(), QString::fromLatin1(ServerConfigService::kMinecraftEulaUrl)));
    auto* accBtn = mb.addButton("I Accept the Minecraft EULA", QMessageBox::AcceptRole);
    mb.addButton("Decline", QMessageBox::RejectRole);
    mb.exec();
    if (mb.clickedButton() != accBtn) {
        ServerConfigService::writeEulaFile(s->runtimeDir, false);
        return false;
    }
    if (!ServerConfigService::writeEulaFile(s->runtimeDir, true)) {
        QMessageBox::warning(this, "EULA Error", "Could not write eula.txt into server directory.");
        return false;
    }
    m_state->serverRepository().markEulaAccepted(serverId, true);
    return true;
}

void LocalServersPage::startSelectedServer() {
    if (m_selectedServerId.isEmpty()) return;
    if (!ensureEulaAcceptedInteractively(m_selectedServerId)) return;
    QString err;
    if (!m_state->serverProcessManager().startServer(m_selectedServerId, &err)) {
        QMessageBox::warning(this, "Cannot Start Dedicated Server", err);
    }
}

void LocalServersPage::stopSelectedServer() {
    if (m_selectedServerId.isEmpty()) return;
    QString err;
    if (!m_state->serverProcessManager().stopServer(m_selectedServerId, &err)) {
        QMessageBox::warning(this, "Cannot Stop Server", err);
    }
}

void LocalServersPage::restartSelectedServer() {
    if (m_selectedServerId.isEmpty()) return;
    QString err;
    if (!m_state->serverProcessManager().restartServer(m_selectedServerId, &err)) {
        QMessageBox::warning(this, "Cannot Restart Server", err);
    }
}

void LocalServersPage::forceStopSelectedServer() {
    if (m_selectedServerId.isEmpty()) return;
    const auto ans = QMessageBox::warning(
        this, "Force Terminate Dedicated Server?",
        "Force stopping kills the server JVM immediately without saving chunks and can corrupt world data.\n\n"
        "Use normal 'Stop' whenever possible. Force terminate ONLY this server process?",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (ans == QMessageBox::Yes) {
        m_state->serverProcessManager().forceKillServer(m_selectedServerId);
    }
}

void LocalServersPage::renameServerInteractive(const QString& serverId) {
    const auto* s = m_state->serverRepository().findById(serverId);
    if (!s) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, "Rename Server",
                                               "New display name (server files stay in place):",
                                               QLineEdit::Normal, s->name, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    QString err;
    if (!m_state->serverRepository().renameServer(serverId, name, &err)) {
        QMessageBox::warning(this, "Rename Failed", err);
    }
}

void LocalServersPage::deleteServerInteractive(const QString& serverId) {
    const auto* s = m_state->serverRepository().findById(serverId);
    if (!s) return;
    if (m_state->serverProcessManager().isServerLocked(serverId)) {
        QMessageBox::warning(this, "Server Is Active",
                             "Cannot delete a server while it is installing, starting, running, or stopping. Stop it first.");
        return;
    }

    QMessageBox mb(this);
    mb.setWindowTitle("Delete Dedicated Server");
    mb.setIcon(QMessageBox::Warning);
    mb.setText(QString("How would you like to delete '%1'?").arg(s->name));
    mb.setInformativeText(QString("Server directory: %1\n\nClient profiles and client worlds are NEVER affected.").arg(s->rootDir));
    auto* metaOnlyBtn = mb.addButton("Remove from Launcher Only (Keep Files)", QMessageBox::AcceptRole);
    auto* deleteAllBtn = mb.addButton("Permanently Delete Server Files", QMessageBox::DestructiveRole);
    auto* cancelBtn = mb.addButton(QMessageBox::Cancel);
    mb.setDefaultButton(cancelBtn);
    mb.exec();

    if (mb.clickedButton() == metaOnlyBtn) {
        m_state->serverRepository().deleteServer(serverId, false);
    } else if (mb.clickedButton() == deleteAllBtn) {
        m_state->serverRepository().deleteServer(serverId, true);
    }
}

void LocalServersPage::showServerContextMenu(const QString& serverId, const QPoint& globalPos) {
    const auto* s = m_state->serverRepository().findById(serverId);
    if (!s) return;
    selectServer(serverId);
    const auto st = m_state->serverProcessManager().serverState(serverId);
    const bool locked = m_state->serverProcessManager().isServerLocked(serverId);

    QMenu menu(this);
    if (st == DedicatedServerState::Stopped || st == DedicatedServerState::Failed) {
        menu.addAction("Start Server", this, &LocalServersPage::startSelectedServer);
    } else if (st == DedicatedServerState::Running || st == DedicatedServerState::Starting) {
        menu.addAction("Stop Server (Graceful)", this, &LocalServersPage::stopSelectedServer);
        menu.addAction("Restart Server", this, &LocalServersPage::restartSelectedServer);
    }
    menu.addAction("Open Console", [this]() { selectDetailTab(0); });
    menu.addAction("Open Server Folder", [this]() { m_openFolderBtn->click(); });
    menu.addSeparator();
    menu.addAction("Rename...", [this, serverId]() { renameServerInteractive(serverId); });
    auto* dupAct = menu.addAction("Duplicate", [this]() { m_dupBtn->click(); });
    dupAct->setEnabled(!locked);
    auto* delAct = menu.addAction("Delete...", [this, serverId]() { deleteServerInteractive(serverId); });
    delAct->setEnabled(!locked);
    menu.exec(globalPos);
}

void LocalServersPage::installModrinthModForServer(const DedicatedServerRecord& srv) {
    if (m_state->isOfflineMode()) {
        QMessageBox::warning(this, "Offline Mode", "Disable Offline Mode in Settings to search and install server mods from Modrinth.");
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QString("Install Server Mod — %1 (%2 %3)").arg(srv.name, loaderName(srv.loader), srv.mcVersion));
    dlg.resize(700, 480);
    auto* lay = new QVBoxLayout(&dlg);
    auto* sRow = new QHBoxLayout();
    auto* searchEd = new QLineEdit(&dlg);
    searchEd->setPlaceholderText("Search Modrinth server-compatible mods (e.g., Lithium, FerriteCore, Waystones)...");
    auto* searchBtn = new QPushButton("Search", &dlg);
    searchBtn->setObjectName("PrimaryBtn");
    sRow->addWidget(searchEd, 1);
    sRow->addWidget(searchBtn);
    lay->addLayout(sRow);

    auto* statusLbl = new QLabel("Client-only mods (server_side=unsupported) are blocked/warned automatically.", &dlg);
    statusLbl->setObjectName("SecondaryText");
    lay->addWidget(statusLbl);

    auto* resList = new QListWidget(&dlg);
    lay->addWidget(resList, 1);

    auto* foot = new QHBoxLayout();
    auto* instBtn = new QPushButton("Install Selected Mod", &dlg);
    instBtn->setObjectName("PrimaryBtn");
    instBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", &dlg);
    foot->addStretch();
    foot->addWidget(instBtn);
    foot->addWidget(closeBtn);
    lay->addLayout(foot);

    QVector<RemoteProjectSummary> lastResults;
    auto doSearch = [&]() {
        const QString q = searchEd->text().trimmed();
        if (q.isEmpty()) return;
        statusLbl->setText("Searching Modrinth...");
        resList->clear();
        instBtn->setEnabled(false);

        ProviderSearchQuery rq;
        rq.queryText = q;
        rq.contentType = ContentType::Mod;
        rq.mcVersion = srv.mcVersion;
        rq.loader = loaderName(srv.loader);
        rq.providers = {ProviderId::Modrinth};
        rq.limit = 15;

        QEventLoop loop;
        UnifiedSearchResult page;
        auto conn = connect(&m_state->contentBrowserManager(), &ContentBrowserManager::unifiedSearchFinished,
                            &loop, [&](const UnifiedSearchResult& p) { page = p; loop.quit(); });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        m_state->contentBrowserManager().search(rq);
        loop.exec();
        disconnect(conn);

        lastResults = page.items;
        for (const auto& item : lastResults) {
            const bool clientOnly = (item.serverSideRaw.compare("unsupported", Qt::CaseInsensitive) == 0);
            const QString tag = clientOnly
                                    ? "[CLIENT-ONLY — NOT FOR SERVER]"
                                    : (item.serverSideRaw.compare("required", Qt::CaseInsensitive) == 0 || item.serverSideRaw.compare("optional", Qt::CaseInsensitive) == 0
                                           ? "[Server Supported]"
                                           : "[Server Support Unknown — Review]");
            auto* li = new QListWidgetItem(QString("%1  %2 — %3").arg(tag, item.name, item.summary), resList);
            li->setData(Qt::UserRole, clientOnly);
        }
        statusLbl->setText(QString("Found %1 result(s) for %2 %3.").arg(lastResults.size()).arg(loaderName(srv.loader), srv.mcVersion));
    };

    connect(searchBtn, &QPushButton::clicked, &dlg, doSearch);
    connect(searchEd, &QLineEdit::returnPressed, &dlg, doSearch);
    connect(resList, &QListWidget::currentRowChanged, &dlg, [&](int r) { instBtn->setEnabled(r >= 0 && r < lastResults.size()); });
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::reject);

    connect(instBtn, &QPushButton::clicked, &dlg, [&]() {
        const int row = resList->currentRow();
        if (row < 0 || row >= lastResults.size()) return;
        const auto& proj = lastResults[row];
        if (proj.serverSideRaw.compare("unsupported", Qt::CaseInsensitive) == 0) {
            QMessageBox::warning(&dlg, "Client-Only Mod Blocked",
                                 QString("'%1' declares server_side=unsupported on Modrinth and should NOT be installed on a dedicated server.").arg(proj.name));
            return;
        }
        statusLbl->setText("Fetching compatible version for " + proj.name + "...");
        QVector<RemoteVersionInfo> vers;
        {
            QEventLoop vl;
            auto c = connect(&m_state->contentBrowserManager(), &ContentBrowserManager::versionsFinished,
                             &vl, [&](ProviderId pid, const QString& id, const QVector<RemoteVersionInfo>& v, bool, bool, const QString&) {
                                 if (pid == ProviderId::Modrinth && id == proj.projectId) { vers = v; vl.quit(); }
                             });
            QTimer::singleShot(15000, &vl, &QEventLoop::quit);
            m_state->contentBrowserManager().fetchVersions(ProviderId::Modrinth, proj.projectId, srv.mcVersion, loaderName(srv.loader).toLower(), true);
            vl.exec();
            disconnect(c);
        }
        const RemoteVersionInfo* chosen = nullptr;
        for (const auto& v : vers) {
            if (v.allowsDirectDownload && v.primaryFile()) { chosen = &v; break; }
        }
        if (!chosen || !chosen->primaryFile()) {
            QMessageBox::warning(&dlg, "No Compatible Release", QString("No compatible %1 %2 release found for %3.").arg(loaderName(srv.loader), srv.mcVersion, proj.name));
            return;
        }
        const auto* f = chosen->primaryFile();
        const QString dest = srv.runtimeDir + "/mods/" + f->fileName;
        DownloadRequest dr;
        dr.label = proj.name;
        dr.url = f->downloadUrl;
        dr.destPath = dest;
        dr.expectedSha1 = f->sha1;
        dr.expectedSha512 = f->sha512;
        dr.expectedSize = f->sizeBytes;

        DownloadManager dm;
        DownloadBatchResult bres;
        {
            QEventLoop dl;
            connect(&dm, &DownloadManager::batchFinished, &dl, [&](const DownloadBatchResult& r) { bres = r; dl.quit(); });
            QTimer::singleShot(45000, &dl, &QEventLoop::quit);
            dm.startBatch({dr}, false);
            dl.exec();
        }
        if (!bres.ok) {
            QMessageBox::warning(&dlg, "Download Failed", bres.errors.join("; "));
            return;
        }
        statusLbl->setText(QString("Installed %1 (%2) into server mods!").arg(proj.name, chosen->versionNumber));
        refreshModsTable(srv);
    });

    dlg.exec();
    refreshModsTable(srv);
}

void LocalServersPage::installMissingDepsForServer(const DedicatedServerRecord& srv) {
    if (m_state->isOfflineMode()) {
        QMessageBox::warning(this, "Offline Mode", "Disable Offline Mode to download missing server dependencies.");
        return;
    }
    const auto mods = ServerConfigService::scanServerMods(srv);
    ProfileContentSnapshot snap;
    snap.loaded = true;
    snap.mods = mods;
    const GameProfile synth = ServerConfigService::makeSyntheticServerProfile(srv);

    MissingDependencyCoordinator coord(&m_state->contentBrowserManager(), &m_state->installedContentService(), this);
    MissingDependencyPlan plan;
    {
        QEventLoop loop;
        connect(&coord, &MissingDependencyCoordinator::resolutionFinished, &loop, [&](const MissingDependencyPlan& p) { plan = p; loop.quit(); });
        QTimer::singleShot(45000, &loop, &QEventLoop::quit);
        coord.startResolution(synth, snap, {}, QString(), {}, {}, {}, ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta, m_state->isOfflineMode());
        loop.exec();
    }

    int enabledCount = 0;
    for (const auto& d : plan.localEnableActions) {
        if (ServerConfigService::setServerModEnabled(srv, d.relativePath, true)) ++enabledCount;
    }

    QVector<DownloadRequest> reqs;
    QStringList names;
    for (const auto& act : plan.solverResult.actions) {
        if (act.kind == PlannedActionKind::InstallRequiredDependency || act.kind == PlannedActionKind::UpdateExisting) {
            if (!act.selectedFile.downloadUrl.isEmpty() && DataPaths::isSafeSingleFileName(act.selectedFile.fileName)) {
                DownloadRequest dr;
                dr.label = act.project.name;
                dr.url = act.selectedFile.downloadUrl;
                dr.destPath = srv.runtimeDir + "/mods/" + act.selectedFile.fileName;
                dr.expectedSha1 = act.selectedFile.sha1;
                dr.expectedSha512 = act.selectedFile.sha512;
                dr.expectedSize = act.selectedFile.sizeBytes;
                reqs.push_back(dr);
                names << QString("• %1 (%2)").arg(act.project.name, act.selectedVersion.versionNumber);
            }
        }
    }

    if (reqs.isEmpty() && enabledCount == 0) {
        QString msg = "No automatically installable missing dependencies were resolved.";
        if (!plan.unresolved.isEmpty()) {
            msg += "\n\nUnresolved:\n";
            for (const auto& u : plan.unresolved) msg += QString("• %1: %2\n").arg(u.depModId, u.reason);
        }
        QMessageBox::information(this, "Missing Server Dependencies", msg);
        refreshModsTable(srv);
        return;
    }

    if (!reqs.isEmpty()) {
        if (QMessageBox::question(this, "Install Missing Server Dependencies?",
                                  QString("Download and install %1 missing required dependency mod(s) into '%2'?\n\n%3")
                                      .arg(reqs.size()).arg(srv.name, names.join("\n"))) != QMessageBox::Yes) {
            refreshModsTable(srv);
            return;
        }
        DownloadManager dm;
        DownloadBatchResult bres;
        {
            QEventLoop dl;
            connect(&dm, &DownloadManager::batchFinished, &dl, [&](const DownloadBatchResult& r) { bres = r; dl.quit(); });
            QTimer::singleShot(60000, &dl, &QEventLoop::quit);
            dm.startBatch(reqs, false);
            dl.exec();
        }
        if (!bres.ok) {
            QMessageBox::warning(this, "Dependency Download Failed", bres.errors.join("; "));
        }
    }
    refreshModsTable(srv);
}

} // namespace hiko
