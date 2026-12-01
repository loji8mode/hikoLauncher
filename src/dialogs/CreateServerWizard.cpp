#include "CreateServerWizard.h"
#include "SecondaryManagerDialogs.h"
#include "ServerModAnalysisDialog.h"
#include "../widgets/Badge.h"

#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>

namespace hiko {

CreateServerWizard::CreateServerWizard(AppState* state,
                                       int initialSourceIndex,
                                       const QString& presetInstanceOrWorld,
                                       QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Create Local Minecraft Server — Wizard");
    resize(700, 560);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto* hdr = new QHBoxLayout();
    m_stepTitle = new QLabel("Step 1 of 3 — Server Source & Minecraft Version", this);
    m_stepTitle->setObjectName("SectionTitle");
    hdr->addWidget(m_stepTitle);
    hdr->addStretch();
    hdr->addWidget(new Badge("GUI Prototype Wizard", BadgeTone::Pink, this));
    root->addLayout(hdr);

    m_stack = new QStackedWidget(this);

    // ---- Step 1: Source & Version ----
    auto* p1 = new QWidget(m_stack);
    auto* f1 = new QFormLayout(p1);
    f1->setSpacing(10);

    m_sourceCombo = new QComboBox(p1);
    m_sourceCombo->addItems({
        "New Vanilla Server",
        "New Modded Server (Forge / Fabric / NeoForge)",
        "From Existing Profile or Modpack (with Mod Analysis)",
        "From Existing Minecraft World (Safe Copy)",
        "Import Existing Server Directory"
    });
    m_sourceCombo->setCurrentIndex(qBound(0, initialSourceIndex, 4));

    m_nameEdit = new QLineEdit("My Local SMP Server", p1);

    m_sourceInstanceCombo = new QComboBox(p1);
    for (const auto& t : m_state->targets()) {
        m_sourceInstanceCombo->addItem(QString("%1  [%2 • %3 • %4 mods]")
                                           .arg(t.name, t.mcVersion, loaderName(t.loader))
                                           .arg(t.mods.size()),
                                       t.id);
    }
    if (m_sourceInstanceCombo->count() == 0) {
        m_sourceInstanceCombo->addItem("No profiles created yet", "");
    }
    if (!presetInstanceOrWorld.isEmpty()) {
        const int idx = m_sourceInstanceCombo->findText(presetInstanceOrWorld, Qt::MatchContains);
        if (idx >= 0) m_sourceInstanceCombo->setCurrentIndex(idx);
    }

    m_sourceWorldCombo = new QComboBox(p1);
    for (const auto& t : m_state->targets()) {
        for (const auto& w : t.worlds) {
            m_sourceWorldCombo->addItem(QString("%1 (%2 • %3) — Safe Copy").arg(w.name, t.name, t.mcVersion));
        }
    }
    if (m_sourceWorldCombo->count() == 0) {
        m_sourceWorldCombo->addItem("No local worlds found in profiles yet");
    }

    auto* impRow = new QHBoxLayout();
    m_importDirEdit = new QLineEdit(p1);
    m_importDirEdit->setPlaceholderText("Select existing Minecraft server directory...");
    auto* impBtn = new QPushButton("Browse...", p1);
    impRow->addWidget(m_importDirEdit, 1);
    impRow->addWidget(impBtn);
    connect(impBtn, &QPushButton::clicked, this, [this]() {
        const QString d = QFileDialog::getExistingDirectory(this, "Select Server Directory (Mock)");
        if (!d.isEmpty()) m_importDirEdit->setText(d);
    });

    m_mcVersionCombo = new QComboBox(p1);
    int addedReleases = 0;
    for (const auto& v : m_state->versionService().versions()) {
        if (v.category == VersionCategory::Release) {
            m_mcVersionCombo->addItem(v.id);
            if (++addedReleases >= 25) break;
        }
    }
    if (m_mcVersionCombo->count() == 0) {
        m_mcVersionCombo->addItems({"1.21.4", "1.21.1", "1.20.4", "1.20.1"});
    }

    m_loaderCombo = new QComboBox(p1);
    m_loaderCombo->addItems({"Vanilla", "Fabric", "Forge", "NeoForge"});
    if (initialSourceIndex == 1 || initialSourceIndex == 2) m_loaderCombo->setCurrentIndex(1);

    auto syncFromProfile = [this]() {
        const QString pid = m_sourceInstanceCombo->currentData().toString();
        if (const auto* prof = m_state->findTarget(pid)) {
            if (m_mcVersionCombo->findText(prof->mcVersion) < 0) {
                m_mcVersionCombo->insertItem(0, prof->mcVersion);
            }
            m_mcVersionCombo->setCurrentText(prof->mcVersion);
            m_loaderCombo->setCurrentText(loaderName(prof->loader));
        }
    };
    connect(m_sourceInstanceCombo, &QComboBox::currentIndexChanged, this, [syncFromProfile](int) { syncFromProfile(); });
    syncFromProfile();

    m_loaderVerEdit = new QLineEdit("", p1);
    m_loaderVerEdit->setPlaceholderText("Pending real loader metadata (Milestone 2.1)");

    auto* analysisRow = new QHBoxLayout();
    auto* importModsBtn = new QPushButton("Import Mods (Profile / Preset / Local JARs)...", p1);
    importModsBtn->setObjectName("PrimaryBtn");
    auto* analysisBtn = new QPushButton("Server Mod Analysis...", p1);
    analysisBtn->setObjectName("PinkBtn");
    analysisRow->addWidget(importModsBtn);
    analysisRow->addWidget(analysisBtn);
    analysisRow->addStretch();

    m_modAnalysisStatus = new QLabel("Select mods from an existing profile, preset, or local JAR files — client profiles are never modified.", p1);
    m_modAnalysisStatus->setObjectName("MutedText");
    m_modAnalysisStatus->setWordWrap(true);

    connect(importModsBtn, &QPushButton::clicked, this, [this]() {
        const QString profId = m_sourceInstanceCombo->currentData().toString();
        ServerModImportDialog dlg(m_state, ServerModImportDialog::FromProfile, profId, this);
        if (dlg.exec() == QDialog::Accepted) {
            m_stagedMods = dlg.selectedMods();
            m_modAnalysisStatus->setText(
                QString("%1 mod(s) staged for isolated server folder (original client profiles untouched).")
                    .arg(m_stagedMods.size()));
        }
    });
    connect(analysisBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = m_state->findTarget(m_sourceInstanceCombo->currentData().toString());
        ServerModAnalysisDialog dlg(prof ? prof->name : "Selected Profile", this);
        if (dlg.exec() == QDialog::Accepted) {
            m_modAnalysisStatus->setText(QString("%1 server mod(s) confirmed via analysis (client profile untouched).").arg(dlg.includedModCount()));
        }
    });

