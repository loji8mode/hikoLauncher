#include "SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"
#include "../widgets/LogViewerWidget.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QTabWidget>
#include <QVBoxLayout>

namespace hiko {

// ---------------- UpdateDialog (§37) ----------------
UpdateDialog::UpdateDialog(bool startupMode, QWidget* parent)
    : QDialog(parent), m_startupMode(startupMode) {
    setWindowTitle(startupMode ? "hikoLauncher Update Available" : "Check for Updates");
    setMinimumWidth(520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(12);

    auto* hdr = new QHBoxLayout();
    auto* logo = new QLabel(this);
    logo->setPixmap(IconFactory::appLogoPixmap(42));
    auto* titleBox = new QVBoxLayout();
    auto* title = new QLabel("A newer version of hikoLauncher is available (Mock Preview)", this);
    title->setObjectName("SectionTitle");
    auto* ver = new QLabel("Current version: 0.1.0-gui  →  Available version: 0.2.0-preview (Stable)", this);
    ver->setObjectName("SecondaryText");
    titleBox->addWidget(title);
    titleBox->addWidget(ver);
    hdr->addWidget(logo);
    hdr->addLayout(titleBox, 1);
    hdr->addWidget(new Badge("GUI Mock", BadgeTone::Pink, this));
    root->addLayout(hdr);

    auto* notes = new QTextEdit(this);
    notes->setReadOnly(true);
    notes->setFixedHeight(140);
    notes->setPlainText(
        "Release Notes — hikoLauncher 0.2.0-preview (Simulated):\n"
        "• In-place startup update flow: updates complete before opening the main launcher window.\n"
        "• Checksum and detached signature verification stage before applying files.\n"
        "• Improved local server resource protection on 16 GB systems.\n"
        "• No actual files or executables are modified in this Milestone 1 GUI prototype.");
    root->addWidget(notes);

    m_stageLabel = new QLabel("Ready to simulate update flow. Choose Update Now or Skip / Postpone.", this);
    m_stageLabel->setObjectName("SecondaryText");
    m_stageLabel->setWordWrap(true);
    root->addWidget(m_stageLabel);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    root->addWidget(m_progress);

    auto* btnRow = new QHBoxLayout();
    m_failTestBtn = new QPushButton("Simulate Failure", this);
    m_skipBtn = new QPushButton(startupMode ? "Postpone && Open Launcher" : "Skip / Postpone", this);
    m_updateBtn = new QPushButton("Update Now (Mock)", this);
    m_updateBtn->setObjectName("PrimaryBtn");

    btnRow->addWidget(m_failTestBtn);
    btnRow->addStretch();
    btnRow->addWidget(m_skipBtn);
    btnRow->addWidget(m_updateBtn);
    root->addLayout(btnRow);

    m_timer.setInterval(260);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_step += 10;
        m_progress->setValue(qMin(100, m_step));
        if (m_step <= 40) {
            m_stageLabel->setText(QString("Downloading package (Mock)... %1% — 14.8 MB/s").arg(m_step));
        } else if (m_step <= 70) {
            m_stageLabel->setText("Verifying SHA-256 checksum & release signature (Mock)...");
        } else if (m_step < 100) {
            m_stageLabel->setText("Staging atomic installation (Mock)...");
        } else {
            m_timer.stop();
            m_stageLabel->setText("Update completed (Simulated)! Continuing directly into hikoLauncher...");
            m_updateBtn->setText("Continue to hikoLauncher");
            m_updateBtn->setEnabled(true);
            disconnect(m_updateBtn, nullptr, this, nullptr);
            connect(m_updateBtn, &QPushButton::clicked, this, &QDialog::accept);
        }
    });

    connect(m_updateBtn, &QPushButton::clicked, this, &UpdateDialog::startMockUpdate);
    connect(m_failTestBtn, &QPushButton::clicked, this, &UpdateDialog::simulateFailure);
    connect(m_skipBtn, &QPushButton::clicked, this, &QDialog::reject);
}

void UpdateDialog::startMockUpdate() {
    m_step = 0;
    m_progress->setValue(0);
    m_updateBtn->setEnabled(false);
    m_updateBtn->setText("Updating...");
    m_stageLabel->setText("Starting download (Mock)...");
    m_timer.start();
}

void UpdateDialog::simulateFailure() {
    m_timer.stop();
    m_stageLabel->setText("Update Failed (Simulated): Checksum verification mismatch on mirror. Click Retry or Postpone.");
    m_updateBtn->setEnabled(true);
    m_updateBtn->setText("Retry Update (Mock)");
}

