#include "CreateServerWizard.h"

#include "../core/ContentMetadataParser.h"
#include "../core/ServerConfigService.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QTimer>
#include <QScrollArea>
#include <QVBoxLayout>

namespace hiko {

CreateServerWizard::CreateServerWizard(AppState* state,
                                       int initialSourceIndex,
                                       const QString& presetInstanceOrWorld,
                                       QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Create Dedicated Local Server");
    setMinimumSize(820, 600);
    resize(920, 680);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    m_stepTitle = new QLabel(this);
    m_stepTitle->setObjectName("SectionTitle");
    root->addWidget(m_stepTitle);

    m_stack = new QStackedWidget(this);

    // ================= STEP 1: Creation Mode, Version, Loader & Source =================
    auto* s1Scroll = new QScrollArea(this);
    s1Scroll->setWidgetResizable(true);
    s1Scroll->setFrameShape(QFrame::NoFrame);
    auto* s1 = new QWidget(s1Scroll);
    auto* s1Lay = new QVBoxLayout(s1);
    s1Lay->setContentsMargins(2, 2, 8, 2);
    s1Lay->setSpacing(10);

    auto* idForm = new QFormLayout();
    idForm->setSpacing(8);

    m_modeCombo = new QComboBox(s1);
    m_modeCombo->addItem("Create New Server from Scratch", static_cast<int>(ServerCreationMode::FromScratch));
    m_modeCombo->addItem("Create from Existing Client Profile (Automatic Mod Analysis)", static_cast<int>(ServerCreationMode::FromProfile));
    m_modeCombo->addItem("Create from Existing World (Folder / ZIP / Profile)", static_cast<int>(ServerCreationMode::FromWorld));
    idForm->addRow("Creation Mode:", m_modeCombo);

    m_nameEdit = new QLineEdit("My Local Minecraft Server", s1);
    m_nameEdit->setPlaceholderText("Display name (can be renamed anytime without moving files)");
    idForm->addRow("Server Name:", m_nameEdit);

    m_mcVersionCombo = new QComboBox(s1);
    idForm->addRow("Minecraft Version:", m_mcVersionCombo);

    m_loaderCombo = new QComboBox(s1);
    m_loaderCombo->addItem("Vanilla (Official Mojang Server)", static_cast<int>(LoaderType::Vanilla));
    m_loaderCombo->addItem("Fabric", static_cast<int>(LoaderType::Fabric));
    m_loaderCombo->addItem("Forge", static_cast<int>(LoaderType::Forge));
    m_loaderCombo->addItem("NeoForge", static_cast<int>(LoaderType::NeoForge));
    idForm->addRow("Server Loader:", m_loaderCombo);

    auto* loaderVerWrap = new QWidget(s1);
    auto* lvh = new QHBoxLayout(loaderVerWrap);
    lvh->setContentsMargins(0, 0, 0, 0);
    lvh->setSpacing(8);
    m_loaderVerCombo = new QComboBox(loaderVerWrap);
    m_loaderVerCombo->setEditable(true);
    m_loaderStatusLbl = new QLabel(loaderVerWrap);
    m_loaderStatusLbl->setObjectName("SecondaryText");
    lvh->addWidget(m_loaderVerCombo, 1);
    lvh->addWidget(m_loaderStatusLbl);
    idForm->addRow("Loader Version:", loaderVerWrap);

    s1Lay->addLayout(idForm);

    // --- Profile Automatic Classification & Dependency Panel (Mode: FromProfile, §§9-12) ---
    m_profilePanel = new QFrame(s1);
    m_profilePanel->setObjectName("Card");
    auto* ppLay = new QVBoxLayout(m_profilePanel);
    ppLay->setContentsMargins(12, 10, 12, 10);
    ppLay->setSpacing(8);

    auto* pRow = new QHBoxLayout();
    pRow->addWidget(new QLabel("Source Client Profile:", m_profilePanel));
    m_profileCombo = new QComboBox(m_profilePanel);
    pRow->addWidget(m_profileCombo, 1);
    ppLay->addLayout(pRow);

    m_profileCopyNotice = new QLabel(
        "Automatic evidence-based analysis inspects JAR manifests and verified provider metadata to include "
        "server-compatible mods, exclude confirmed client-only mods, and flag unknown/conflicting items for review. "
        "Your source client profile is NEVER modified.", m_profilePanel);
    m_profileCopyNotice->setWordWrap(true);
    m_profileCopyNotice->setObjectName("SecondaryText");
    ppLay->addWidget(m_profileCopyNotice);

    // Progress bar + Cancel row
    m_analysisProgWrap = new QWidget(m_profilePanel);
    auto* apLay = new QHBoxLayout(m_analysisProgWrap);
    apLay->setContentsMargins(0, 0, 0, 0);
    apLay->setSpacing(8);
    m_analysisProgBar = new QProgressBar(m_analysisProgWrap);
    m_analysisProgBar->setRange(0, 100);
    m_analysisProgBar->setFixedHeight(10);
    m_analysisProgLbl = new QLabel("Ready", m_analysisProgWrap);
    m_analysisProgLbl->setObjectName("SecondaryText");
    m_analysisCancelBtn = new QPushButton("Cancel", m_analysisProgWrap);
    m_analysisCancelBtn->setStyleSheet("padding: 3px 8px;");
    apLay->addWidget(m_analysisProgBar, 1);
    apLay->addWidget(m_analysisProgLbl);
    apLay->addWidget(m_analysisCancelBtn);
    m_analysisProgWrap->setVisible(false);
    ppLay->addWidget(m_analysisProgWrap);

    // Summary counts strip (§12)
    m_analysisSummaryLbl = new QLabel("Select a client profile to analyze installed mods.", m_profilePanel);
    m_analysisSummaryLbl->setStyleSheet("font-weight: 600;");
    m_analysisSummaryLbl->setWordWrap(true);
    ppLay->addWidget(m_analysisSummaryLbl);

    // Filter + Quick Actions bar (§12)
    auto* actRow1 = new QHBoxLayout();
    actRow1->setSpacing(6);
    actRow1->addWidget(new QLabel("Filter:", m_profilePanel));
    m_filterCombo = new QComboBox(m_profilePanel);
    m_filterCombo->addItem("All Mods", "all");
    m_filterCombo->addItem("Included", "included");
    m_filterCombo->addItem("Excluded", "excluded");
    m_filterCombo->addItem("Client-Only", "client_only");
    m_filterCombo->addItem("Unknown", "unknown");
    m_filterCombo->addItem("Conflicts / Incompatible", "conflicts");
    m_filterCombo->addItem("Missing Dependencies", "missing_deps");
    m_btnSelectRec = new QPushButton("Select Recommended", m_profilePanel);
    m_btnExcludeClient = new QPushButton("Exclude Client-Only", m_profilePanel);
    m_btnReviewUnknown = new QPushButton("Review Unknown", m_profilePanel);
    m_btnResolveDeps = new QPushButton("Resolve Missing Deps", m_profilePanel);
    m_btnResolveDeps->setObjectName("AccentPinkBtn");
    m_btnReanalyze = new QPushButton("Re-Analyze", m_profilePanel);
    for (QPushButton* b : {m_btnSelectRec, m_btnExcludeClient, m_btnReviewUnknown, m_btnResolveDeps, m_btnReanalyze}) {
        b->setStyleSheet("padding: 4px 8px;");
    }
    actRow1->addWidget(m_filterCombo);
    actRow1->addStretch();
    actRow1->addWidget(m_btnSelectRec);
    actRow1->addWidget(m_btnExcludeClient);
    ppLay->addLayout(actRow1);

    auto* actRow2 = new QHBoxLayout();
    actRow2->setSpacing(6);
    actRow2->addWidget(m_btnReviewUnknown);
    actRow2->addWidget(m_btnResolveDeps);
    actRow2->addStretch();
    actRow2->addWidget(m_btnReanalyze);
    ppLay->addLayout(actRow2);

    // 7-column Automatic Analysis Table (§12)
    m_modsTable = new QTableWidget(0, 7, m_profilePanel);
    m_modsTable->setHorizontalHeaderLabels({
        "Mod (Check = Include)", "Version", "Classification", "Proposed Action",
        "Dependencies", "Confidence", "Reason"
    });
    m_modsTable->verticalHeader()->setVisible(false);
    m_modsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    m_modsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_modsTable->setMinimumHeight(210);
    ppLay->addWidget(m_modsTable, 2);

    // Compact Safe Configs Checklist (§17)
    auto* cfgLbl = new QLabel("Configuration Files to Copy (Safe server/common configs associated with included mods only):", m_profilePanel);
    cfgLbl->setObjectName("SecondaryText");
    ppLay->addWidget(cfgLbl);
    m_profileConfigsList = new QListWidget(m_profilePanel);
    m_profileConfigsList->setMaximumHeight(95);
    ppLay->addWidget(m_profileConfigsList);

    s1Lay->addWidget(m_profilePanel);

    // --- World Copy Panel (Mode: FromWorld, §11C) ---
    m_worldPanel = new QFrame(s1);
    m_worldPanel->setObjectName("Card");
    auto* wpLay = new QVBoxLayout(m_worldPanel);
    wpLay->setContentsMargins(12, 10, 12, 10);
    wpLay->setSpacing(8);

    auto* pwRow = new QHBoxLayout();
    pwRow->addWidget(new QLabel("Pick from hikoLauncher Profile:", m_worldPanel));
    m_profileWorldCombo = new QComboBox(m_worldPanel);
    pwRow->addWidget(m_profileWorldCombo, 1);
    wpLay->addLayout(pwRow);

    auto* wpRow = new QHBoxLayout();
    m_worldPathEdit = new QLineEdit(m_worldPanel);
    m_worldPathEdit->setPlaceholderText("Path to Minecraft world folder (with level.dat) or .zip archive...");
    auto* browseDirBtn = new QPushButton("Browse Folder...", m_worldPanel);
    auto* browseZipBtn = new QPushButton("Browse .zip...", m_worldPanel);
    wpRow->addWidget(m_worldPathEdit, 1);
    wpRow->addWidget(browseDirBtn);
    wpRow->addWidget(browseZipBtn);
    wpLay->addLayout(wpRow);

    m_worldInspectLbl = new QLabel(
        "The selected world will be copied independently (no symlinks or hardlinks) — your original client world is never modified.",
        m_worldPanel);
    m_worldInspectLbl->setWordWrap(true);
    m_worldInspectLbl->setObjectName("SecondaryText");
    wpLay->addWidget(m_worldInspectLbl);

    m_confirmDowngradeChk = new QCheckBox(
        "I understand this world is from a newer Minecraft version and accept the risk of downgrading (NOT recommended)",
        m_worldPanel);
    m_confirmDowngradeChk->setVisible(false);
    wpLay->addWidget(m_confirmDowngradeChk);
    s1Lay->addWidget(m_worldPanel);
    s1Lay->addStretch();

    s1Scroll->setWidget(s1);
    m_stack->addWidget(s1Scroll);

    // ================= STEP 2: Java, Memory, Network & Gameplay Properties =================
    auto* s2Scroll = new QScrollArea(this);
    s2Scroll->setWidgetResizable(true);
    s2Scroll->setFrameShape(QFrame::NoFrame);
    auto* s2 = new QWidget(s2Scroll);
    auto* s2Lay = new QVBoxLayout(s2);
    s2Lay->setContentsMargins(2, 2, 8, 2);
    s2Lay->setSpacing(10);

    auto* javaCard = new QFrame(s2);
    javaCard->setObjectName("Card");
    auto* jf = new QFormLayout(javaCard);
    jf->setContentsMargins(12, 10, 12, 10);
    jf->setSpacing(8);

    m_javaCombo = new QComboBox(javaCard);
    jf->addRow("Java Runtime:", m_javaCombo);

    auto* manJavaRow = new QWidget(javaCard);
    auto* mjh = new QHBoxLayout(manJavaRow);
    mjh->setContentsMargins(0, 0, 0, 0);
    m_manualJavaEdit = new QLineEdit(manJavaRow);
    m_manualJavaEdit->setPlaceholderText("/path/to/bin/java (only used if Manual Path is selected)");
    m_browseJavaBtn = new QPushButton("Browse...", manJavaRow);
    mjh->addWidget(m_manualJavaEdit, 1);
    mjh->addWidget(m_browseJavaBtn);
    jf->addRow("Manual Java Path:", manJavaRow);

    auto* ramRow = new QWidget(javaCard);
    auto* rh = new QHBoxLayout(ramRow);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(8);
    m_minRamSpin = new QSpinBox(ramRow);
    m_minRamSpin->setRange(256, 32768); m_minRamSpin->setSingleStep(256); m_minRamSpin->setValue(1024); m_minRamSpin->setSuffix(" MiB");
    m_maxRamSpin = new QSpinBox(ramRow);
    m_maxRamSpin->setRange(512, 32768); m_maxRamSpin->setSingleStep(256); m_maxRamSpin->setValue(2048); m_maxRamSpin->setSuffix(" MiB");
    rh->addWidget(new QLabel("Min:", ramRow)); rh->addWidget(m_minRamSpin);
    rh->addWidget(new QLabel("Max:", ramRow)); rh->addWidget(m_maxRamSpin);
    rh->addStretch();
    jf->addRow("Memory Allocation:", ramRow);

    m_ramHintLbl = new QLabel(javaCard);
    m_ramHintLbl->setWordWrap(true);
    m_ramHintLbl->setObjectName("SecondaryText");
    jf->addRow("", m_ramHintLbl);

    m_jvmArgsEdit = new QLineEdit("-XX:+UseG1GC", javaCard);
    m_jvmArgsEdit->setPlaceholderText("Optional extra JVM flags (e.g., -XX:+UseG1GC)");
    jf->addRow("Additional JVM Args:", m_jvmArgsEdit);
    s2Lay->addWidget(javaCard);

    auto* netCard = new QFrame(s2);
    netCard->setObjectName("Card");
    auto* nf = new QFormLayout(netCard);
    nf->setContentsMargins(12, 10, 12, 10);
    nf->setSpacing(8);

    m_bindCombo = new QComboBox(netCard);
    m_bindCombo->addItem("Loopback Only — 127.0.0.1 (Safe Default)", "127.0.0.1");
    m_bindCombo->addItem("LAN Access — 0.0.0.0 (Explicit Local Network Binding)", "0.0.0.0");
    m_bindCombo->addItem("Custom Bind IP Address", "custom");
    nf->addRow("Network Binding:", m_bindCombo);

    m_customBindEdit = new QLineEdit("127.0.0.1", netCard);
    m_customBindEdit->setVisible(false);
    nf->addRow("Custom Bind IP:", m_customBindEdit);

    auto* portWrap = new QWidget(netCard);
    auto* ph = new QHBoxLayout(portWrap);
    ph->setContentsMargins(0, 0, 0, 0);
    ph->setSpacing(8);
    m_portSpin = new QSpinBox(portWrap);
    m_portSpin->setRange(1024, 65535);
    m_portSpin->setValue(25565);
    m_portStatusLbl = new QLabel(portWrap);
    m_portStatusLbl->setObjectName("SecondaryText");
    ph->addWidget(m_portSpin);
    ph->addWidget(m_portStatusLbl, 1);
    nf->addRow("Server Port:", portWrap);
    s2Lay->addWidget(netCard);

    auto* propCard = new QFrame(s2);
    propCard->setObjectName("Card");
    auto* pf = new QFormLayout(propCard);
    pf->setContentsMargins(12, 10, 12, 10);
    pf->setSpacing(8);

    m_motdEdit = new QLineEdit("A hikoLauncher local Minecraft server", propCard);
    pf->addRow("Server MOTD:", m_motdEdit);

    auto* gmRow = new QWidget(propCard);
    auto* gmh = new QHBoxLayout(gmRow);
    gmh->setContentsMargins(0, 0, 0, 0);
    gmh->setSpacing(8);
    m_maxPlayersSpin = new QSpinBox(gmRow); m_maxPlayersSpin->setRange(1, 200); m_maxPlayersSpin->setValue(10);
    m_difficultyCombo = new QComboBox(gmRow); m_difficultyCombo->addItems({"peaceful", "easy", "normal", "hard"}); m_difficultyCombo->setCurrentText("normal");
    m_gameModeCombo = new QComboBox(gmRow); m_gameModeCombo->addItems({"survival", "creative", "adventure", "spectator"}); m_gameModeCombo->setCurrentText("survival");
    gmh->addWidget(new QLabel("Max Players:", gmRow)); gmh->addWidget(m_maxPlayersSpin);
    gmh->addWidget(new QLabel("Difficulty:", gmRow)); gmh->addWidget(m_difficultyCombo);
    gmh->addWidget(new QLabel("Game Mode:", gmRow)); gmh->addWidget(m_gameModeCombo);
    gmh->addStretch();
    pf->addRow("Gameplay:", gmRow);

    auto* distRow = new QWidget(propCard);
    auto* dh = new QHBoxLayout(distRow);
    dh->setContentsMargins(0, 0, 0, 0);
    dh->setSpacing(10);
    m_viewDistSpin = new QSpinBox(distRow); m_viewDistSpin->setRange(3, 32); m_viewDistSpin->setValue(10);
    m_simDistSpin = new QSpinBox(distRow); m_simDistSpin->setRange(3, 32); m_simDistSpin->setValue(8);
    m_hardcoreChk = new QCheckBox("Hardcore", distRow);
    m_pvpChk = new QCheckBox("PvP", distRow); m_pvpChk->setChecked(true);
    m_whitelistChk = new QCheckBox("Whitelist", distRow);
    dh->addWidget(new QLabel("View Dist:", distRow)); dh->addWidget(m_viewDistSpin);
    dh->addWidget(new QLabel("Sim Dist:", distRow)); dh->addWidget(m_simDistSpin);
    dh->addWidget(m_hardcoreChk); dh->addWidget(m_pvpChk); dh->addWidget(m_whitelistChk);
    dh->addStretch();
    pf->addRow("World Rules:", distRow);

    m_onlineModeChk = new QCheckBox("Online Mode (Verify official Minecraft accounts — recommended default)", propCard);
    m_onlineModeChk->setChecked(true);
    pf->addRow("Authentication:", m_onlineModeChk);

    m_offlineWarnLbl = new QLabel(
        "WARNING: Disabling Online Mode allows unauthenticated usernames. Keep binding restricted to 127.0.0.1 or a private LAN.",
        propCard);
    m_offlineWarnLbl->setWordWrap(true);
    m_offlineWarnLbl->setStyleSheet("color: #F59E0B; font-size: 11px;");
    m_offlineWarnLbl->setVisible(false);
    pf->addRow("", m_offlineWarnLbl);

    m_skinSyncChk = new QCheckBox("Synchronize Local Account Skins (CustomSkinAPI — works over LAN & ZeroTier)", propCard);
    m_skinSyncChk->setChecked(false);
    m_skinSyncChk->setToolTip("Runs a private local/LAN/ZeroTier CustomSkinAPI HTTP endpoint alongside this server (including when GUI exits). "
                              "Modded clients with CustomSkinLoader mutually see each other's skins; unmodified Vanilla clients cannot render unsigned offline skins.");
    pf->addRow("Multiplayer Skins:", m_skinSyncChk);
    s2Lay->addWidget(propCard);
    s2Lay->addStretch();

    s2Scroll->setWidget(s2);
    m_stack->addWidget(s2Scroll);

    // ================= STEP 3: Official Minecraft EULA & Full Plan Confirmation (§13) =================
    auto* s3 = new QWidget(this);
    auto* s3Lay = new QVBoxLayout(s3);
    s3Lay->setContentsMargins(2, 2, 2, 2);
    s3Lay->setSpacing(10);

    auto* eulaCard = new QFrame(s3);
    eulaCard->setObjectName("Card");
    auto* el = new QVBoxLayout(eulaCard);
    el->setContentsMargins(14, 12, 14, 12);
    el->setSpacing(6);
    auto* eTitle = new QLabel("Official Minecraft End User License Agreement (EULA)", eulaCard);
    eTitle->setObjectName("SectionTitle");
    auto* eText = new QLabel(
        QString("Running a Minecraft dedicated server requires your explicit agreement to Mojang's official Minecraft EULA: "
                "<a style=\"color:#10B981; text-decoration:underline; font-weight:600;\" href=\"%1\">%1</a><br>"
                "hikoLauncher will <b>never</b> silently write <code>eula=true</code> on your behalf.")
            .arg(QString::fromLatin1(ServerConfigService::kMinecraftEulaUrl)),
        eulaCard);
    eText->setWordWrap(true);
    eText->setOpenExternalLinks(true);
    m_eulaAcceptChk = new QCheckBox("I have read and explicitly accept the official Minecraft EULA", eulaCard);
    m_eulaAcceptChk->setChecked(false);
    el->addWidget(eTitle);
    el->addWidget(eText);
    el->addWidget(m_eulaAcceptChk);
    s3Lay->addWidget(eulaCard);

    auto* sumCard = new QFrame(s3);
    sumCard->setObjectName("Card");
    auto* sl = new QVBoxLayout(sumCard);
    sl->setContentsMargins(14, 12, 14, 12);
    sl->setSpacing(8);
    auto* sumTitle = new QLabel("Server Installation Plan Confirmation", sumCard);
    sumTitle->setObjectName("SectionTitle");
    m_summaryLbl = new QLabel(sumCard);
    m_summaryLbl->setWordWrap(true);
    m_planBlockLbl = new QLabel(sumCard);
    m_planBlockLbl->setStyleSheet("color: #EF4444; font-weight: 700;");
    m_planBlockLbl->setWordWrap(true);
    m_planBlockLbl->setVisible(false);
    m_planDetailsView = new QPlainTextEdit(sumCard);
    m_planDetailsView->setReadOnly(true);
    m_planDetailsView->setStyleSheet("font-family: monospace; font-size: 12px;");
    m_planDetailsView->setMinimumHeight(150);
    m_startInstallNowChk = new QCheckBox("Download and install official dedicated server files immediately after creation", sumCard);
    m_startInstallNowChk->setChecked(true);
    sl->addWidget(sumTitle);
    sl->addWidget(m_summaryLbl);
    sl->addWidget(m_planBlockLbl);
    sl->addWidget(m_planDetailsView, 1);
    sl->addWidget(m_startInstallNowChk);
    s3Lay->addWidget(sumCard, 1);
    m_stack->addWidget(s3);

    root->addWidget(m_stack, 1);

    // ================= Navigation Footer =================
    auto* foot = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    m_backBtn = new QPushButton("← Back", this);
    m_nextBtn = new QPushButton("Next →", this);
    m_nextBtn->setObjectName("PrimaryBtn");
    foot->addWidget(cancelBtn);
    foot->addStretch();
    foot->addWidget(m_backBtn);
    foot->addWidget(m_nextBtn);
    root->addLayout(foot);

    // Coordinators
    m_clsCoord = new ServerModClassificationCoordinator(&m_state->contentBrowserManager(), this);
    m_depCoord = new MissingDependencyCoordinator(&m_state->contentBrowserManager(),
                                                  &m_state->installedContentService(), this);

    // Populate initial data
    populateMinecraftVersions();
    populateProfiles();
    populateProfileWorlds();
    populateJavaRuntimes();

    // Signal wiring
    connect(m_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CreateServerWizard::onModeChanged);
    connect(m_profileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CreateServerWizard::onProfileSelectionChanged);
    connect(m_mcVersionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CreateServerWizard::onVersionOrLoaderChanged);
    connect(m_loaderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CreateServerWizard::onVersionOrLoaderChanged);
    connect(&m_state->loaderMetadataService(), &LoaderMetadataService::versionsUpdated,
            this, &CreateServerWizard::onLoaderMetadataUpdated);
    connect(m_profileWorldCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        const QString p = m_profileWorldCombo->itemData(idx).toString();
        if (!p.isEmpty()) m_worldPathEdit->setText(p);
    });
    connect(m_worldPathEdit, &QLineEdit::textChanged, this, &CreateServerWizard::onWorldSourceChanged);
    connect(browseDirBtn, &QPushButton::clicked, this, [this]() {
        const QString d = QFileDialog::getExistingDirectory(this, "Select Minecraft World Folder (containing level.dat)");
        if (!d.isEmpty()) m_worldPathEdit->setText(d);
    });
    connect(browseZipBtn, &QPushButton::clicked, this, [this]() {
        const QString z = QFileDialog::getOpenFileName(this, "Select Minecraft World Archive", QString(), "ZIP Archives (*.zip)");
        if (!z.isEmpty()) m_worldPathEdit->setText(z);
    });