    f1->addRow("Creation Source:", m_sourceCombo);
    f1->addRow("Server Name:", m_nameEdit);
    f1->addRow("Source Profile:", m_sourceInstanceCombo);
    f1->addRow("Source World (Copied Safely):", m_sourceWorldCombo);
    f1->addRow("Import Directory:", impRow);
    f1->addRow("Minecraft Version:", m_mcVersionCombo);
    f1->addRow("Server Loader:", m_loaderCombo);
    f1->addRow("Loader Version:", m_loaderVerEdit);
    f1->addRow("Server Mods:", analysisRow);
    f1->addRow("", m_modAnalysisStatus);
    m_stack->addWidget(p1);

    // ---- Step 2: Hardware, Network & Properties ----
    auto* p2 = new QWidget(m_stack);
    auto* f2 = new QFormLayout(p2);
    f2->setSpacing(10);

    m_javaCombo = new QComboBox(p2);
    for (const auto& j : m_state->javaRuntimes()) {
        m_javaCombo->addItem(QString("%1 — %2").arg(j.version, j.path), j.path);
    }

    m_ramSpin = new QSpinBox(p2);
    m_ramSpin->setRange(1024, 12288);
    m_ramSpin->setSingleStep(512);
    m_ramSpin->setValue(4096);
    m_ramSpin->setSuffix(" MB");

    m_portSpin = new QSpinBox(p2);
    m_portSpin->setRange(1024, 65535);
    m_portSpin->setValue(25565 + m_state->servers().size());

    m_maxPlayersSpin = new QSpinBox(p2);
    m_maxPlayersSpin->setRange(1, 100);
    m_maxPlayersSpin->setValue(8);

