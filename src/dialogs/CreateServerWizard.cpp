#include "CreateServerWizard.h"

#include "../core/ServerConfigService.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QVBoxLayout>

namespace hiko {

CreateServerWizard::CreateServerWizard(AppState* state,
                                       int initialSourceIndex,
                                       const QString& presetInstanceOrWorld,
                                       QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Create Dedicated Local Server");
    setMinimumSize(780, 620);
    resize(840, 680);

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
    m_modeCombo->addItem("Create from Existing Client Profile", static_cast<int>(ServerCreationMode::FromProfile));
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

    // --- Profile Copy Panel (Mode: FromProfile, §11B) ---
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
        "Selected mods and configs are deep-copied into the independent server directory. "
        "Your source client profile is NEVER modified. Client-only rendering mods, shaders, resource packs, "
        "credentials, options.txt, and unrelated saves are excluded. Review checked items carefully "
        "(full automatic server-side mod filtering is planned for Milestone 4.1).", m_profilePanel);
    m_profileCopyNotice->setWordWrap(true);
    m_profileCopyNotice->setObjectName("SecondaryText");
    ppLay->addWidget(m_profileCopyNotice);

    auto* listsRow = new QHBoxLayout();
    listsRow->setSpacing(10);
    auto* modCol = new QVBoxLayout();
    modCol->addWidget(new QLabel("Mods to Copy (Client-only unchecked by default):", m_profilePanel));
    m_profileModsList = new QListWidget(m_profilePanel);
    m_profileModsList->setMinimumHeight(140);
    modCol->addWidget(m_profileModsList);

    auto* cfgCol = new QVBoxLayout();
    cfgCol->addWidget(new QLabel("Configs to Copy (Optional):", m_profilePanel));
    m_profileConfigsList = new QListWidget(m_profilePanel);
    m_profileConfigsList->setMinimumHeight(140);
    cfgCol->addWidget(m_profileConfigsList);

    listsRow->addLayout(modCol, 3);
    listsRow->addLayout(cfgCol, 2);
    ppLay->addLayout(listsRow);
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

    auto* portRow = new QWidget(netCard);
    auto* ph = new QHBoxLayout(portRow);
    ph->setContentsMargins(0, 0, 0, 0);
    m_portSpin = new QSpinBox(portRow);
    m_portSpin->setRange(1024, 65535);
    m_portSpin->setValue(25565);
    m_portStatusLbl = new QLabel(portRow);
    m_portStatusLbl->setObjectName("SecondaryText");
    ph->addWidget(m_portSpin);
    ph->addWidget(m_portStatusLbl, 1);
    nf->addRow("Server Port:", portRow);

    m_motdEdit = new QLineEdit("A hikoLauncher local Minecraft server", netCard);
    nf->addRow("Server MOTD:", m_motdEdit);

    auto* gpRow = new QWidget(netCard);
    auto* gph = new QHBoxLayout(gpRow);
    gph->setContentsMargins(0, 0, 0, 0);
    gph->setSpacing(8);
    m_maxPlayersSpin = new QSpinBox(gpRow); m_maxPlayersSpin->setRange(1, 200); m_maxPlayersSpin->setValue(10);
    m_difficultyCombo = new QComboBox(gpRow); m_difficultyCombo->addItems({"peaceful", "easy", "normal", "hard"}); m_difficultyCombo->setCurrentText("normal");
    m_gameModeCombo = new QComboBox(gpRow); m_gameModeCombo->addItems({"survival", "creative", "adventure", "spectator"});
    gph->addWidget(new QLabel("Max Players:", gpRow)); gph->addWidget(m_maxPlayersSpin);
    gph->addWidget(new QLabel("Difficulty:", gpRow)); gph->addWidget(m_difficultyCombo);
    gph->addWidget(new QLabel("Mode:", gpRow)); gph->addWidget(m_gameModeCombo);
    nf->addRow("Gameplay:", gpRow);