    // Stage 4.1C automatic analysis signals
    connect(m_clsCoord, &ServerModClassificationCoordinator::progressUpdated, this, [this](int pct, const QString& txt) {
        m_analysisProgWrap->setVisible(true);
        m_analysisProgBar->setValue(pct);
        m_analysisProgLbl->setText(txt);
    });
    connect(m_clsCoord, &ServerModClassificationCoordinator::classificationFinished,
            this, [this](const ProfileClassificationReport& rep) {
        m_clsReport = rep;
        m_analysisReady = true;
        m_analysisProgWrap->setVisible(false);
        rebuildPlanAndTable();
        if (const auto* prof = m_state->findTarget(m_profileCombo->currentData().toString())) {
            populateProfileConfigs(prof->gameDir);
        }
        rebuildPlanAndTable();
    });
    connect(m_depCoord, &MissingDependencyCoordinator::progressMessage, this, [this](const QString& txt) {
        m_analysisProgWrap->setVisible(true);
        m_analysisProgBar->setValue(65);
        m_analysisProgLbl->setText(txt);
    });
    connect(m_depCoord, &MissingDependencyCoordinator::resolutionFinished,
            this, [this](const MissingDependencyPlan& plan) {
        m_resolvedDepPlan = plan;
        m_hasResolvedDepPlan = true;
        m_analysisProgWrap->setVisible(false);
        rebuildPlanAndTable();
        if (m_stack->currentIndex() == 2) updateSummary();
    });
    connect(m_analysisCancelBtn, &QPushButton::clicked, this, [this]() {
        m_clsCoord->cancel();
        m_depCoord->cancel();
        m_analysisProgWrap->setVisible(false);
        m_analysisSummaryLbl->setText("Analysis cancelled. Click 'Re-Analyze' to run again.");
    });