    m_netModeCombo = new QComboBox(p2);
    m_netModeCombo->addItems({
        "Localhost (127.0.0.1 — this PC only)",
        QString("LAN (%1 — local network)").arg(m_state->systemInfo().localLanIp),
        QString("ZeroTier (%1)").arg(m_state->systemInfo().hasZeroTier ? "Optional — CLI detected" : "Optional — ZeroTier not installed")
    });
    m_netModeCombo->setCurrentIndex(1);

    m_motdEdit = new QLineEdit("Hosted with hikoLauncher", p2);
    m_difficultyCombo = new QComboBox(p2);
    m_difficultyCombo->addItems({"peaceful", "easy", "normal", "hard"});
    m_difficultyCombo->setCurrentIndex(2);

    m_onlineModeChk = new QCheckBox("online-mode=true (Require authenticated Microsoft accounts)", p2);
    m_onlineModeChk->setChecked(true);
    m_whitelistChk = new QCheckBox("Enable Whitelist (recommended for private LAN / ZeroTier servers)", p2);
    m_whitelistChk->setChecked(true);

    f2->addRow("Java Runtime:", m_javaCombo);
    f2->addRow("RAM Allocation:", m_ramSpin);
    f2->addRow("Server Port:", m_portSpin);
    f2->addRow("Maximum Players:", m_maxPlayersSpin);
    f2->addRow("Network Mode:", m_netModeCombo);
    f2->addRow("Server MOTD:", m_motdEdit);
    f2->addRow("Difficulty:", m_difficultyCombo);
    f2->addRow("Authentication:", m_onlineModeChk);
    f2->addRow("Access Control:", m_whitelistChk);
    m_stack->addWidget(p2);

    // ---- Step 3: EULA Review & Preparation Summary ----
    auto* p3 = new QWidget(m_stack);
    auto* v3 = new QVBoxLayout(p3);
    v3->setSpacing(10);

    auto* eulaCard = new QFrame(p3);
    eulaCard->setObjectName("BannerWarning");
    auto* el = new QVBoxLayout(eulaCard);
    el->addWidget(new QLabel("<b>Minecraft End User License Agreement (EULA) — Explicit Acceptance Required</b>", eulaCard));
    auto* eulaText = new QTextEdit(eulaCard);
    eulaText->setReadOnly(true);
    eulaText->setFixedHeight(110);
    eulaText->setPlainText(
        "By running a Minecraft dedicated server, you must review and explicitly accept the official Minecraft EULA:\n"
        "https://aka.ms/MinecraftEULA\n\n"
        "hikoLauncher NEVER automatically writes eula=true on your behalf. "
        "You must check the confirmation box below before server creation can proceed.");
    el->addWidget(eulaText);

    // NEVER pre-checked (§29)
    m_eulaAcceptChk = new QCheckBox("I have read and explicitly accept the Minecraft EULA (eula=true)", eulaCard);
    m_eulaAcceptChk->setChecked(false);
    el->addWidget(m_eulaAcceptChk);
    v3->addWidget(eulaCard);

    auto* sumCard = new QFrame(p3);
    sumCard->setObjectName("Card");
    auto* sl = new QVBoxLayout(sumCard);
    sl->addWidget(new QLabel("<b>Preparation Summary</b>", sumCard));
    m_summaryLbl = new QLabel(sumCard);
    m_summaryLbl->setWordWrap(true);
    m_summaryLbl->setObjectName("SecondaryText");
    sl->addWidget(m_summaryLbl);
    v3->addWidget(sumCard, 1);

    m_stack->addWidget(p3);
    root->addWidget(m_stack, 1);

