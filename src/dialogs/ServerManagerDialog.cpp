#include "ServerManagerDialog.h"
#include "../core/DirectoryOpener.h"
#include "SecondaryManagerDialogs.h"
#include "ServerModAnalysisDialog.h"
#include "SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QApplication>
#include <QClipboard>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QVBoxLayout>

namespace hiko {

ServerManagerDialog::ServerManagerDialog(AppState* state,
                                         const QString& serverId,
                                         int initialTab,
                                         QWidget* parent)
    : QDialog(parent), m_state(state), m_serverId(serverId) {
    auto* srv = m_state->findServer(serverId);
    setWindowTitle(srv ? QString("Server Manager — %1").arg(srv->name) : "Local Server Manager");
    resize(920, 640);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    // Header Bar
    auto* hdr = new QFrame(this);
    hdr->setObjectName("Card");
    auto* hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(12, 10, 12, 10);
    hl->setSpacing(10);

    auto* iconLbl = new QLabel(hdr);
    if (srv) iconLbl->setPixmap(IconFactory::loaderBadge(srv->loader, 36));
    hl->addWidget(iconLbl);

    auto* titleBox = new QVBoxLayout();
    auto* nameLbl = new QLabel(srv ? srv->name : "Unknown Server", hdr);
    nameLbl->setObjectName("PageTitle");
    m_metricsLbl = new QLabel(hdr);
    m_metricsLbl->setObjectName("SecondaryText");
    titleBox->addWidget(nameLbl);
    titleBox->addWidget(m_metricsLbl);
    hl->addLayout(titleBox, 1);

    m_statusBadgeLbl = new QLabel(hdr);
    hl->addWidget(m_statusBadgeLbl);

    auto* startBtn = new QPushButton("Start (Mock)", hdr);
    startBtn->setObjectName("PrimaryBtn");
    auto* restartBtn = new QPushButton("Restart", hdr);
    auto* stopBtn = new QPushButton("Stop", hdr);
    stopBtn->setObjectName("DangerBtn");
    auto* copyAddrBtn = new QPushButton("Copy Address", hdr);

    hl->addWidget(startBtn);
    hl->addWidget(restartBtn);
    hl->addWidget(stopBtn);
    hl->addWidget(copyAddrBtn);
    root->addWidget(hdr);

    connect(startBtn, &QPushButton::clicked, this, [this]() {
        QString reason;
        if (!m_state->startServerMock(m_serverId, &reason)) {
            auto* s = m_state->findServer(m_serverId);
            ResourceRefusalDialog dlg(s ? s->name : "Server", reason, m_state->systemInfo(),
                                      m_state->runningServerCount(), m_state->totalAllocatedRunningServerRamMb(), this);
            dlg.exec();
        }
    });
    connect(restartBtn, &QPushButton::clicked, this, [this]() { m_state->restartServerMock(m_serverId); });
    connect(stopBtn, &QPushButton::clicked, this, [this]() { m_state->stopServerMock(m_serverId); });
    connect(copyAddrBtn, &QPushButton::clicked, this, [this]() {
        if (auto* s = m_state->findServer(m_serverId)) {
            QApplication::clipboard()->setText(QString("%1:%2").arg(s->address).arg(s->port));
            QMessageBox::information(this, "Address Copied", QString("Copied %1:%2 to clipboard.").arg(s->address).arg(s->port));
        }
    });

    // 10-section Tab Widget (§31)
    m_tabs = new QTabWidget(this);

    // 1. Overview
    auto* tabOver = new QWidget(m_tabs);
    auto* ol = new QVBoxLayout(tabOver);
    ol->setSpacing(10);
    auto* infoCard = new QFrame(tabOver);
    infoCard->setObjectName("Card");
    auto* icl = new QFormLayout(infoCard);
    m_addrLbl = new QLabel(infoCard);
    icl->addRow("Minecraft / Loader:", new QLabel(srv ? QString("%1 • %2 %3").arg(srv->mcVersion, loaderName(srv->loader), srv->loaderVersion) : "-", infoCard));
    icl->addRow("Associated Instance:", new QLabel(srv ? srv->associatedInstanceName : "-", infoCard));
    icl->addRow("Active World:", new QLabel(srv ? srv->worldName : "-", infoCard));
    icl->addRow("Connection Address:", m_addrLbl);
    icl->addRow("Server Directory:", new QLabel(srv ? srv->serverPath : "-", infoCard));
    ol->addWidget(infoCard);
    auto* qRow = new QHBoxLayout();
    auto* openDirBtn = new QPushButton("Open Servers Folder", tabOver);
    auto* analyzeBtn = new QPushButton("Review Server Mod Analysis...", tabOver);
    analyzeBtn->setObjectName("PinkBtn");
    qRow->addWidget(openDirBtn);
    qRow->addWidget(analyzeBtn);
    qRow->addStretch();
    ol->addLayout(qRow);
    ol->addStretch();
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().serversDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Servers Folder", res.errorMessage);
    });
    connect(analyzeBtn, &QPushButton::clicked, this, [this, srv]() {
        ServerModAnalysisDialog dlg(srv ? srv->associatedInstanceName : "Instance", this);
        dlg.exec();
    });
    m_tabs->addTab(tabOver, "Overview");

    // 2. Console (§31)
    auto* tabCon = new QWidget(m_tabs);
    auto* cl = new QVBoxLayout(tabCon);
    cl->setSpacing(8);
    auto* conBar = new QHBoxLayout();
    m_consoleSearch = new QLineEdit(tabCon);
    m_consoleSearch->setPlaceholderText("Filter console lines...");
    m_consoleAutoScroll = new QCheckBox("Auto-scroll", tabCon);
    m_consoleAutoScroll->setChecked(true);
    auto* clearConBtn = new QPushButton("Clear Visible", tabCon);
    auto* copyConBtn = new QPushButton("Copy Output", tabCon);
    auto* openLogBtn = new QPushButton("Open Log File", tabCon);
    conBar->addWidget(m_consoleSearch, 1);
    conBar->addWidget(m_consoleAutoScroll);
    conBar->addWidget(clearConBtn);
    conBar->addWidget(copyConBtn);
    conBar->addWidget(openLogBtn);
    cl->addLayout(conBar);

    m_consoleOut = new QPlainTextEdit(tabCon);
    m_consoleOut->setReadOnly(true);
    QFont mono("Monospace");
    mono.setStyleHint(QFont::Monospace);
    m_consoleOut->setFont(mono);
    cl->addWidget(m_consoleOut, 1);

    auto* cmdRow = new QHBoxLayout();
    m_consoleCmd = new QLineEdit(tabCon);
    m_consoleCmd->setPlaceholderText("Enter server command (e.g., list, say Hello, save-all, op HikoPlayer)...");
    auto* sendCmdBtn = new QPushButton("Send Command", tabCon);
    sendCmdBtn->setObjectName("PrimaryBtn");
    cmdRow->addWidget(m_consoleCmd, 1);
    cmdRow->addWidget(sendCmdBtn);
    cl->addLayout(cmdRow);

    connect(sendCmdBtn, &QPushButton::clicked, this, &ServerManagerDialog::sendConsoleCommand);
    connect(m_consoleCmd, &QLineEdit::returnPressed, this, &ServerManagerDialog::sendConsoleCommand);
    connect(m_consoleSearch, &QLineEdit::textChanged, this, &ServerManagerDialog::refreshFromState);
    connect(clearConBtn, &QPushButton::clicked, m_consoleOut, &QPlainTextEdit::clear);
    connect(copyConBtn, &QPushButton::clicked, this, [this]() { QApplication::clipboard()->setText(m_consoleOut->toPlainText()); });
    connect(openLogBtn, &QPushButton::clicked, this, [this, srv]() {
        QMessageBox::information(this, "Server Log (Mock)", "Latest log file:\n" + (srv ? srv->serverPath + "/logs/latest.log" : ""));
    });
    m_tabs->addTab(tabCon, "Console");

    // 3. Players
    auto* tabPl = new QWidget(m_tabs);
    auto* pl = new QVBoxLayout(tabPl);
    auto* plBar = new QHBoxLayout();
    auto* addWlBtn = new QPushButton("+ Add to Whitelist", tabPl);
    auto* toggleOpBtn = new QPushButton("Toggle Operator (OP)", tabPl);
    auto* kickBtn = new QPushButton("Kick (Mock)", tabPl);
    auto* banBtn = new QPushButton("Toggle Ban", tabPl);
    banBtn->setObjectName("DangerBtn");
    plBar->addWidget(addWlBtn);
    plBar->addWidget(toggleOpBtn);
    plBar->addWidget(kickBtn);
    plBar->addWidget(banBtn);
    plBar->addStretch();
    pl->addLayout(plBar);

    m_playersTable = new QTableWidget(0, 6, tabPl);
    m_playersTable->setHorizontalHeaderLabels({"Username", "Status", "Operator", "Whitelist", "Banned", "Ping / Last Seen"});
    m_playersTable->horizontalHeader()->setStretchLastSection(true);
    m_playersTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_playersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    pl->addWidget(m_playersTable, 1);

    connect(addWlBtn, &QPushButton::clicked, this, [this]() {
        auto* s = m_state->findServer(m_serverId);
        if (!s) return;
        bool ok = false;
        const QString u = QInputDialog::getText(this, "Add Whitelisted Player", "Minecraft username:", QLineEdit::Normal, "", &ok);
        if (ok && !u.trimmed().isEmpty()) {
            s->players.push_back({u.trimmed(), false, false, true, false, "—", "Never"});
            m_state->updateServer(*s);
        }
    });
    connect(toggleOpBtn, &QPushButton::clicked, this, [this]() {
        auto* s = m_state->findServer(m_serverId);
        const int r = m_playersTable->currentRow();
        if (s && r >= 0 && r < s->players.size()) {
            s->players[r].isOp = !s->players[r].isOp;
            m_state->updateServer(*s);
        }
    });
    connect(kickBtn, &QPushButton::clicked, this, [this]() {
        auto* s = m_state->findServer(m_serverId);
        const int r = m_playersTable->currentRow();
        if (s && r >= 0 && r < s->players.size()) {
            m_state->appendServerConsoleCommand(m_serverId, "kick " + s->players[r].username);
        }
    });
    connect(banBtn, &QPushButton::clicked, this, [this]() {
        auto* s = m_state->findServer(m_serverId);
        const int r = m_playersTable->currentRow();
        if (s && r >= 0 && r < s->players.size()) {
            s->players[r].banned = !s->players[r].banned;
            m_state->updateServer(*s);
        }
    });
    m_tabs->addTab(tabPl, "Players");

    // 4. Mods / Plugins (§18: Local JARs, From Profile, From Preset, Server Mod Analysis)
    auto* tabMods = new QWidget(m_tabs);
    auto* ml = new QVBoxLayout(tabMods);
    auto* mBar = new QHBoxLayout();
    auto* impProfBtn = new QPushButton("Import from Profile...", tabMods);
    impProfBtn->setObjectName("PrimaryBtn");
    auto* impPresetBtn = new QPushButton("Import from Preset...", tabMods);
    auto* addJarBtn = new QPushButton("+ Import Local JARs...", tabMods);
    auto* reanBtn = new QPushButton("Server Mod Analysis...", tabMods);
    reanBtn->setObjectName("PinkBtn");
    auto* remModBtn = new QPushButton("Remove", tabMods);
    remModBtn->setObjectName("DangerBtn");
    mBar->addWidget(impProfBtn);
    mBar->addWidget(impPresetBtn);
    mBar->addWidget(addJarBtn);
    mBar->addWidget(reanBtn);
    mBar->addStretch();
    mBar->addWidget(remModBtn);
    ml->addLayout(mBar);

    m_modsTable = new QTableWidget(0, 5, tabMods);
    m_modsTable->setHorizontalHeaderLabels({"Name", "Version", "Side", "Source", "Status"});
    m_modsTable->horizontalHeader()->setStretchLastSection(true);
    m_modsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ml->addWidget(m_modsTable, 1);

    auto runImport = [this](ServerModImportDialog::Mode mode) {
        ServerModImportDialog dlg(m_state, mode, "", this);
        if (dlg.exec() == QDialog::Accepted) {
            if (auto* s = m_state->findServer(m_serverId)) {
                const auto imported = dlg.selectedMods();
                for (const auto& m : imported) {
                    s->serverMods.push_back(m);
                }
                m_state->updateServer(*s);
            }
        }
    };
    connect(impProfBtn, &QPushButton::clicked, this, [runImport]() { runImport(ServerModImportDialog::FromProfile); });
    connect(impPresetBtn, &QPushButton::clicked, this, [runImport]() { runImport(ServerModImportDialog::FromPreset); });
    connect(addJarBtn, &QPushButton::clicked, this, [runImport]() { runImport(ServerModImportDialog::FromLocalJars); });
    connect(reanBtn, &QPushButton::clicked, this, [this, srv]() {
        ServerModAnalysisDialog dlg(srv ? srv->associatedInstanceName : "Profile", this);
        dlg.exec();
    });
    connect(remModBtn, &QPushButton::clicked, this, [this]() {
        auto* s = m_state->findServer(m_serverId);
        const int r = m_modsTable->currentRow();
        if (s && r >= 0 && r < s->serverMods.size()) {
            s->serverMods.removeAt(r);
            m_state->updateServer(*s);
        }
    });
    m_tabs->addTab(tabMods, "Mods / Plugins");

    // 5. World
    auto* tabWorld = new QWidget(m_tabs);
    auto* wl = new QVBoxLayout(tabWorld);
    auto* wCard = new QFrame(tabWorld);
    wCard->setObjectName("Card");
    auto* wfl = new QFormLayout(wCard);
    wfl->addRow("World Name:", new QLabel(srv ? srv->worldName : "-", wCard));
    wfl->addRow("World Path:", new QLabel(srv ? srv->serverPath + "/world" : "-", wCard));
    wfl->addRow("Data Safety:", new QLabel("Isolated server copy — never overwrites client singleplayer saves.", wCard));
    wl->addWidget(wCard);
    auto* wbRow = new QHBoxLayout();
    auto* bkWorldBtn = new QPushButton("Create World Backup (Mock)", tabWorld);
    bkWorldBtn->setObjectName("PrimaryBtn");
    auto* importWorldBtn = new QPushButton("Replace with Safe Copy of Another World (Mock)", tabWorld);
    wbRow->addWidget(bkWorldBtn);
    wbRow->addWidget(importWorldBtn);
    wbRow->addStretch();
    wl->addLayout(wbRow);
    wl->addStretch();
    connect(bkWorldBtn, &QPushButton::clicked, this, [this, srv]() {
        CreateBackupDialog dlg(m_state, srv ? srv->name : "", this);
        if (dlg.exec() == QDialog::Accepted) m_state->addBackup(dlg.createdBackup());
    });
    m_tabs->addTab(tabWorld, "World");

    // 6. Server Properties
    auto* tabProps = new QWidget(m_tabs);
    auto* pf = new QFormLayout(tabProps);
    m_motdEdit = new QLineEdit(srv ? srv->motd : "", tabProps);
    m_diffCombo = new QComboBox(tabProps); m_diffCombo->addItems({"peaceful", "easy", "normal", "hard"});
    if (srv) m_diffCombo->setCurrentText(srv->difficulty);
    m_gmCombo = new QComboBox(tabProps); m_gmCombo->addItems({"survival", "creative", "adventure", "spectator"});
    if (srv) m_gmCombo->setCurrentText(srv->gameMode);
    m_maxPlSpin = new QSpinBox(tabProps); m_maxPlSpin->setRange(1, 100); m_maxPlSpin->setValue(srv ? srv->maxPlayers : 8);
    m_viewDistSpin = new QSpinBox(tabProps); m_viewDistSpin->setRange(4, 32); m_viewDistSpin->setValue(srv ? srv->viewDistance : 10);
    m_simDistSpin = new QSpinBox(tabProps); m_simDistSpin->setRange(4, 32); m_simDistSpin->setValue(srv ? srv->simulationDistance : 8);
    m_onlineModeChk = new QCheckBox("online-mode (Require authenticated Microsoft accounts)", tabProps);
    m_onlineModeChk->setChecked(srv ? srv->onlineMode : true);
    m_whitelistChk = new QCheckBox("white-list (Restrict to approved players)", tabProps);
    m_whitelistChk->setChecked(srv ? srv->whitelistEnabled : true);
    m_pvpChk = new QCheckBox("pvp (Allow player-vs-player combat)", tabProps);
    m_pvpChk->setChecked(srv ? srv->pvpEnabled : true);
    m_flightChk = new QCheckBox("allow-flight", tabProps);
    m_flightChk->setChecked(srv ? srv->allowFlight : false);

    auto* savePropsBtn = new QPushButton("Save server.properties (Mock)", tabProps);
    savePropsBtn->setObjectName("PrimaryBtn");
    pf->addRow("MOTD:", m_motdEdit);
    pf->addRow("Difficulty:", m_diffCombo);
    pf->addRow("Default Game Mode:", m_gmCombo);
    pf->addRow("Max Players:", m_maxPlSpin);
    pf->addRow("View Distance:", m_viewDistSpin);
    pf->addRow("Simulation Distance:", m_simDistSpin);
    pf->addRow(m_onlineModeChk);
    pf->addRow(m_whitelistChk);
    pf->addRow(m_pvpChk);
    pf->addRow(m_flightChk);
    pf->addRow("", savePropsBtn);
    connect(savePropsBtn, &QPushButton::clicked, this, [this]() {
        if (auto* s = m_state->findServer(m_serverId)) {
            s->motd = m_motdEdit->text();
            s->difficulty = m_diffCombo->currentText();
            s->gameMode = m_gmCombo->currentText();
            s->maxPlayers = m_maxPlSpin->value();
            s->viewDistance = m_viewDistSpin->value();
            s->simulationDistance = m_simDistSpin->value();
            s->onlineMode = m_onlineModeChk->isChecked();
            s->whitelistEnabled = m_whitelistChk->isChecked();
            s->pvpEnabled = m_pvpChk->isChecked();
            s->allowFlight = m_flightChk->isChecked();
            m_state->updateServer(*s);
            QMessageBox::information(this, "Saved (Mock)", "Server properties updated in prototype model.");
        }
    });
    m_tabs->addTab(tabProps, "Server Properties");

    // 7. Java & Memory
    auto* tabJm = new QWidget(m_tabs);
    auto* jmf = new QFormLayout(tabJm);
    auto* javaCombo = new QComboBox(tabJm);
    for (const auto& j : m_state->javaRuntimes()) javaCombo->addItem(j.version + " — " + j.path, j.path);
    auto* ramSpin = new QSpinBox(tabJm);
    ramSpin->setRange(1024, 12288); ramSpin->setSingleStep(512);
    ramSpin->setValue(srv ? srv->ramAllocatedMb : 4096); ramSpin->setSuffix(" MB");
    auto* jvmEdit = new QLineEdit("-XX:+UseG1GC -XX:+ParallelRefProcEnabled", tabJm);
    auto* saveJmBtn = new QPushButton("Apply Java && Memory (Mock)", tabJm);
    saveJmBtn->setObjectName("PrimaryBtn");
    jmf->addRow("Server Java Runtime:", javaCombo);
    jmf->addRow("Allocated RAM:", ramSpin);
    jmf->addRow("Server JVM Flags:", jvmEdit);
    jmf->addRow("System Available RAM:", new QLabel(QString("%1 MB total / %2 MB available").arg(m_state->systemInfo().totalRamMb).arg(m_state->systemInfo().availableRamMb), tabJm));
    jmf->addRow("", saveJmBtn);
    connect(saveJmBtn, &QPushButton::clicked, this, [this, javaCombo, ramSpin]() {
        if (auto* s = m_state->findServer(m_serverId)) {
            s->javaPath = javaCombo->currentData().toString();
            s->ramAllocatedMb = ramSpin->value();
            m_state->updateServer(*s);
        }
    });
    m_tabs->addTab(tabJm, "Java && Memory");

    // 8. Network (§32: Localhost, LAN, ZeroTier)
    auto* tabNet = new QWidget(m_tabs);
    auto* nf = new QFormLayout(tabNet);
    m_netModeCombo = new QComboBox(tabNet);
    m_netModeCombo->addItems({"Localhost (127.0.0.1)", "LAN (" + m_state->systemInfo().localLanIp + ")", "ZeroTier (Optional Virtual LAN)"});
    if (srv) m_netModeCombo->setCurrentIndex(static_cast<int>(srv->networkMode));

    m_portSpin = new QSpinBox(tabNet);
    m_portSpin->setRange(1024, 65535);
    m_portSpin->setValue(srv ? srv->port : 25565);

    m_connAddrDisplay = new QLabel(tabNet);
    m_connAddrDisplay->setStyleSheet("font-weight: 700;");

    m_ztNetEdit = new QLineEdit(srv ? srv->zeroTierNetworkId : "", tabNet);
    m_ztNetEdit->setPlaceholderText("16-character ZeroTier Network ID (optional)");

    auto* ztBtns = new QHBoxLayout();
    auto* joinZtBtn = new QPushButton("Join Network (Mock)", tabNet);
    auto* leaveZtBtn = new QPushButton("Leave Network (Mock)", tabNet);
    auto* diagNetBtn = new QPushButton("Run Network Diagnostics (Mock)", tabNet);
    ztBtns->addWidget(joinZtBtn);
    ztBtns->addWidget(leaveZtBtn);
    ztBtns->addWidget(diagNetBtn);
    ztBtns->addStretch();

    m_ztStatusLbl = new QLabel(
        m_state->systemInfo().hasZeroTier
            ? "ZeroTier CLI detected on system (read-only probe; no real network changes made in GUI milestone)."
            : "ZeroTier is not installed — Localhost and LAN hosting remain fully usable without ZeroTier.",
        tabNet);
    m_ztStatusLbl->setWordWrap(true);
    m_ztStatusLbl->setObjectName("SecondaryText");

    auto* applyNetBtn = new QPushButton("Save Network Configuration (Mock)", tabNet);
    applyNetBtn->setObjectName("PrimaryBtn");

    nf->addRow("Network Mode:", m_netModeCombo);
    nf->addRow("Local IP Address:", new QLabel(m_state->systemInfo().localLanIp, tabNet));
    nf->addRow("Server Port:", m_portSpin);
    nf->addRow("Connection Address:", m_connAddrDisplay);
    nf->addRow("ZeroTier Availability:", m_ztStatusLbl);
    nf->addRow("ZeroTier Network ID:", m_ztNetEdit);
    nf->addRow("ZeroTier Controls:", ztBtns);
    nf->addRow("", applyNetBtn);

    connect(joinZtBtn, &QPushButton::clicked, this, [this]() {
        m_ztStatusLbl->setText("Mock ZeroTier Status: Joined network " + (m_ztNetEdit->text().isEmpty() ? "8056c2e21c000001" : m_ztNetEdit->text()) + " (Simulated).");
    });
    connect(leaveZtBtn, &QPushButton::clicked, this, [this]() {
        m_ztStatusLbl->setText("Mock ZeroTier Status: Disconnected (Simulated).");
    });
    connect(diagNetBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Network Diagnostics (Mock)",
                                 QString("Simulated Checks:\n• Localhost 127.0.0.1: OK\n• LAN Interface (%1): OK\n• Port %2 availability: OK (Mock)\n• ZeroTier CLI present: %3")
                                     .arg(m_state->systemInfo().localLanIp)
                                     .arg(m_portSpin->value())
                                     .arg(m_state->systemInfo().hasZeroTier ? "Yes" : "No (optional)"));
    });
    connect(applyNetBtn, &QPushButton::clicked, this, [this]() {
        if (auto* s = m_state->findServer(m_serverId)) {
            s->networkMode = static_cast<NetworkMode>(m_netModeCombo->currentIndex());
            s->port = m_portSpin->value();
            s->zeroTierNetworkId = m_ztNetEdit->text().trimmed();
            s->address = (s->networkMode == NetworkMode::Localhost)
                             ? "127.0.0.1"
                             : (s->networkMode == NetworkMode::LAN ? m_state->systemInfo().localLanIp : "10.147.20.14");
            m_state->updateServer(*s);
        }
    });
    m_tabs->addTab(tabNet, "Network");

    // 9. Backups
    auto* tabBk = new QWidget(m_tabs);
    auto* bkl = new QVBoxLayout(tabBk);
    auto* createBkBtn = new QPushButton("+ Create Server Backup (Mock)", tabBk);
    createBkBtn->setObjectName("PrimaryBtn");
    bkl->addWidget(createBkBtn, 0, Qt::AlignLeft);
    auto* bkList = new QListWidget(tabBk);
    for (const auto& b : m_state->backups()) {
        if (b.targetType == "Local Server") {
            bkList->addItem(QString("%1  •  %2  •  %3").arg(b.name, b.createdAt, b.sizeText));
        }
    }
    bkl->addWidget(bkList, 1);
    connect(createBkBtn, &QPushButton::clicked, this, [this, srv, bkList]() {
        CreateBackupDialog dlg(m_state, srv ? srv->name : "", this);
        if (dlg.exec() == QDialog::Accepted) {
            const auto bk = dlg.createdBackup();
            m_state->addBackup(bk);
            bkList->addItem(QString("%1  •  %2  •  %3").arg(bk.name, bk.createdAt, bk.sizeText));
        }
    });
    m_tabs->addTab(tabBk, "Backups");

    // 10. Logs
    m_logViewer = new LogViewerWidget("", srv ? srv->serverPath + "/logs/latest.log" : "", m_tabs);
    m_tabs->addTab(m_logViewer, "Logs");

    m_tabs->setCurrentIndex(qBound(0, initialTab, m_tabs->count() - 1));
    root->addWidget(m_tabs, 1);

    auto* footer = new QHBoxLayout();
    auto* closeBtn = new QPushButton("Close", this);
    footer->addStretch();
    footer->addWidget(closeBtn);
    root->addLayout(footer);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_state, &AppState::serversChanged, this, &ServerManagerDialog::refreshFromState);

    refreshFromState();
}