// ---------------- CloseBehaviorDialog (§34) ----------------
CloseBehaviorDialog::CloseBehaviorDialog(int runningServers, bool trayAvailable, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Close hikoLauncher");
    setMinimumWidth(470);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(12);

    auto* title = new QLabel("How would you like to close hikoLauncher?", this);
    title->setObjectName("SectionTitle");
    root->addWidget(title);

    if (runningServers > 0) {
        auto* warn = new QFrame(this);
        warn->setObjectName("BannerWarning");
        auto* wl = new QVBoxLayout(warn);
        wl->setContentsMargins(12, 10, 12, 10);
        auto* lbl = new QLabel(
            QString("<b>%1 local Minecraft server(s) are currently running (Mock).</b><br>"
                    "• <b>Keep Running in Background:</b> Minimizes to the system tray and keeps local servers online.<br>"
                    "• <b>Close Completely:</b> Gracefully stops all running local servers, saves launcher state, and exits.")
                .arg(runningServers),
            warn);
        lbl->setWordWrap(true);
        wl->addWidget(lbl);
        root->addWidget(warn);
    } else {
        auto* info = new QLabel(
            trayAvailable
                ? "You can keep hikoLauncher running in the system tray for quick access, or close it completely."
                : "No system tray was detected on this desktop session. Closing completely will save launcher state and exit.",
            this);
        info->setObjectName("SecondaryText");
        info->setWordWrap(true);
        root->addWidget(info);
    }

    m_rememberCheck = new QCheckBox("Remember my choice in Settings -> General", this);
    root->addWidget(m_rememberCheck);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* closeBtn = new QPushButton(runningServers > 0 ? "Stop Servers && Exit" : "Close Completely", this);
    closeBtn->setObjectName("DangerBtn");
    auto* bgBtn = new QPushButton("Keep Running in Background", this);
    bgBtn->setObjectName("PrimaryBtn");

    btns->addWidget(cancelBtn);
    btns->addStretch();
    btns->addWidget(closeBtn);
    btns->addWidget(bgBtn);
    root->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, this, [this]() {
        m_choice = CancelChoice;
        reject();
    });
    connect(bgBtn, &QPushButton::clicked, this, [this]() {
        m_choice = KeepBackgroundChoice;
        accept();
    });
    connect(closeBtn, &QPushButton::clicked, this, [this]() {
        m_choice = CloseCompletelyChoice;
        accept();
    });
}

// ---------------- ResourceRefusalDialog (§33) ----------------
ResourceRefusalDialog::ResourceRefusalDialog(const QString& serverName,
                                             const QString& reason,
                                             const SystemProbeInfo& sys,
                                             int runningServers,
                                             int runningRamMb,
                                             QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Server Start Refused — Resource Protection");
    setMinimumWidth(490);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(12);

    auto* banner = new QFrame(this);
    banner->setObjectName("BannerError");
    auto* bl = new QVBoxLayout(banner);
    bl->setContentsMargins(12, 10, 12, 10);
    auto* hdr = new QLabel(QString("Cannot start '%1' right now").arg(serverName), banner);
    hdr->setObjectName("SectionTitle");
    auto* msg = new QLabel(reason, banner);
    msg->setWordWrap(true);
    bl->addWidget(hdr);
    bl->addWidget(msg);
    root->addWidget(banner);

    auto* stats = new QLabel(
        QString("System Snapshot (Read-Only Probe):\n"
                "• CPU: %1 (%2 threads)\n"
                "• System RAM: %3 MB total / %4 MB currently available\n"
                "• Active Local Servers: %5 (%6 MB allocated)")
            .arg(sys.cpuModel)
            .arg(sys.cpuCores)
            .arg(sys.totalRamMb)
            .arg(sys.availableRamMb)
            .arg(runningServers)
            .arg(runningRamMb),
        this);
    stats->setObjectName("SecondaryText");
    root->addWidget(stats);

    auto* row = new QHBoxLayout();
    auto* policyBtn = new QPushButton("Open Resource Policy Settings", this);
    auto* okBtn = new QPushButton("Understood", this);
    okBtn->setObjectName("PrimaryBtn");
    row->addWidget(policyBtn);
    row->addStretch();
    row->addWidget(okBtn);
    root->addLayout(row);

    connect(policyBtn, &QPushButton::clicked, this, [this]() {
        emit openPolicySettingsRequested();
        accept();
    });
    connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
}