    // Footer Navigation
    auto* footer = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    m_backBtn = new QPushButton("Back", this);
    m_nextBtn = new QPushButton("Next", this);
    m_nextBtn->setObjectName("PrimaryBtn");
    footer->addWidget(cancelBtn);
    footer->addStretch();
    footer->addWidget(m_backBtn);
    footer->addWidget(m_nextBtn);
    root->addLayout(footer);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_backBtn, &QPushButton::clicked, this, [this]() {
        if (m_stack->currentIndex() > 0) {
            m_stack->setCurrentIndex(m_stack->currentIndex() - 1);
            updateStepUi();
        }
    });
    connect(m_nextBtn, &QPushButton::clicked, this, [this]() {
        if (m_stack->currentIndex() < 2) {
            m_stack->setCurrentIndex(m_stack->currentIndex() + 1);
            updateSummary();
            updateStepUi();
        } else {
            if (!m_eulaAcceptChk->isChecked()) {
                QMessageBox::warning(this, "EULA Required",
                                     "You must explicitly accept the Minecraft EULA before creating a server.");
                return;
            }
            LocalServer srv;
            srv.name = m_nameEdit->text().trimmed().isEmpty() ? "New Local Server" : m_nameEdit->text().trimmed();
            srv.mcVersion = m_mcVersionCombo->currentText();
            srv.loader = static_cast<LoaderType>(m_loaderCombo->currentIndex());
            srv.loaderVersion = (srv.loader == LoaderType::Vanilla) ? "" : m_loaderVerEdit->text().trimmed();
            srv.status = ServerStatus::Stopped;
            srv.maxPlayers = m_maxPlayersSpin->value();
            srv.ramAllocatedMb = m_ramSpin->value();
            srv.port = m_portSpin->value();
            srv.networkMode = static_cast<NetworkMode>(m_netModeCombo->currentIndex());
            srv.address = (srv.networkMode == NetworkMode::Localhost)
                              ? "127.0.0.1"
                              : (srv.networkMode == NetworkMode::LAN ? m_state->systemInfo().localLanIp : "10.147.20.14");
            const auto* srcProf = m_state->findTarget(m_sourceInstanceCombo->currentData().toString());
            srv.associatedInstanceName = srcProf ? srcProf->name : "Custom";
            srv.worldName = m_sourceWorldCombo->currentText();
            srv.serverPath = "~/.local/share/hikoLauncher-dev/servers/" + srv.name.toLower().replace(' ', '-');
            srv.javaPath = m_javaCombo->currentData().toString();
            srv.motd = m_motdEdit->text();
            srv.difficulty = m_difficultyCombo->currentText();
            srv.onlineMode = m_onlineModeChk->isChecked();
            srv.whitelistEnabled = m_whitelistChk->isChecked();
            srv.serverMods = m_stagedMods;
            m_createdId = m_state->addServer(srv);
            accept();
        }
    });
    connect(m_eulaAcceptChk, &QCheckBox::toggled, this, &CreateServerWizard::updateStepUi);

    updateStepUi();
}

void CreateServerWizard::updateStepUi() {
    const int idx = m_stack->currentIndex();
    m_backBtn->setEnabled(idx > 0);
    if (idx == 0) {
        m_stepTitle->setText("Step 1 of 3 — Creation Source, Version & Loader");
        m_nextBtn->setText("Next: Resources && Network →");
        m_nextBtn->setEnabled(true);
    } else if (idx == 1) {
        m_stepTitle->setText("Step 2 of 3 — Java, Memory, Network & Server Properties");
        m_nextBtn->setText("Next: EULA && Summary →");
        m_nextBtn->setEnabled(true);
    } else {
        m_stepTitle->setText("Step 3 of 3 — EULA Acceptance & Preparation Summary");
        m_nextBtn->setText("Create Local Server (Mock)");
        m_nextBtn->setEnabled(m_eulaAcceptChk->isChecked());
    }
}

void CreateServerWizard::updateSummary() {
    m_summaryLbl->setText(
        QString("• Server Name: %1\n"
                "• Creation Source: %2\n"
                "• Minecraft %3 (%4 %5)\n"
                "• RAM Allocation: %6 MB  •  Port: %7  •  Max Players: %8\n"
                "• Network Mode: %9\n"
                "• Online-Mode: %10  •  Whitelist: %11\n"
                "• Note: Creates a mock local server entry in Milestone 1 (no real Java process or downloads).")
            .arg(m_nameEdit->text(),
                 m_sourceCombo->currentText(),
                 m_mcVersionCombo->currentText(),
                 m_loaderCombo->currentText(),
                 m_loaderVerEdit->text())
            .arg(m_ramSpin->value())
            .arg(m_portSpin->value())
            .arg(m_maxPlayersSpin->value())
            .arg(m_netModeCombo->currentText(),
                 m_onlineModeChk->isChecked() ? "Enabled" : "Offline-compatible",
                 m_whitelistChk->isChecked() ? "Enabled" : "Disabled"));
}

} // namespace hiko