    connect(m_filterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CreateServerWizard::applyModTableFilter);
    connect(m_modsTable, &QTableWidget::itemChanged, this, &CreateServerWizard::onModTableItemChanged);
    connect(m_btnSelectRec, &QPushButton::clicked, this, [this]() {
        m_manualOverrides.clear();
        rebuildPlanAndTable();
    });
    connect(m_btnExcludeClient, &QPushButton::clicked, this, [this]() {
        for (const auto& r : m_clsReport.results) {
            if (r.classification == ServerModClassification::ConfirmedClientOnly) {
                m_manualOverrides.remove(r.item.relativePath);
            }
        }
        rebuildPlanAndTable();
    });
    connect(m_btnReviewUnknown, &QPushButton::clicked, this, [this]() {
        const int idx = m_filterCombo->findData("unknown");
        if (idx >= 0) m_filterCombo->setCurrentIndex(idx);
    });
    connect(m_btnResolveDeps, &QPushButton::clicked, this, &CreateServerWizard::triggerResolveMissingDependencies);
    connect(m_btnReanalyze, &QPushButton::clicked, this, [this]() { startProfileModAnalysis(true); });

    connect(m_javaCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const bool isMan = (m_javaCombo->currentData().toString() == "__manual__");
        m_manualJavaEdit->setEnabled(isMan);
        m_browseJavaBtn->setEnabled(isMan);
    });
    connect(m_browseJavaBtn, &QPushButton::clicked, this, [this]() {
        const QString f = QFileDialog::getOpenFileName(this, "Select Java Executable", "/usr/lib/jvm");
        if (!f.isEmpty()) m_manualJavaEdit->setText(f);
    });
    connect(m_minRamSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        if (m_maxRamSpin->value() < v) m_maxRamSpin->setValue(v);
        updateRamAndPortHints();
    });
    connect(m_maxRamSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        if (m_minRamSpin->value() > v) m_minRamSpin->setValue(v);
        updateRamAndPortHints();
    });
    connect(m_bindCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        m_customBindEdit->setVisible(m_bindCombo->currentData().toString() == "custom");
        updateRamAndPortHints();
    });
    connect(m_customBindEdit, &QLineEdit::textChanged, this, &CreateServerWizard::updateRamAndPortHints);
    connect(m_portSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &CreateServerWizard::updateRamAndPortHints);
    connect(m_onlineModeChk, &QCheckBox::toggled, this, [this](bool checked) { m_offlineWarnLbl->setVisible(!checked); });
    connect(m_eulaAcceptChk, &QCheckBox::toggled, this, &CreateServerWizard::updateSummary);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_backBtn, &QPushButton::clicked, this, [this]() {
        if (m_stack->currentIndex() > 0) {
            m_stack->setCurrentIndex(m_stack->currentIndex() - 1);
            updateStepUi();
        }
    });
    connect(m_nextBtn, &QPushButton::clicked, this, [this]() {
        const int idx = m_stack->currentIndex();
        if (idx == 0) {
            if (m_nameEdit->text().trimmed().isEmpty()) {
                QMessageBox::warning(this, "Server Name Required", "Please enter a display name for this dedicated server.");
                return;
            }
            const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
            if (mode == ServerCreationMode::FromWorld) {
                if (!m_worldInspection.valid) {
                    QMessageBox::warning(this, "Valid World Required",
                                         m_worldInspection.errorMessage.isEmpty()
                                             ? "Please select a valid Minecraft world folder or .zip archive containing level.dat."
                                             : m_worldInspection.errorMessage);
                    return;
                }
                if (m_worldInspection.isUnsafeDowngrade && !m_confirmDowngradeChk->isChecked()) {
                    QMessageBox::warning(this, "Unsafe World Downgrade",
                                         "This world was saved on a newer Minecraft version than the selected server version. "
                                         "Select a matching or newer server version, or explicitly confirm the risk checkbox.");
                    return;
                }
            }
            m_stack->setCurrentIndex(1);
            updateRamAndPortHints();
            updateStepUi();
        } else if (idx == 1) {
            updateSummary();
            m_stack->setCurrentIndex(2);
            updateStepUi();
        } else {
            createAndFinish();
        }
    });

    // Apply initial mode / preset selection
    if (initialSourceIndex >= 0 && initialSourceIndex <= 2) {
        m_modeCombo->setCurrentIndex(initialSourceIndex);
    }
    onModeChanged(m_modeCombo->currentIndex());
    if (!presetInstanceOrWorld.isEmpty()) {
        if (initialSourceIndex == 1) {
            selectProfileById(presetInstanceOrWorld);
        } else if (initialSourceIndex == 2) {
            m_worldPathEdit->setText(presetInstanceOrWorld);
        }
    }
    refreshLoaderVersions();
    updateRamAndPortHints();
    updateStepUi();
}