    auto* distRow = new QWidget(netCard);
    auto* dh = new QHBoxLayout(distRow);
    dh->setContentsMargins(0, 0, 0, 0);
    dh->setSpacing(8);
    m_viewDistSpin = new QSpinBox(distRow); m_viewDistSpin->setRange(3, 32); m_viewDistSpin->setValue(10);
    m_simDistSpin = new QSpinBox(distRow); m_simDistSpin->setRange(3, 32); m_simDistSpin->setValue(8);
    m_pvpChk = new QCheckBox("PvP", distRow); m_pvpChk->setChecked(true);
    m_hardcoreChk = new QCheckBox("Hardcore", distRow);
    m_whitelistChk = new QCheckBox("Whitelist", distRow);
    dh->addWidget(new QLabel("View Dist:", distRow)); dh->addWidget(m_viewDistSpin);
    dh->addWidget(new QLabel("Sim Dist:", distRow)); dh->addWidget(m_simDistSpin);
    dh->addWidget(m_pvpChk); dh->addWidget(m_hardcoreChk); dh->addWidget(m_whitelistChk);
    dh->addStretch();
    nf->addRow("World & Rules:", distRow);

    m_onlineModeChk = new QCheckBox("Online Mode (Verify official Minecraft accounts — recommended default)", netCard);
    m_onlineModeChk->setChecked(true);
    nf->addRow("Authentication:", m_onlineModeChk);

    m_offlineWarnLbl = new QLabel(
        "WARNING: Disabling online-mode removes Minecraft account authentication. "
        "Only use for private loopback/LAN sessions with local offline accounts — never expose unauthenticated servers publicly.",
        netCard);
    m_offlineWarnLbl->setWordWrap(true);
    m_offlineWarnLbl->setStyleSheet("color: #F59E0B; font-size: 11px;");
    m_offlineWarnLbl->setVisible(false);
    nf->addRow("", m_offlineWarnLbl);

    s2Lay->addWidget(netCard);
    s2Lay->addStretch();
    s2Scroll->setWidget(s2);
    m_stack->addWidget(s2Scroll);

    // ================= STEP 3: Explicit Minecraft EULA & Summary (§14) =================
    auto* s3 = new QWidget(this);
    auto* s3Lay = new QVBoxLayout(s3);
    s3Lay->setContentsMargins(2, 2, 2, 2);
    s3Lay->setSpacing(12);