void ServerManagerDialog::refreshFromState() {
    auto* s = m_state->findServer(m_serverId);
    if (!s) return;

    const bool running = (s->status == ServerStatus::Running);
    m_statusBadgeLbl->setText(running ? "● Running (Mock)" : "○ Stopped");
    m_statusBadgeLbl->setStyleSheet(running ? "color: #72D6A0; font-weight: 700;" : "color: #A1A8B0; font-weight: 600;");
    m_metricsLbl->setText(
        QString("MC %1 (%2)  •  Players: %3/%4  •  CPU: %5%  •  RAM: %6 / %7 MB  •  %8")
            .arg(s->mcVersion, loaderName(s->loader))
            .arg(s->onlinePlayers).arg(s->maxPlayers)
            .arg(s->cpuPercent, 0, 'f', 1)
            .arg(s->ramUsedMb).arg(s->ramAllocatedMb)
            .arg(networkModeName(s->networkMode)));
    const QString fullAddr = QString("%1:%2").arg(s->address).arg(s->port);
    m_addrLbl->setText(fullAddr);
    m_connAddrDisplay->setText(fullAddr);

    // Console filter
    const QString q = m_consoleSearch->text().trimmed();
    QStringList filtered;
    for (const auto& l : s->consoleLines) {
        if (q.isEmpty() || l.contains(q, Qt::CaseInsensitive)) filtered << l;
    }
    m_consoleOut->setPlainText(filtered.join("\n"));
    if (m_consoleAutoScroll->isChecked()) {
        m_consoleOut->verticalScrollBar()->setValue(m_consoleOut->verticalScrollBar()->maximum());
    }
    m_logViewer->setRawLines(s->consoleLines, "Server");

    // Players
    m_playersTable->setRowCount(s->players.size());
    for (int i = 0; i < s->players.size(); ++i) {
        const auto& p = s->players[i];
        m_playersTable->setItem(i, 0, new QTableWidgetItem(p.username));
        m_playersTable->setItem(i, 1, new QTableWidgetItem(p.online ? "Online" : "Offline"));
        m_playersTable->setItem(i, 2, new QTableWidgetItem(p.isOp ? "OP" : "—"));
        m_playersTable->setItem(i, 3, new QTableWidgetItem(p.whitelisted ? "Yes" : "No"));
        m_playersTable->setItem(i, 4, new QTableWidgetItem(p.banned ? "BANNED" : "No"));
        m_playersTable->setItem(i, 5, new QTableWidgetItem(p.online ? p.pingText : p.lastSeen));
    }

    // Mods
    m_modsTable->setRowCount(s->serverMods.size());
    for (int i = 0; i < s->serverMods.size(); ++i) {
        const auto& m = s->serverMods[i];
        m_modsTable->setItem(i, 0, new QTableWidgetItem(m.name));
        m_modsTable->setItem(i, 1, new QTableWidgetItem(m.version));
        m_modsTable->setItem(i, 2, new QTableWidgetItem(modSideName(m.side)));
        m_modsTable->setItem(i, 3, new QTableWidgetItem(m.source));
        m_modsTable->setItem(i, 4, new QTableWidgetItem(m.enabled ? "Enabled" : "Disabled"));
    }
}

void ServerManagerDialog::sendConsoleCommand() {
    const QString cmd = m_consoleCmd->text().trimmed();
    if (cmd.isEmpty()) return;
    m_state->appendServerConsoleCommand(m_serverId, cmd);
    m_consoleCmd->clear();
}

} // namespace hiko