void CreateServerWizard::setCurrentStep(int step) {
    m_stack->setCurrentIndex(qBound(0, step, 2));
    if (step == 1) updateRamAndPortHints();
    if (step == 2) updateSummary();
    updateStepUi();
}

void CreateServerWizard::selectCreationMode(ServerCreationMode mode) {
    const int idx = m_modeCombo->findData(static_cast<int>(mode));
    if (idx >= 0) m_modeCombo->setCurrentIndex(idx);
}

void CreateServerWizard::selectProfileById(const QString& profileId) {
    for (int i = 0; i < m_profileCombo->count(); ++i) {
        if (m_profileCombo->itemData(i).toString() == profileId
            || m_profileCombo->itemText(i).contains(profileId, Qt::CaseInsensitive)) {
            m_profileCombo->setCurrentIndex(i);
            return;
        }
    }
}

void CreateServerWizard::populateMinecraftVersions() {
    m_mcVersionCombo->clear();
    const auto& versions = m_state->versionService().versions();
    for (const auto& v : versions) {
        if (v.category == VersionCategory::Release) {
            m_mcVersionCombo->addItem(v.id, v.id);
        }
    }
    if (m_mcVersionCombo->count() == 0) {
        for (const char* fb : {"26.3", "1.21.4", "1.21.1", "1.20.1"}) {
            const QString s = QString::fromLatin1(fb);
            m_mcVersionCombo->addItem(s, s);
        }
    }
}