    auto* eulaCard = new QFrame(s3);
    eulaCard->setObjectName("Card");
    auto* el = new QVBoxLayout(eulaCard);
    el->setContentsMargins(14, 12, 14, 12);
    el->setSpacing(8);
    auto* eTitle = new QLabel("Official Minecraft End User License Agreement (EULA)", eulaCard);
    eTitle->setObjectName("SectionTitle");
    auto* eText = new QLabel(
        QString("Running a Minecraft dedicated server requires your explicit agreement to Mojang's official Minecraft EULA:<br>"
                "<a style=\"color:#10B981; text-decoration:underline; font-weight:600;\" href=\"%1\">%1</a><br><br>"
                "hikoLauncher will <b>never</b> silently write <code>eula=true</code> on your behalf. "
                "You may create and install the server now without accepting, and accept the EULA later before starting it.")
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
    auto* sumTitle = new QLabel("Server Installation Summary", sumCard);
    sumTitle->setObjectName("SectionTitle");
    m_summaryLbl = new QLabel(sumCard);
    m_summaryLbl->setWordWrap(true);
    m_startInstallNowChk = new QCheckBox("Download and install official dedicated server files immediately after creation", sumCard);
    m_startInstallNowChk->setChecked(true);
    sl->addWidget(sumTitle);
    sl->addWidget(m_summaryLbl);
    sl->addWidget(m_startInstallNowChk);
    s3Lay->addWidget(sumCard);
    s3Lay->addStretch();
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
        const QString dir = QFileDialog::getExistingDirectory(this, "Select Minecraft World Folder");
        if (!dir.isEmpty()) m_worldPathEdit->setText(dir);
    });
    connect(browseZipBtn, &QPushButton::clicked, this, [this]() {
        const QString file = QFileDialog::getOpenFileName(this, "Select World Archive (.zip)", {}, "ZIP Archives (*.zip)");
        if (!file.isEmpty()) m_worldPathEdit->setText(file);
    });
    connect(m_javaCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const bool isMan = m_javaCombo->currentData().toString() == "__manual__";
        m_manualJavaEdit->setEnabled(isMan);
        m_browseJavaBtn->setEnabled(isMan);
    });
    connect(m_browseJavaBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Select Java Executable");
        if (!p.isEmpty()) m_manualJavaEdit->setText(p);
    });
    connect(m_minRamSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        if (m_maxRamSpin->value() < v) m_maxRamSpin->setValue(v);
        updateRamAndPortHints();
    });
    connect(m_maxRamSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) { updateRamAndPortHints(); });
    connect(m_bindCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        m_customBindEdit->setVisible(m_bindCombo->currentData().toString() == "custom");
        updateRamAndPortHints();
    });
    connect(m_customBindEdit, &QLineEdit::textChanged, this, &CreateServerWizard::updateRamAndPortHints);
    connect(m_portSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) { updateRamAndPortHints(); });
    connect(m_onlineModeChk, &QCheckBox::toggled, this, [this](bool on) { m_offlineWarnLbl->setVisible(!on); });
    connect(m_eulaAcceptChk, &QCheckBox::toggled, this, &CreateServerWizard::updateSummary);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_backBtn, &QPushButton::clicked, this, [this]() {
        if (m_stack->currentIndex() > 0) {
            m_stack->setCurrentIndex(m_stack->currentIndex() - 1);
            updateStepUi();
        }
    });
    connect(m_nextBtn, &QPushButton::clicked, this, [this]() {
        if (m_stack->currentIndex() == 0) {
            if (m_nameEdit->text().trimmed().isEmpty()) {
                QMessageBox::warning(this, "Missing Server Name", "Please enter a name for the server.");
                return;
            }
            const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
            if (mode == ServerCreationMode::FromWorld) {
                if (!m_worldInspection.valid) {
                    QMessageBox::warning(this, "Invalid World Source",
                                         m_worldInspection.errorMessage.isEmpty()
                                             ? "Please select a valid Minecraft world folder or .zip archive."
                                             : m_worldInspection.errorMessage);
                    return;
                }
                if (m_worldInspection.isUnsafeDowngrade && !m_confirmDowngradeChk->isChecked()) {
                    QMessageBox::warning(this, "Unsafe World Downgrade Blocked",
                                         "The selected world is from a newer Minecraft version than the target server. "
                                         "Select a matching/newer Minecraft version or explicitly confirm the risk checkbox.");
                    return;
                }
            }
            m_stack->setCurrentIndex(1);
            updateRamAndPortHints();
            updateStepUi();
        } else if (m_stack->currentIndex() == 1) {
            m_stack->setCurrentIndex(2);
            updateSummary();
            updateStepUi();
        } else {
            createAndFinish();
        }
    });

    // Apply initial mode & preset selection cleanly (compatible with HomePlayPage & InstanceVersionEditorDialog)
    if (initialSourceIndex == 1 || initialSourceIndex == 2) {
        selectCreationMode(ServerCreationMode::FromProfile);
        if (!presetInstanceOrWorld.isEmpty()) {
            for (int i = 0; i < m_profileCombo->count(); ++i) {
                if (m_profileCombo->itemText(i).contains(presetInstanceOrWorld, Qt::CaseInsensitive)) {
                    m_profileCombo->setCurrentIndex(i);
                    break;
                }
            }
        }
    } else if (initialSourceIndex >= 3) {
        selectCreationMode(ServerCreationMode::FromWorld);
        if (!presetInstanceOrWorld.isEmpty()) m_worldPathEdit->setText(presetInstanceOrWorld);
    } else {
        selectCreationMode(ServerCreationMode::FromScratch);
    }

    onVersionOrLoaderChanged();
    updateRamAndPortHints();
    updateStepUi();
}

void CreateServerWizard::setCurrentStep(int step) {
    m_stack->setCurrentIndex(qBound(0, step, m_stack->count() - 1));
    if (m_stack->currentIndex() == 1) updateRamAndPortHints();
    if (m_stack->currentIndex() == 2) updateSummary();
    updateStepUi();
}

