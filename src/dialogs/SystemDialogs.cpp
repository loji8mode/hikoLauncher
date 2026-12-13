#include "SystemDialogs.h"
#include "../widgets/LogViewerWidget.h"

#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QSysInfo>
#include <QTabWidget>
#include <QVBoxLayout>

namespace hiko {

// ---------------- CloseBehaviorDialog ----------------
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
            QString("<b>%1 local Minecraft server(s) are currently running.</b><br>"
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

// ---------------- ResourceRefusalDialog ----------------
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

// ---------------- DiagnosticsDialog ----------------
DiagnosticsDialog::DiagnosticsDialog(AppState* state, QWidget* parent) : QDialog(parent) {
    setWindowTitle("hikoLauncher — Logs & Diagnostics");
    resize(860, 560);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Logs & Diagnostics", this);
    title->setObjectName("SectionTitle");
    auto* sub = new QLabel("Routine technical details remain here without interrupting gameplay.", this);
    sub->setObjectName("MutedText");
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(sub);
    root->addLayout(hdr);

    auto* tabs = new QTabWidget(this);
    const QString logsDir = state->dataPaths().logsDir();

    auto* allViewer = new LogViewerWidget("", logsDir + "/launcher.log", tabs);
    allViewer->setEntries(state->logs());
    tabs->addTab(allViewer, "All Launcher Logs");

    auto* mcViewer = new LogViewerWidget("Minecraft", logsDir + "/minecraft-latest.log", tabs);
    mcViewer->setEntries(state->logs());
    tabs->addTab(mcViewer, "Minecraft Logs");

    auto* srvViewer = new LogViewerWidget("Server", logsDir + "/server-latest.log", tabs);
    srvViewer->setEntries(state->logs());
    tabs->addTab(srvViewer, "Server Logs");

    auto* dlViewer = new LogViewerWidget("Downloader", logsDir + "/downloader.log", tabs);
    dlViewer->setEntries(state->logs());
    tabs->addTab(dlViewer, "Download / Install Logs");

    // Diagnostic report tab
    auto* reportTab = new QWidget(tabs);
    auto* rLay = new QVBoxLayout(reportTab);
    auto* reportText = new QTextEdit(reportTab);
    reportText->setReadOnly(true);
    const auto& sys = state->systemInfo();
    const QString appVer = QCoreApplication::applicationVersion().isEmpty()
                               ? QStringLiteral("0.6.0")
                               : QCoreApplication::applicationVersion();
    reportText->setPlainText(
        QString("hikoLauncher Diagnostic Report (v%1)\n"
                "====================================================\n"
                "OS: %2 (%3)\n"
                "CPU: %4 (%5 threads)\n"
                "Memory: %6 MB total / %7 MB available\n"
                "SQLite Database: %8 (schema v%9, healthy: %10)\n"
                "Data Root: %11\n"
                "Profiles: %12  •  Accounts: %13  •  Detected Java Runtimes: %14\n"
                "Active Launch Target: %15\n"
                "Running Minecraft Clients: %16\n"
                "Running Local Dedicated Servers: %17 (%18 MB allocated)\n"
                "Active Background Tasks: %19\n"
                "GameMode Available: %20  •  MangoHud Available: %21  •  ZeroTier CLI: %22\n")
            .arg(appVer)
            .arg(QSysInfo::prettyProductName())
            .arg(QSysInfo::currentCpuArchitecture())
            .arg(sys.cpuModel)
            .arg(sys.cpuCores)
            .arg(sys.totalRamMb)
            .arg(sys.availableRamMb)
            .arg(state->database().databasePath())
            .arg(state->database().schemaVersion())
            .arg(state->isDatabaseHealthy() ? "Yes" : "No")
            .arg(state->dataPaths().rootDir())
            .arg(state->targets().size())
            .arg(state->accounts().size())
            .arg(state->javaRuntimes().size())
            .arg(state->selectedTarget() ? state->selectedTarget()->name : "None")
            .arg(state->launcherService().runningGameCount())
            .arg(state->runningServerCount())
            .arg(state->totalAllocatedRunningServerRamMb())
            .arg(state->activeTaskCount())
            .arg(sys.hasGameMode ? "Yes" : "No")
            .arg(sys.hasMangoHud ? "Yes" : "No")
            .arg(sys.hasZeroTier ? "Yes" : "No"));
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