void CreateServerWizard::populateProfiles() {
    m_profileCombo->clear();
    for (const auto& p : m_state->targets()) {
        m_profileCombo->addItem(
            QString("%1 (%2 %3)").arg(p.name, loaderName(p.loader), p.mcVersion), p.id);
    }
    if (m_profileCombo->count() == 0) {
        m_profileCombo->addItem("No client profiles available", QString());
    }
}

void CreateServerWizard::populateProfileWorlds() {
    m_profileWorldCombo->clear();
    m_profileWorldCombo->addItem("— Choose a world from an existing profile (or browse below) —", QString());
    for (const auto& p : m_state->targets()) {
        const QDir savesDir(p.gameDir + "/saves");
        if (!savesDir.exists()) continue;
        for (const QString& folder : savesDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString wPath = savesDir.filePath(folder);
            if (QFileInfo::exists(wPath + "/level.dat")) {
                m_profileWorldCombo->addItem(
                    QString("%1 — %2 (%3 %4)").arg(folder, p.name, loaderName(p.loader), p.mcVersion), wPath);
            }
        }
    }
}

void CreateServerWizard::populateJavaRuntimes() {
    m_javaCombo->clear();
    m_javaCombo->addItem("Automatic (Select compatible installed Java for Minecraft version)", "__auto__");
    for (const auto& rt : m_state->javaRuntimes()) {
        if (!rt.verified) continue;
        m_javaCombo->addItem(QString("Java %1 (%2) — %3").arg(rt.majorVersion).arg(rt.version, rt.path),
                             rt.path);
    }
    m_javaCombo->addItem("Manual Java executable path...", "__manual__");
    m_manualJavaEdit->setEnabled(false);
    m_browseJavaBtn->setEnabled(false);
}

void CreateServerWizard::onModeChanged(int comboIndex) {
    Q_UNUSED(comboIndex);
    const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
    m_profilePanel->setVisible(mode == ServerCreationMode::FromProfile);
    m_worldPanel->setVisible(mode == ServerCreationMode::FromWorld);
    if (mode == ServerCreationMode::FromProfile && m_profileCombo->count() > 0) {
        onProfileSelectionChanged(m_profileCombo->currentIndex());
    }
    if (mode == ServerCreationMode::FromWorld) {
        inspectSelectedWorld();
    }
}

void CreateServerWizard::onProfileSelectionChanged(int comboIndex) {
    const QString pid = m_profileCombo->itemData(comboIndex).toString();
    const auto* prof = m_state->findTarget(pid);
    if (!prof) return;

    m_nameEdit->setText(prof->name + " Server");
    const int mcIdx = m_mcVersionCombo->findData(prof->mcVersion);
    if (mcIdx >= 0) m_mcVersionCombo->setCurrentIndex(mcIdx);
    const int lIdx = m_loaderCombo->findData(static_cast<int>(prof->loader));
    if (lIdx >= 0) m_loaderCombo->setCurrentIndex(lIdx);
    refreshLoaderVersions();
    if (!prof->loaderVersion.isEmpty()) {
        const int lvIdx = m_loaderVerCombo->findData(prof->loaderVersion);
        if (lvIdx >= 0) m_loaderVerCombo->setCurrentIndex(lvIdx);
        else m_loaderVerCombo->setEditText(prof->loaderVersion);
    }

    m_manualOverrides.clear();
    m_hasResolvedDepPlan = false;
    m_resolvedDepPlan = {};
    startProfileModAnalysis(false);
}

void CreateServerWizard::startProfileModAnalysis(bool bypassCache) {
    if (static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt()) != ServerCreationMode::FromProfile) {
        return;
    }
    const QString pid = m_profileCombo->currentData().toString();
    const auto* prof = m_state->findTarget(pid);
    if (!prof) return;

    m_analysisReady = false;
    m_hasResolvedDepPlan = false;
    m_resolvedDepPlan = {};
    m_modsTable->setRowCount(0);
    m_analysisProgWrap->setVisible(true);
    m_analysisProgBar->setValue(5);
    m_analysisProgLbl->setText("Scanning client profile mods...");

    const auto snap = m_state->installedContentService().refreshProfileSync(prof->id, false);
    const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    const QString mcVer = m_mcVersionCombo->currentData().toString();
    const QString lVer = m_loaderVerCombo->currentData().toString().isEmpty()
                             ? m_loaderVerCombo->currentText().trimmed()
                             : m_loaderVerCombo->currentData().toString();

    const ServerTargetSpec spec{mcVer, loader, lVer};
    m_clsCoord->startClassification(snap.mods, spec, m_state->isOfflineMode(), bypassCache);
}

void CreateServerWizard::populateProfileConfigs(const QString& profileGameDir) {
    m_profileConfigsList->clear();
    const auto allCfgs = ServerConfigService::listCopyableProfileConfigs(profileGameDir);
    const auto recCfgs = ServerCompatibilityService::recommendConfigFilesForIncludedMods(
        profileGameDir, m_currentPlan.entries);
    const QSet<QString> recSet(recCfgs.begin(), recCfgs.end());

    for (const QString& rel : allCfgs) {
        auto* li = new QListWidgetItem(rel, m_profileConfigsList);
        li->setFlags(li->flags() | Qt::ItemIsUserCheckable);
        li->setCheckState(recSet.contains(rel) ? Qt::Checked : Qt::Unchecked);
        li->setData(Qt::UserRole, rel);
    }
    if (allCfgs.isEmpty()) {
        auto* none = new QListWidgetItem("No safe copyable config files found", m_profileConfigsList);
        none->setFlags(Qt::NoItemFlags);
    }
}

QStringList CreateServerWizard::checkedConfigRelPaths() const {
    QStringList out;
    for (int i = 0; i < m_profileConfigsList->count(); ++i) {
        auto* it = m_profileConfigsList->item(i);
        if ((it->flags() & Qt::ItemIsUserCheckable) && it->checkState() == Qt::Checked) {
            const QString r = it->data(Qt::UserRole).toString();
            if (!r.isEmpty()) out << r;
        }
    }
    return out;
}