void CreateServerWizard::selectCreationMode(ServerCreationMode mode) {
    for (int i = 0; i < m_modeCombo->count(); ++i) {
        if (m_modeCombo->itemData(i).toInt() == static_cast<int>(mode)) {
            m_modeCombo->setCurrentIndex(i);
            onModeChanged(i);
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
        for (const QString& w : savesDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString wp = savesDir.filePath(w);
            if (QFileInfo::exists(wp + "/level.dat")) {
                m_profileWorldCombo->addItem(QString("%1  (from profile '%2' — MC %3)").arg(w, p.name, p.mcVersion), wp);
            }
        }
    }
}

void CreateServerWizard::populateJavaRuntimes() {
    m_javaCombo->clear();
    m_javaCombo->addItem("Automatic (Select compatible installed Java for Minecraft version)", "__auto__");
    for (const auto& rt : m_state->javaRuntimes()) {
        if (!rt.verified) continue;
        m_javaCombo->addItem(QString("Java %1 (%2) — %3").arg(rt.majorVersion).arg(rt.version, rt.path), rt.path);
    }
    m_javaCombo->addItem("Manual Java Executable Path...", "__manual__");
    m_manualJavaEdit->setEnabled(false);
    m_browseJavaBtn->setEnabled(false);
}

void CreateServerWizard::onModeChanged(int) {
    const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
    m_profilePanel->setVisible(mode == ServerCreationMode::FromProfile);
    m_worldPanel->setVisible(mode == ServerCreationMode::FromWorld);
    if (mode == ServerCreationMode::FromProfile) {
        onProfileSelectionChanged(m_profileCombo->currentIndex());
    } else if (mode == ServerCreationMode::FromWorld) {
        inspectSelectedWorld();
    }
}

void CreateServerWizard::onProfileSelectionChanged(int idx) {
    const QString pid = m_profileCombo->itemData(idx).toString();
    const auto* prof = m_state->findTarget(pid);
    if (!prof) {
        m_profileModsList->clear();
        m_profileConfigsList->clear();
        return;
    }

    m_nameEdit->setText(prof->name + " Server");
    const int mvIdx = m_mcVersionCombo->findData(prof->mcVersion);
    if (mvIdx >= 0) m_mcVersionCombo->setCurrentIndex(mvIdx);
    const int lIdx = m_loaderCombo->findData(static_cast<int>(prof->loader));
    if (lIdx >= 0) m_loaderCombo->setCurrentIndex(lIdx);
    if (!prof->loaderVersion.isEmpty()) {
        m_loaderVerCombo->setCurrentText(prof->loaderVersion);
    }
    refreshProfileCopyLists(pid);
}

void CreateServerWizard::refreshProfileCopyLists(const QString& profileId) {
    m_profileModsList->clear();
    m_profileConfigsList->clear();
    const auto* prof = m_state->findTarget(profileId);
    if (!prof) return;

    auto snap = m_state->installedContentService().snapshot(profileId);
    if (!snap.loaded) {
        snap = m_state->installedContentService().refreshProfileSync(profileId, false);
    }
    const auto cands = ServerConfigService::analyzeProfileModsForServerCopy(snap.mods);
    for (const auto& c : cands) {
        const QString tag = (c.hint == ProfileModServerSideHint::LikelyClientOnly) ? "[Client-Only Warning]" : "[Review]";
        auto* it = new QListWidgetItem(QString("%1  %2  (%3)").arg(tag, c.displayName, c.version), m_profileModsList);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(c.selectedByDefault ? Qt::Checked : Qt::Unchecked);
        it->setData(Qt::UserRole, c.relativePath);
        it->setToolTip(c.reason);
    }
    if (cands.isEmpty()) {
        auto* none = new QListWidgetItem("No mods installed in this client profile", m_profileModsList);
        none->setFlags(Qt::NoItemFlags);
    }

    const QStringList cfgs = ServerConfigService::listCopyableProfileConfigs(prof->gameDir);
    for (const QString& rel : cfgs) {
        auto* it = new QListWidgetItem(rel, m_profileConfigsList);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(Qt::Checked);
        it->setData(Qt::UserRole, rel);
    }
    if (cfgs.isEmpty()) {
        auto* none = new QListWidgetItem("No copyable mod config files found", m_profileConfigsList);
        none->setFlags(Qt::NoItemFlags);
    }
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
    if (static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt()) == ServerCreationMode::FromWorld) {
        inspectSelectedWorld();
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
        "Step 1 of 3 — Server Source, Minecraft Version & Loader",
        "Step 2 of 3 — Java, Memory, Network Binding & Initial Settings",
        "Step 3 of 3 — Official Minecraft EULA & Installation Summary"
    };
    m_stepTitle->setText(titles.value(idx));
    m_backBtn->setEnabled(idx > 0);
    m_nextBtn->setText(idx == 2 ? "Create Dedicated Server" : "Next →");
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

    QString srcLine = "Fresh dedicated server";
    if (mode == ServerCreationMode::FromProfile) {
        int modCnt = 0, cfgCnt = 0;
        for (int i = 0; i < m_profileModsList->count(); ++i)
            if (m_profileModsList->item(i)->checkState() == Qt::Checked) ++modCnt;
        for (int i = 0; i < m_profileConfigsList->count(); ++i)
            if (m_profileConfigsList->item(i)->checkState() == Qt::Checked) ++cfgCnt;
        srcLine = QString("Independent copy from profile '%1' (%2 mod(s), %3 config(s) selected)")
                      .arg(m_profileCombo->currentText()).arg(modCnt).arg(cfgCnt);
    } else if (mode == ServerCreationMode::FromWorld) {
        srcLine = QString("Independent copy of world '%1' (%2)").arg(m_worldInspection.levelName, m_worldInspection.sourcePath);
    }

    m_summaryLbl->setText(
        QString("• Name: %1\n"
                "• Source: %2\n"
                "• Version & Loader: Minecraft %3 • %4 (%5)\n"
                "• RAM: %6 – %7 MiB  |  Java: %8\n"
                "• Address: %9:%10  |  Online Authentication: %11\n"
                "• Minecraft EULA: %12")
            .arg(m_nameEdit->text().trimmed(), srcLine, mcVer, loaderName(loader), lVer)
            .arg(m_minRamSpin->value()).arg(m_maxRamSpin->value())
            .arg(m_javaCombo->currentText(), ip).arg(m_portSpin->value())
            .arg(m_onlineModeChk->isChecked() ? "Enabled (Authenticated)" : "Disabled (Private Local/Offline Only)")
            .arg(m_eulaAcceptChk->isChecked() ? "Explicitly accepted" : "Not yet accepted (prompt required before first launch)"));
}