// ---------------- BackupRestoreDialog (§36) ----------------
BackupRestoreDialog::BackupRestoreDialog(const BackupItem& backup, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Restore Backup — Preview & Confirmation");
    setMinimumWidth(520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(12);

    auto* title = new QLabel("Review Backup Restoration Preview", this);
    title->setObjectName("SectionTitle");
    root->addWidget(title);

    auto* details = new QFrame(this);
    details->setObjectName("Card");
    auto* dl = new QVBoxLayout(details);
    dl->addWidget(new QLabel(QString("<b>Archive:</b> %1").arg(backup.name), details));
    dl->addWidget(new QLabel(QString("<b>Target Type:</b> %1").arg(backup.targetType), details));
    dl->addWidget(new QLabel(QString("<b>Target:</b> %1").arg(backup.targetName), details));
    dl->addWidget(new QLabel(QString("<b>Created:</b> %1  •  <b>Size:</b> %2").arg(backup.createdAt, backup.sizeText), details));
    dl->addWidget(new QLabel(QString("<b>Path:</b> %1").arg(backup.filePath), details));
    root->addWidget(details);

    auto* warn = new QFrame(this);
    warn->setObjectName("BannerWarning");
    auto* wl = new QVBoxLayout(warn);
    auto* wLbl = new QLabel(
        "Restoring will replace files in the target directory. hikoLauncher automatically creates a safety rollback snapshot before overwriting real user data. (Mock preview — no files will be touched.)",
        warn);
    wLbl->setWordWrap(true);
    wl->addWidget(wLbl);
    root->addWidget(warn);

    auto* confirmChk = new QCheckBox("I have reviewed the restore target and confirm overwriting existing data (Mock)", this);
    root->addWidget(confirmChk);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* restoreBtn = new QPushButton("Restore Backup (Mock)", this);
    restoreBtn->setObjectName("DangerBtn");
    restoreBtn->setEnabled(false);

    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(restoreBtn);
    root->addLayout(btns);

    connect(confirmChk, &QCheckBox::toggled, restoreBtn, &QPushButton::setEnabled);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(restoreBtn, &QPushButton::clicked, this, &QDialog::accept);
}

// ---------------- CreateBackupDialog (§36) ----------------
CreateBackupDialog::CreateBackupDialog(AppState* state, const QString& defaultTarget, QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Create Backup (Mock)");
    setMinimumWidth(460);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(10);

    auto* title = new QLabel("Create New Backup Snapshot", this);
    title->setObjectName("SectionTitle");
    root->addWidget(title);

    m_typeCombo = new QComboBox(this);
    m_typeCombo->addItems({"Instance", "World", "Local Server", "Launcher Config"});

    m_targetCombo = new QComboBox(this);
    auto populateTargets = [this, defaultTarget]() {
        m_targetCombo->clear();
        const QString t = m_typeCombo->currentText();
        if (t == "Instance") {
            for (const auto& x : m_state->targets())
                if (x.isInstance) m_targetCombo->addItem(x.name);
        } else if (t == "World") {
            m_targetCombo->addItems({"Sakura Valley (Sakura Survival 1.21.4)", "Redstone Workshop", "Autumn Homestead"});
        } else if (t == "Local Server") {
            for (const auto& s : m_state->servers()) m_targetCombo->addItem(s.name);
        } else {
            m_targetCombo->addItem("Global Settings, Templates & Providers");
        }
        if (!defaultTarget.isEmpty()) {
            const int idx = m_targetCombo->findText(defaultTarget, Qt::MatchContains);
            if (idx >= 0) m_targetCombo->setCurrentIndex(idx);
        }
    };
    connect(m_typeCombo, &QComboBox::currentIndexChanged, this, populateTargets);
    populateTargets();

    m_nameEdit = new QLineEdit(QString("Backup_%1.tar.zst").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd_HHmm")), this);
    m_notesEdit = new QLineEdit(this);
    m_notesEdit->setPlaceholderText("Optional description (e.g., before updating mods)...");

    root->addWidget(new QLabel("Backup Category:", this));
    root->addWidget(m_typeCombo);
    root->addWidget(new QLabel("Target:", this));
    root->addWidget(m_targetCombo);
    root->addWidget(new QLabel("Archive Name:", this));
    root->addWidget(m_nameEdit);
    root->addWidget(new QLabel("Notes:", this));
    root->addWidget(m_notesEdit);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* createBtn = new QPushButton("Create Backup (Mock)", this);
    createBtn->setObjectName("PrimaryBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(createBtn);
    root->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(createBtn, &QPushButton::clicked, this, [this]() {
        m_result.name = m_nameEdit->text().trimmed().isEmpty() ? "Manual_Backup.tar.zst" : m_nameEdit->text().trimmed();
        m_result.targetType = m_typeCombo->currentText();
        m_result.targetName = m_targetCombo->currentText();
        m_result.sizeText = "124.5 MB (Mock)";
        m_result.filePath = "~/.local/share/hikoLauncher-dev/backups/" + m_result.name;
        m_result.notes = m_notesEdit->text().trimmed();
        m_result.automatic = false;
        accept();
    });
}

// ---------------- DiagnosticsDialog (§38) ----------------
DiagnosticsDialog::DiagnosticsDialog(AppState* state, QWidget* parent) : QDialog(parent) {
    setWindowTitle("hikoLauncher — Logs & Diagnostics");
    resize(860, 560);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Logs & Deterministic Diagnostics", this);
    title->setObjectName("SectionTitle");
    auto* sub = new QLabel("Routine technical details remain here without interrupting gameplay. No AI diagnostics.", this);
    sub->setObjectName("MutedText");
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(sub);
    root->addLayout(hdr);

    auto* tabs = new QTabWidget(this);

    auto* allViewer = new LogViewerWidget("", "~/.local/share/hikoLauncher-dev/logs/launcher.log", tabs);
    allViewer->setEntries(state->logs());
    tabs->addTab(allViewer, "All Launcher Logs");

    auto* mcViewer = new LogViewerWidget("Minecraft", "~/.local/share/hikoLauncher-dev/logs/minecraft-latest.log", tabs);
    mcViewer->setEntries(state->logs());
    tabs->addTab(mcViewer, "Minecraft Logs");

    auto* srvViewer = new LogViewerWidget("Server", "~/.local/share/hikoLauncher-dev/logs/server-latest.log", tabs);
    srvViewer->setEntries(state->logs());
    tabs->addTab(srvViewer, "Server Logs");

    auto* dlViewer = new LogViewerWidget("Downloader", "~/.local/share/hikoLauncher-dev/logs/downloader.log", tabs);
    dlViewer->setEntries(state->logs());
    tabs->addTab(dlViewer, "Download / Install Failures");

    // Diagnostic report tab
    auto* reportTab = new QWidget(tabs);
    auto* rLay = new QVBoxLayout(reportTab);
    auto* reportText = new QTextEdit(reportTab);
    reportText->setReadOnly(true);
    const auto& sys = state->systemInfo();
    reportText->setPlainText(
        QString("hikoLauncher Diagnostic Report (GUI Prototype v0.1.0)\n"
                "====================================================\n"
                "OS: Linux (Arch Linux / X11)\n"
                "CPU: %1 (%2 threads)\n"
                "Memory: %3 MB total / %4 MB available\n"
                "Detected Java Runtimes: %5\n"
                "GameMode Available: %6\n"
                "MangoHud Available: %7\n"
                "ZeroTier CLI Available: %8\n"
                "Isolated Dev Data Dir: %9\n"
                "Active Launch Target: %10\n"
                "Running Local Servers (Mock): %11\n"
                "Backend Status: GUI Prototype (Prism Launcher integration planned)\n")
            .arg(sys.cpuModel)
            .arg(sys.cpuCores)
            .arg(sys.totalRamMb)
            .arg(sys.availableRamMb)
            .arg(state->javaRuntimes().size())
            .arg(sys.hasGameMode ? "Yes" : "No")
            .arg(sys.hasMangoHud ? "Yes" : "No")
            .arg(sys.hasZeroTier ? "Yes" : "No")
            .arg(state->settings().dataDir)
            .arg(state->selectedTarget() ? state->selectedTarget()->name : "None")
            .arg(state->runningServerCount()));
    rLay->addWidget(reportText);
    tabs->addTab(reportTab, "Diagnostic Report");

    root->addWidget(tabs, 1);

    auto* footer = new QHBoxLayout();
    auto* closeBtn = new QPushButton("Close", this);
    footer->addStretch();
    footer->addWidget(closeBtn);
    root->addLayout(footer);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

} // namespace hiko