void CreateServerWizard::rebuildPlanAndTable() {
    const QString pid = m_profileCombo->currentData().toString();
    const auto* prof = m_state->findTarget(pid);
    if (!prof) return;

    const auto pins = m_state->contentUpdateService().pinsForProfile(prof->id);
    m_currentPlan = ServerCompatibilityService::buildServerInstallPlan(
        m_clsReport, prof->id, prof->name, prof->gameDir,
        m_manualOverrides, checkedConfigRelPaths(), pins,
        m_hasResolvedDepPlan ? &m_resolvedDepPlan : nullptr);

    m_analysisSummaryLbl->setText(
        QString("Included: %1  •  Excluded: %2  •  Client-Only: %3  •  Unknown: %4  •  Conflicts: %5  •  "
                "Missing Deps: %6  •  Provider Downloads: %7 (%8 reqs%9)")
            .arg(m_currentPlan.includedModCount())
            .arg(m_currentPlan.excludedModCount())
            .arg(m_currentPlan.clientOnlyCount())
            .arg(m_currentPlan.unknownCount())
            .arg(m_currentPlan.blockingConflicts.size())
            .arg(m_currentPlan.missingDepEntryCount())
            .arg(m_currentPlan.modsToDownload.size())
            .arg(m_clsReport.networkRequestsMade)
            .arg(m_clsReport.usedProviderCache ? ", cached" : ""));

    m_updatingTable = true;
    m_modsTable->setRowCount(m_currentPlan.entries.size());
    for (int i = 0; i < m_currentPlan.entries.size(); ++i) {
        const auto& e = m_currentPlan.entries[i];
        const auto& r = e.classified;

        QStringList evLines;
        for (const auto& ev : r.evidence) {
            evLines << QString("[%1] %2").arg(ev.source, ev.detail);
        }
        if (!e.overrideWarning.isEmpty()) evLines << ("Override: " + e.overrideWarning);
        if (!e.depDetail.isEmpty()) evLines << ("Dependencies: " + e.depDetail);
        const QString fullTip = evLines.join("\n");

        auto* modItem = new QTableWidgetItem(r.item.displayName.isEmpty() ? r.item.fileName : r.item.displayName);
        modItem->setFlags(modItem->flags() | Qt::ItemIsUserCheckable);
        modItem->setCheckState(e.included ? Qt::Checked : Qt::Unchecked);
        modItem->setData(Qt::UserRole, r.item.relativePath);
        modItem->setToolTip(fullTip);

        auto* verItem = new QTableWidgetItem(r.item.version);
        auto* clsItem = new QTableWidgetItem(serverModClassificationName(r.classification));
        auto* actItem = new QTableWidgetItem(serverModPlannedActionName(e.action));
        auto* depItem = new QTableWidgetItem(serverModDepStatusName(e.depStatus));
        depItem->setToolTip(e.depDetail);
        auto* confItem = new QTableWidgetItem(classificationConfidenceName(r.confidence));
        auto* rsnItem = new QTableWidgetItem(e.overrideWarning.isEmpty() ? r.summaryReason : e.overrideWarning);
        rsnItem->setToolTip(fullTip);

        m_modsTable->setItem(i, 0, modItem);
        m_modsTable->setItem(i, 1, verItem);
        m_modsTable->setItem(i, 2, clsItem);
        m_modsTable->setItem(i, 3, actItem);
        m_modsTable->setItem(i, 4, depItem);
        m_modsTable->setItem(i, 5, confItem);
        m_modsTable->setItem(i, 6, rsnItem);
    }
    m_updatingTable = false;
    applyModTableFilter();
}

void CreateServerWizard::applyModTableFilter() {
    const QString flt = m_filterCombo->currentData().toString();
    for (int i = 0; i < m_currentPlan.entries.size() && i < m_modsTable->rowCount(); ++i) {
        const auto& e = m_currentPlan.entries[i];
        bool show = true;
        if (flt == "included") show = e.included;
        else if (flt == "excluded") show = !e.included;
        else if (flt == "client_only") show = (e.classified.classification == ServerModClassification::ConfirmedClientOnly);
        else if (flt == "unknown") show = (e.classified.classification == ServerModClassification::UnknownEnvironment);
        else if (flt == "conflicts") {
            show = (e.classified.classification == ServerModClassification::Conflicting
                    || e.classified.classification == ServerModClassification::Incompatible
                    || e.depStatus == ServerModDepStatus::ConflictBlocked
                    || e.depStatus == ServerModDepStatus::BlockedByClientOnlyDep);
        } else if (flt == "missing_deps") {
            show = (e.depStatus == ServerModDepStatus::MissingRequiredDeps
                    || e.depStatus == ServerModDepStatus::DisabledDepAvailable
                    || e.depStatus == ServerModDepStatus::BlockedByClientOnlyDep);
        }
        m_modsTable->setRowHidden(i, !show);
    }
}

void CreateServerWizard::onModTableItemChanged(QTableWidgetItem* item) {
    if (m_updatingTable || !item || item->column() != 0) return;
    const int row = item->row();
    if (row < 0 || row >= m_currentPlan.entries.size()) return;
    const auto entry = m_currentPlan.entries[row];
    const bool wantInclude = (item->checkState() == Qt::Checked);
    const QString relPath = entry.classified.item.relativePath;

    // Defer modal warning & table rebuild until QTableWidgetItem::setData finishes cleanly (§3, §15)
    QTimer::singleShot(0, this, [this, entry, wantInclude, relPath]() {
        if (wantInclude && (entry.classified.classification == ServerModClassification::ConfirmedClientOnly
                            || entry.classified.classification == ServerModClassification::Incompatible)) {
            const auto reply = QMessageBox::warning(
                this, "Manual Override Warning",
                QString("'%1' is classified as %2:\n\n%3\n\nCopying this mod to a dedicated server may cause startup crashes. "
                        "Are you sure you want to manually include it?")
                    .arg(entry.classified.item.displayName,
                         serverModClassificationName(entry.classified.classification),
                         entry.classified.summaryReason),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (reply != QMessageBox::Yes) {
                rebuildPlanAndTable();
                return;
            }
        }

        m_manualOverrides.insert(relPath, wantInclude);
        m_hasResolvedDepPlan = false;
        rebuildPlanAndTable();
    });
}

void CreateServerWizard::triggerResolveMissingDependencies() {
    if (static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt()) != ServerCreationMode::FromProfile) {
        return;
    }
    const QString pid = m_profileCombo->currentData().toString();
    const auto* prof = m_state->findTarget(pid);
    if (!prof) return;

    // Build snapshot containing ONLY planned included mods (plus disabled compatible source mods)
    ProfileContentSnapshot snap;
    snap.loaded = true;
    for (const auto& e : m_currentPlan.entries) {
        if (e.included) {
            InstalledContentItem m = e.classified.item;
            m.enabled = true;
            QVector<DeclaredDependency> srvDeps;
            for (const auto& d : m.dependencies) {
                if (d.required && d.side != ModSide::Client) srvDeps.push_back(d);
            }
            m.dependencies = srvDeps;
            snap.mods.push_back(std::move(m));
        } else if (!e.classified.item.enabled && isServerCompatibleClassification(e.classified.classification)) {
            snap.mods.push_back(e.classified.item);
        }
    }

    GameProfile synth;
    synth.id = "planned-server";
    synth.name = m_nameEdit->text().trimmed();
    synth.mcVersion = m_mcVersionCombo->currentData().toString();
    synth.loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    synth.loaderVersion = m_loaderVerCombo->currentData().toString().isEmpty()
                              ? m_loaderVerCombo->currentText().trimmed()
                              : m_loaderVerCombo->currentData().toString();
    synth.gameDir = prof->gameDir;

    const auto pins = m_state->contentUpdateService().pinsForProfile(prof->id);
    m_analysisProgWrap->setVisible(true);
    m_analysisProgBar->setValue(35);
    m_analysisProgLbl->setText("Resolving missing server dependencies via provider graph...");
    m_depCoord->startResolution(synth, snap, pins, QString(), {}, {}, {},
                                ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta,
                                m_state->isOfflineMode());
}

void CreateServerWizard::onWorldSourceChanged() {
    inspectSelectedWorld();
}

void CreateServerWizard::inspectSelectedWorld() {
    const QString path = m_worldPathEdit->text().trimmed();
    const QString mcVer = m_mcVersionCombo->currentData().toString();
    m_confirmDowngradeChk->setVisible(false);
    m_confirmDowngradeChk->setChecked(false);
    if (path.isEmpty()) {
        m_worldInspection = {};
        m_worldInspectLbl->setText("Select a world from an existing profile or browse a local folder / .zip archive.");
        return;
    }

    m_worldInspection = ServerConfigService::inspectWorldSource(path, mcVer);
    if (!m_worldInspection.valid) {
        m_worldInspectLbl->setText("Invalid world source: " + m_worldInspection.errorMessage);
        return;
    }

    QStringList dims;
    if (m_worldInspection.hasOverworld) dims << "Overworld";
    if (m_worldInspection.hasNether) dims << "Nether (DIM-1)";
    if (m_worldInspection.hasEnd) dims << "End (DIM1)";
    if (!m_worldInspection.customDimensions.isEmpty()) dims << ("Custom: " + m_worldInspection.customDimensions.join(", "));

    QString txt = QString("World: %1  •  Saved MC: %2  •  Mode: %3  •  Dimensions: %4  •  Size: %5 MB")
                      .arg(m_worldInspection.levelName,
                           m_worldInspection.mcVersionName.isEmpty() ? QStringLiteral("Unknown") : m_worldInspection.mcVersionName,
                           m_worldInspection.gameMode,
                           dims.join(", "),
                           QString::number(m_worldInspection.totalSizeBytes / (1024.0 * 1024.0), 'f', 2));
    if (!m_worldInspection.warnings.isEmpty()) {
        txt += "\nWarnings:\n• " + m_worldInspection.warnings.join("\n• ");
    }
    m_worldInspectLbl->setText(txt);
    m_confirmDowngradeChk->setVisible(m_worldInspection.isUnsafeDowngrade);
}