void CreateServerWizard::createAndFinish() {
    const auto mode = static_cast<ServerCreationMode>(m_modeCombo->currentData().toInt());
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

    // Write initial server.properties cleanly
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

    // Only write eula=true when explicitly accepted by the user (§14)
    if (rec.eulaAccepted) {
        ServerConfigService::writeEulaFile(created->runtimeDir, true);
    }

    // Copy selected profile mods/configs OR copy selected world (strictly isolated, zero symlinks!)
    if (mode == ServerCreationMode::FromProfile && !rec.sourceProfileId.isEmpty()) {
        if (const auto* prof = m_state->findTarget(rec.sourceProfileId)) {
            QStringList selMods, selCfgs;
            for (int i = 0; i < m_profileModsList->count(); ++i) {
                if (m_profileModsList->item(i)->checkState() == Qt::Checked) {
                    const QString r = m_profileModsList->item(i)->data(Qt::UserRole).toString();
                    if (!r.isEmpty()) selMods << r;
                }
            }
            for (int i = 0; i < m_profileConfigsList->count(); ++i) {
                if (m_profileConfigsList->item(i)->checkState() == Qt::Checked) {
                    const QString r = m_profileConfigsList->item(i)->data(Qt::UserRole).toString();
                    if (!r.isEmpty()) selCfgs << r;
                }
            }
            QString cpErr;
            if (!ServerConfigService::copySelectedProfileContentToServer(
                    prof->gameDir, created->runtimeDir, selMods, selCfgs, nullptr, &cpErr)) {
                QMessageBox::warning(this, "Partial Copy Warning", cpErr);
            }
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