void CreateServerWizard::onVersionOrLoaderChanged() {
    refreshLoaderVersions();
    const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
    if (mode == ServerCreationMode::FromWorld) {
        inspectSelectedWorld();
    } else if (mode == ServerCreationMode::FromProfile && m_analysisReady) {
        startProfileModAnalysis(false);
    }
}

void CreateServerWizard::refreshLoaderVersions() {
    const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    const QString mcVer = m_mcVersionCombo->currentData().toString();
    if (loader == LoaderType::Vanilla) {
        m_loaderVerCombo->clear();
        m_loaderVerCombo->setEnabled(false);
        m_loaderStatusLbl->setText("Official Mojang server.jar");
        return;
    }

    m_loaderVerCombo->setEnabled(true);
    const auto cached = m_state->loaderMetadataService().cachedVersions(loader, mcVer);
    if (!cached.versions.isEmpty()) {
        onLoaderMetadataUpdated(loader, mcVer, cached);
    } else {
        m_loaderVerCombo->clear();
        m_loaderStatusLbl->setText("Loading...");
        m_state->loaderMetadataService().fetchVersionsForMinecraft(loader, mcVer, m_state->isOfflineMode(), false);
    }
}

void CreateServerWizard::onLoaderMetadataUpdated(LoaderType loader,
                                                 const QString& mcVersion,
                                                 const LoaderVersionQueryResult& res) {
    if (loader != static_cast<LoaderType>(m_loaderCombo->currentData().toInt())
        || mcVersion != m_mcVersionCombo->currentData().toString()) {
        return;
    }
    if (res.state == LoaderQueryState::Loading) {
        m_loaderStatusLbl->setText("Loading...");
        return;
    }
    const QString prev = m_loaderVerCombo->currentText();
    m_loaderVerCombo->clear();
    for (const auto& v : res.versions) {
        m_loaderVerCombo->addItem(v.displayLabel(), v.version);
    }
    if (!prev.isEmpty()) {
        const int idx = m_loaderVerCombo->findData(prev);
        if (idx >= 0) m_loaderVerCombo->setCurrentIndex(idx);
    }
    m_loaderStatusLbl->setText(res.versions.isEmpty()
                                   ? QString("No %1 builds for %2").arg(loaderName(loader), mcVersion)
                                   : QString("%1 versions").arg(res.versions.size()));
}

void CreateServerWizard::updateRamAndPortHints() {
    const int totalMb = m_state->systemInfo().totalRamMb;
    const int maxMb = m_maxRamSpin->value();
    const int remMb = totalMb - maxMb;
    if (remMb < 4096) {
        m_ramHintLbl->setStyleSheet("color: #F59E0B; font-size: 11px;");
        m_ramHintLbl->setText(QString("Warning: %1 MiB leaves only %2 MiB for the Minecraft client and OS (total system RAM: %3 MiB). Recommended: 2048–4096 MiB.")
                                  .arg(maxMb).arg(qMax(0, remMb)).arg(totalMb));
    } else {
        m_ramHintLbl->setStyleSheet("font-size: 11px;");
        m_ramHintLbl->setText(QString("System RAM: %1 MiB • Leaves %2 MiB headroom for Minecraft client and Linux desktop.")
                                  .arg(totalMb).arg(remMb));
    }

    const QString bindChoice = m_bindCombo->currentData().toString();
    const QString ip = (bindChoice == "custom") ? m_customBindEdit->text().trimmed() : bindChoice;
    QString portErr;
    if (ServerConfigService::checkPortAvailable(ip, m_portSpin->value(), &portErr)) {
        m_portStatusLbl->setStyleSheet("color: #72D6A0; font-size: 11px;");
        m_portStatusLbl->setText(QString("Port %1 is available on %2").arg(m_portSpin->value()).arg(ip));
    } else {
        m_portStatusLbl->setStyleSheet("color: #F59E0B; font-size: 11px;");
        m_portStatusLbl->setText(portErr);
    }
}

void CreateServerWizard::updateStepUi() {
    const int idx = m_stack->currentIndex();
    static const QStringList titles = {
        "Step 1 of 3 — Server Source, Mod Analysis, Minecraft Version & Loader",
        "Step 2 of 3 — Java, Memory, Network Binding & Initial Settings",
        "Step 3 of 3 — Official Minecraft EULA & Installation Plan Confirmation"
    };
    m_stepTitle->setText(titles.value(idx));
    m_backBtn->setEnabled(idx > 0);
    m_nextBtn->setText(idx == 2 ? "Confirm && Create Server" : "Next →");
    if (idx == 2) {
        const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
        m_nextBtn->setEnabled(!(mode == ServerCreationMode::FromProfile && m_currentPlan.hasBlockingIssues()));
    } else {
        m_nextBtn->setEnabled(true);
    }
}

void CreateServerWizard::updateSummary() {
    const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
    const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    const QString mcVer = m_mcVersionCombo->currentData().toString();
    const QString lVer = (loader == LoaderType::Vanilla)
                             ? QStringLiteral("Official")
                             : (m_loaderVerCombo->currentData().toString().isEmpty()
                                    ? m_loaderVerCombo->currentText().trimmed()
                                    : m_loaderVerCombo->currentData().toString());
    const QString bindChoice = m_bindCombo->currentData().toString();
    const QString ip = (bindChoice == "custom") ? m_customBindEdit->text().trimmed() : bindChoice;

    if (mode == ServerCreationMode::FromProfile) {
        rebuildPlanAndTable();
    }

    QString srcLine = "Fresh dedicated server";
    QStringList planLines;
    if (mode == ServerCreationMode::FromProfile) {
        int cfgCount = 0, modCount = 0;
        for (const auto& fc : m_currentPlan.filesToCopy) {
            if (fc.isConfig) ++cfgCount;
            else ++modCount;
        }
        srcLine = QString("Independent copy from profile '%1' (%2 mod(s), %3 config(s), %4 provider download(s))")
                      .arg(m_currentPlan.sourceProfileName).arg(modCount).arg(cfgCount)
                      .arg(m_currentPlan.modsToDownload.size());

        planLines << QString("Estimated Download Size: %1  |  Estimated Mod/Config Storage: %2")
                         .arg(ContentMetadataParser::formatByteSize(m_currentPlan.estimatedDownloadBytes),
                              ContentMetadataParser::formatByteSize(m_currentPlan.estimatedTotalStorageBytes));
        planLines << "";
        planLines << QString("Mods Copied from Client (%1):").arg(modCount);
        for (const auto& fc : m_currentPlan.filesToCopy) {
            if (!fc.isConfig) planLines << QString("  + %1 (%2)").arg(fc.displayName, ContentMetadataParser::formatByteSize(fc.sizeBytes));
        }
        if (!m_currentPlan.modsToDownload.isEmpty()) {
            planLines << "";
            planLines << QString("Additional Required Server Dependencies to Download (%1):").arg(m_currentPlan.modsToDownload.size());
            for (const auto& dl : m_currentPlan.modsToDownload) {
                planLines << QString("  ↓ %1 (%2, %3)")
                                 .arg(dl.project.name, dl.selectedVersion.versionNumber,
                                      ContentMetadataParser::formatByteSize(dl.selectedFile.sizeBytes));
            }
        }
        if (!m_currentPlan.excludedClientOnlyNames.isEmpty()) {
            planLines << "";
            planLines << QString("Confirmed Client-Only Mods Excluded (%1): %2")
                             .arg(m_currentPlan.excludedClientOnlyNames.size())
                             .arg(m_currentPlan.excludedClientOnlyNames.join(", "));
        }
        if (cfgCount > 0) {
            planLines << "";
            planLines << QString("Configuration Files to Copy (%1):").arg(cfgCount);
            for (const auto& fc : m_currentPlan.filesToCopy) {
                if (fc.isConfig) planLines << "  • " + fc.relativePath;
            }
        }
        if (!m_currentPlan.manualOverrideWarnings.isEmpty()) {
            planLines << "";
            planLines << "Manual Overrides (Review Carefully):";
            for (const QString& w : m_currentPlan.manualOverrideWarnings) planLines << "  ! " + w;
        }
        if (!m_currentPlan.unresolvedDependencies.isEmpty()) {
            planLines << "";
            planLines << QString("Unresolved Dependencies (%1):").arg(m_currentPlan.unresolvedDependencies.size());
            for (const auto& u : m_currentPlan.unresolvedDependencies) {
                planLines << QString("  ? %1 (required by %2) — %3").arg(u.depModId, u.requiredByMods.join(", "), u.reason);
            }
        }
        if (m_currentPlan.hasBlockingIssues()) {
            m_planBlockLbl->setText("BLOCKED — Resolve mandatory conflicts before creating server:\n• "
                                    + m_currentPlan.blockingConflicts.join("\n• "));
            m_planBlockLbl->setVisible(true);
        } else {
            m_planBlockLbl->setVisible(false);
        }
    } else if (mode == ServerCreationMode::FromWorld) {
        srcLine = QString("Independent copy of world '%1' (%2)").arg(m_worldInspection.levelName, m_worldInspection.sourcePath);
        planLines << QString("World to Copy: %1 (%2 MB)").arg(m_worldInspection.levelName,
                                                              QString::number(m_worldInspection.totalSizeBytes / (1024.0 * 1024.0), 'f', 2));
        planLines << "Source world will NEVER be modified (deep copy, zero symlinks).";
        m_planBlockLbl->setVisible(false);
    } else {
        planLines << QString("Fresh %1 %2 dedicated server installation.").arg(loaderName(loader), mcVer);
        m_planBlockLbl->setVisible(false);
    }

    m_summaryLbl->setText(
        QString("• Name: %1  |  Version & Loader: Minecraft %2 • %3 (%4)\n"
                "• Source: %5\n"
                "• RAM: %6 – %7 MiB  |  Java: %8  |  Address: %9:%10  |  Auth: %11  |  EULA: %12")
            .arg(m_nameEdit->text().trimmed(), mcVer, loaderName(loader), lVer, srcLine)
            .arg(m_minRamSpin->value()).arg(m_maxRamSpin->value())
            .arg(m_javaCombo->currentText(), ip).arg(m_portSpin->value())
            .arg(m_onlineModeChk->isChecked() ? "Online" : "Offline (Loopback/LAN)")
            .arg(m_eulaAcceptChk->isChecked() ? "Accepted" : "Prompt before start"));
    m_planDetailsView->setPlainText(planLines.join("\n"));
    updateStepUi();
}

void CreateServerWizard::createAndFinish() {
    const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
    if (mode == ServerCreationMode::FromProfile && m_currentPlan.hasBlockingIssues()) {
        QMessageBox::warning(this, "Blocking Conflicts",
                             "Resolve blocking dependency/mod conflicts before creating this server:\n\n• "
                                 + m_currentPlan.blockingConflicts.join("\n• "));
        return;
    }

    const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    const QString mcVer = m_mcVersionCombo->currentData().toString();
    const QString lVer = (loader == LoaderType::Vanilla)
                             ? QString()
                             : (m_loaderVerCombo->currentData().toString().isEmpty()
                                    ? m_loaderVerCombo->currentText().trimmed()
                                    : m_loaderVerCombo->currentData().toString());
    if (loader != LoaderType::Vanilla && lVer.isEmpty()) {
        QMessageBox::warning(this, "Loader Version Required",
                             QString("Please select or wait for a compatible %1 version for Minecraft %2.")
                                 .arg(loaderName(loader), mcVer));
        return;
    }

    DedicatedServerRecord rec;
    rec.name = m_nameEdit->text().trimmed();
    rec.mcVersion = mcVer;
    rec.loader = loader;
    rec.loaderVersion = lVer;
    rec.minRamMb = m_minRamSpin->value();
    rec.maxRamMb = m_maxRamSpin->value();
    rec.jvmArgs = m_jvmArgsEdit->text().trimmed();

    const QString javaChoice = m_javaCombo->currentData().toString();
    if (javaChoice == "__auto__") {
        rec.javaOverrideMode = JavaOverrideMode::AutoForProfile;
    } else if (javaChoice == "__manual__") {
        rec.javaOverrideMode = JavaOverrideMode::ManualPath;
        rec.javaPath = m_manualJavaEdit->text().trimmed();
    } else {
        rec.javaOverrideMode = JavaOverrideMode::ManualPath;
        rec.javaPath = javaChoice;
    }

    const QString bindChoice = m_bindCombo->currentData().toString();
    rec.bindAddress = (bindChoice == "custom") ? m_customBindEdit->text().trimmed() : bindChoice;
    if (rec.bindAddress.isEmpty()) rec.bindAddress = "127.0.0.1";
    rec.port = m_portSpin->value();
    rec.skinSyncEnabled = m_skinSyncChk && m_skinSyncChk->isChecked();
    rec.eulaAccepted = m_eulaAcceptChk->isChecked();
    rec.worldName = "world";

    if (mode == ServerCreationMode::FromProfile) {
        const QString pid = m_profileCombo->currentData().toString();
        if (const auto* prof = m_state->findTarget(pid)) {
            rec.sourceProfileId = prof->id;
            rec.sourceProfileName = prof->name;
        }
    } else if (mode == ServerCreationMode::FromWorld) {
        rec.importedWorldSource = m_worldInspection.sourcePath;
    }

    QString err;
    const QString sid = m_state->serverRepository().createServer(rec, &err);
    if (sid.isEmpty()) {
        QMessageBox::critical(this, "Failed Creating Server", err);
        return;
    }
    const auto* created = m_state->serverRepository().findById(sid);
    if (!created) {
        accept();
        return;
    }

    ServerPropertiesConfig props;
    props.motd = m_motdEdit->text().trimmed();
    props.serverPort = rec.port;
    props.serverIp = rec.bindAddress;
    props.maxPlayers = m_maxPlayersSpin->value();
    props.difficulty = m_difficultyCombo->currentText();
    props.gameMode = m_gameModeCombo->currentText();
    props.hardcore = m_hardcoreChk->isChecked();
    props.pvp = m_pvpChk->isChecked();
    props.viewDistance = m_viewDistSpin->value();
    props.simulationDistance = m_simDistSpin->value();
    props.onlineMode = m_onlineModeChk->isChecked();
    props.whiteList = m_whitelistChk->isChecked();
    props.levelName = rec.worldName;
    ServerConfigService::ensureInitialProperties(created->runtimeDir, props, true);

    if (rec.eulaAccepted) {
        ServerConfigService::writeEulaFile(created->runtimeDir, true);
    }

    // Execute transactional profile mod/config copy + dependency downloads (§18)
    if (mode == ServerCreationMode::FromProfile && !rec.sourceProfileId.isEmpty()) {
        const auto txnRes = m_state->serverCompatibilityService().executeServerInstallPlanSync(
            *created, m_currentPlan, m_state->isOfflineMode());
        if (!txnRes.ok) {
            QMessageBox::warning(this, "Server Content Transaction Failed",
                                 txnRes.errorMessage + (txnRes.rolledBack ? "\n\nPartial changes were rolled back cleanly." : ""));
        }
    } else if (mode == ServerCreationMode::FromWorld && m_worldInspection.valid) {
        QString cpErr;
        if (!ServerConfigService::copyWorldToServer(
                m_worldInspection.sourcePath, created->runtimeDir, rec.worldName, true, &cpErr)) {
            QMessageBox::warning(this, "World Import Warning", cpErr);
        }
    }

    m_createdId = sid;
    m_autoInstall = m_startInstallNowChk->isChecked();
    if (m_autoInstall) {
        QString instErr;
        if (!m_state->serverInstaller().startInstall(sid, m_state->isOfflineMode(), &instErr)) {
            QMessageBox::warning(this, "Server Install Could Not Start", instErr);
        }
    }
    accept();
}

} // namespace hiko
