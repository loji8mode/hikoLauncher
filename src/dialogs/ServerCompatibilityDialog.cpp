#include "ServerCompatibilityDialog.h"

#include "../core/ServerConfigService.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QVBoxLayout>

namespace hiko {

// ================= Existing Server Compatibility Audit & Repair Dialog (§14) =================

ServerCompatibilityDialog::ServerCompatibilityDialog(AppState* state,
                                                     const QString& serverId,
                                                     QWidget* parent)
    : QDialog(parent), m_state(state), m_serverId(serverId) {
    setWindowTitle("Analyze Server Compatibility");
    setMinimumSize(780, 560);
    resize(880, 620);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    const auto* srv = m_state->serverRepository().findById(m_serverId);
    auto* titleLbl = new QLabel(
        srv ? QString("Server Compatibility Analysis — %1 (%2 %3)")
                  .arg(srv->name, loaderName(srv->loader), srv->mcVersion)
            : QStringLiteral("Server Compatibility Analysis"),
        this);
    titleLbl->setObjectName("SectionTitle");
    root->addWidget(titleLbl);

    m_lockWarnLbl = new QLabel(
        "Server is currently running or busy. Stop the server before applying compatibility repairs.", this);
    m_lockWarnLbl->setStyleSheet("color: #F59E0B; font-weight: 600;");
    m_lockWarnLbl->setWordWrap(true);
    m_lockWarnLbl->setVisible(false);
    root->addWidget(m_lockWarnLbl);

    auto* progRow = new QHBoxLayout();
    m_progBar = new QProgressBar(this);
    m_progBar->setRange(0, 100);
    m_progBar->setFixedHeight(10);
    m_progLbl = new QLabel("Preparing analysis...", this);
    m_progLbl->setObjectName("SecondaryText");
    progRow->addWidget(m_progBar, 1);
    progRow->addWidget(m_progLbl);
    root->addLayout(progRow);

    m_summaryLbl = new QLabel(this);
    m_summaryLbl->setWordWrap(true);
    root->addWidget(m_summaryLbl);

    m_modsTable = new QTableWidget(0, 6, this);
    m_modsTable->setHorizontalHeaderLabels({"Mod", "Version", "Classification", "Confidence", "Status", "Evidence / Reason"});
    m_modsTable->verticalHeader()->setVisible(false);
    m_modsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_modsTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    m_modsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    root->addWidget(m_modsTable, 3);

    auto* repTitle = new QLabel("Proposed Repair Actions (Nothing is modified until you confirm):", this);
    repTitle->setStyleSheet("font-weight: 600;");
    root->addWidget(repTitle);

    m_repairsList = new QListWidget(this);
    m_repairsList->setMaximumHeight(135);
    root->addWidget(m_repairsList, 1);

    m_unresolvedLbl = new QLabel(this);
    m_unresolvedLbl->setObjectName("SecondaryText");
    m_unresolvedLbl->setWordWrap(true);
    m_unresolvedLbl->setVisible(false);
    root->addWidget(m_unresolvedLbl);

    auto* foot = new QHBoxLayout();
    m_reanalyzeBtn = new QPushButton("Re-Analyze", this);
    m_applyBtn = new QPushButton("Apply Confirmed Repairs", this);
    m_applyBtn->setObjectName("PrimaryBtn");
    m_applyBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", this);
    foot->addWidget(m_reanalyzeBtn);
    foot->addStretch();
    foot->addWidget(m_applyBtn);
    foot->addWidget(closeBtn);
    root->addLayout(foot);

    m_coord = new ServerModClassificationCoordinator(&m_state->contentBrowserManager(), this);
    m_depCoord = new MissingDependencyCoordinator(&m_state->contentBrowserManager(),
                                                  &m_state->installedContentService(), this);

    connect(m_coord, &ServerModClassificationCoordinator::progressUpdated, this, [this](int pct, const QString& txt) {
        m_progBar->setValue(pct / 2);
        m_progLbl->setText(txt);
    });
    connect(m_coord, &ServerModClassificationCoordinator::classificationFinished,
            this, [this](const ProfileClassificationReport& rep) {
        m_clsReport = rep;
        const auto* s = m_state->serverRepository().findById(m_serverId);
        if (!s) return;
        ProfileContentSnapshot snap;
        snap.loaded = true;
        for (const auto& r : rep.results) snap.mods.push_back(r.item);
        const auto synth = ServerConfigService::makeSyntheticServerProfile(*s);
        m_progBar->setValue(65);
        m_progLbl->setText("Resolving missing server dependencies...");
        m_depCoord->startResolution(synth, snap, {}, QString(), {}, {}, {},
                                    ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta,
                                    m_state->isOfflineMode());
    });
    connect(m_depCoord, &MissingDependencyCoordinator::resolutionFinished,
            this, [this](const MissingDependencyPlan& plan) {
        m_depPlan = plan;
        m_progBar->setValue(100);
        m_progLbl->setText("Analysis complete.");
        m_ready = true;
        populateUiFromAudit();
    });

    connect(m_reanalyzeBtn, &QPushButton::clicked, this, &ServerCompatibilityDialog::startAudit);
    connect(m_applyBtn, &QPushButton::clicked, this, &ServerCompatibilityDialog::applyConfirmedRepairs);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    startAudit();
}

void ServerCompatibilityDialog::startAudit() {
    const auto* srv = m_state->serverRepository().findById(m_serverId);
    if (!srv) return;
    m_ready = false;
    m_applyBtn->setEnabled(false);
    m_reanalyzeBtn->setEnabled(false);
    m_progBar->setValue(5);
    m_progLbl->setText("Scanning server mods...");
    m_modsTable->setRowCount(0);
    m_repairsList->clear();

    const auto mods = ServerConfigService::scanServerMods(*srv);
    const ServerTargetSpec spec{srv->mcVersion, srv->loader, srv->loaderVersion};
    m_coord->startClassification(mods, spec, m_state->isOfflineMode(), false);
}

void ServerCompatibilityDialog::populateUiFromAudit() {
    m_reanalyzeBtn->setEnabled(true);
    const auto* srv = m_state->serverRepository().findById(m_serverId);
    if (!srv) return;

    const bool locked = m_state->serverProcessManager().isServerLocked(srv->id);
    m_lockWarnLbl->setVisible(locked);

    m_audit = ServerCompatibilityService::analyzeExistingServer(*srv, m_clsReport, locked, &m_depPlan);

    m_summaryLbl->setText(
        QString("Scanned %1 mod(s) (%2 provider request(s)%3)  •  Client-Only: %4  •  Missing Deps: %5  •  "
                "Disabled Deps: %6  •  Conflicts/Incompatible: %7  •  Unknown: %8")
            .arg(m_clsReport.results.size())
            .arg(m_clsReport.networkRequestsMade)
            .arg(m_clsReport.usedProviderCache ? ", cached" : "")
            .arg(m_audit.clientOnlyOnServerCount())
            .arg(m_audit.missingDepsCount())
            .arg(m_audit.disabledDepsCount())
            .arg(m_audit.incompatibleOrConflictCount())
            .arg(m_audit.unknownEnvCount()));

    m_modsTable->setRowCount(m_clsReport.results.size());
    for (int i = 0; i < m_clsReport.results.size(); ++i) {
        const auto& r = m_clsReport.results[i];
        auto* nItem = new QTableWidgetItem(r.item.displayName.isEmpty() ? r.item.fileName : r.item.displayName);
        QStringList evLines;
        for (const auto& ev : r.evidence) evLines << QString("[%1] %2").arg(ev.source, ev.detail);
        const QString tip = evLines.join("\n");
        nItem->setToolTip(tip);
        m_modsTable->setItem(i, 0, nItem);
        m_modsTable->setItem(i, 1, new QTableWidgetItem(r.item.version));
        m_modsTable->setItem(i, 2, new QTableWidgetItem(serverModClassificationName(r.classification)));
        m_modsTable->setItem(i, 3, new QTableWidgetItem(classificationConfidenceName(r.confidence)));
        m_modsTable->setItem(i, 4, new QTableWidgetItem(r.item.enabled ? "Enabled" : "Disabled"));
        auto* rsnItem = new QTableWidgetItem(r.summaryReason);
        rsnItem->setToolTip(tip);
        m_modsTable->setItem(i, 5, rsnItem);
    }

    m_repairsList->clear();
    for (int i = 0; i < m_audit.proposedRepairs.size(); ++i) {
        const auto& act = m_audit.proposedRepairs[i];
        QString verb = "Repair";
        switch (act.kind) {
            case ServerRepairActionKind::DisableClientOnlyMod: verb = "Disable client-only mod"; break;
            case ServerRepairActionKind::RemoveDuplicateMod: verb = "Disable duplicate mod"; break;
            case ServerRepairActionKind::EnableDisabledDependency: verb = "Enable disabled dependency"; break;
            case ServerRepairActionKind::DownloadMissingDependency: verb = "Download missing dependency"; break;
        }
        auto* li = new QListWidgetItem(QString("%1: %2 — %3").arg(verb, act.displayName, act.reason), m_repairsList);
        li->setFlags(li->flags() | Qt::ItemIsUserCheckable);
        li->setCheckState(act.selectedByDefault ? Qt::Checked : Qt::Unchecked);
        li->setData(Qt::UserRole, i);
    }
    if (m_audit.proposedRepairs.isEmpty()) {
        auto* okIt = new QListWidgetItem(
            m_audit.isHealthy()
                ? "No repairs needed — server mod set has no detected client-only, missing, or conflicting mods."
                : "No automated repair actions available (review issues in table above).",
            m_repairsList);
        okIt->setFlags(Qt::NoItemFlags);
    }

    if (!m_audit.unresolvedDeps.isEmpty()) {
        QStringList uLines;
        for (const auto& u : m_audit.unresolvedDeps) {
            uLines << QString("• %1 (needed by %2): %3").arg(u.depModId, u.requiredByMods.join(", "), u.reason);
        }
        m_unresolvedLbl->setText("Unresolved dependencies (manual review required):\n" + uLines.join("\n"));
        m_unresolvedLbl->setVisible(true);
    } else {
        m_unresolvedLbl->setVisible(false);
    }

    m_applyBtn->setEnabled(!locked && !m_audit.proposedRepairs.isEmpty());
}

void ServerCompatibilityDialog::applyConfirmedRepairs() {
    const auto* srv = m_state->serverRepository().findById(m_serverId);
    if (!srv) return;
    if (m_state->serverProcessManager().isServerLocked(srv->id)) {
        QMessageBox::warning(this, "Server Running", "Stop the dedicated server before applying repairs.");
        return;
    }

    QVector<ServerRepairAction> selected;
    for (int i = 0; i < m_repairsList->count(); ++i) {
        auto* it = m_repairsList->item(i);
        if ((it->flags() & Qt::ItemIsUserCheckable) && it->checkState() == Qt::Checked) {
            const int idx = it->data(Qt::UserRole).toInt();
            if (idx >= 0 && idx < m_audit.proposedRepairs.size()) {
                selected.push_back(m_audit.proposedRepairs[idx]);
            }
        }
    }
    if (selected.isEmpty()) {
        QMessageBox::information(this, "No Actions Selected", "Check at least one proposed repair action to apply.");
        return;
    }

    m_applyBtn->setEnabled(false);
    m_progLbl->setText("Applying transactional repairs...");
    const auto res = m_state->serverCompatibilityService().executeServerRepairPlanSync(
        *srv, selected, m_state->isOfflineMode());
    if (!res.ok) {
        QMessageBox::warning(this, "Server Repair Failed",
                             res.errorMessage + (res.rolledBack ? "\n\nAll partial changes were rolled back cleanly." : ""));
    } else {
        m_changesApplied = true;
        QMessageBox::information(this, "Server Repairs Applied", res.summary);
    }
    startAudit();
}

// ================= Advisory Client-to-Server Connection Compatibility Dialog (§15) =================

ClientServerCompatDialog::ClientServerCompatDialog(AppState* state,
                                                   const QString& serverId,
                                                   const QString& initialProfileId,
                                                   QWidget* parent)
    : QDialog(parent), m_state(state), m_serverId(serverId) {
    setWindowTitle("Client Connection Compatibility (Advisory)");
    setMinimumSize(760, 520);
    resize(860, 580);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    const auto* srv = m_state->serverRepository().findById(m_serverId);
    auto* titleLbl = new QLabel(
        srv ? QString("Client Connection Compatibility — %1 (%2 %3)")
                  .arg(srv->name, loaderName(srv->loader), srv->mcVersion)
            : QStringLiteral("Client Connection Compatibility"),
        this);
    titleLbl->setObjectName("SectionTitle");
    root->addWidget(titleLbl);

    m_disclaimerLbl = new QLabel(
        "Diagnostic & advisory only: metadata analysis helps spot missing common mods and version mismatches, "
        "but cannot guarantee multiplayer network protocol compatibility. Client profiles are never modified.", this);
    m_disclaimerLbl->setObjectName("SecondaryText");
    m_disclaimerLbl->setWordWrap(true);
    root->addWidget(m_disclaimerLbl);

    auto* pickRow = new QHBoxLayout();
    pickRow->addWidget(new QLabel("Client Profile:", this));
    m_profileCombo = new QComboBox(this);
    int initIdx = 0;
    for (int i = 0; i < m_state->targets().size(); ++i) {
        const auto& p = m_state->targets()[i];
        m_profileCombo->addItem(QString("%1 (%2 %3)").arg(p.name, loaderName(p.loader), p.mcVersion), p.id);
        if (!initialProfileId.isEmpty() && p.id == initialProfileId) initIdx = i;
    }
    if (m_profileCombo->count() > 0) m_profileCombo->setCurrentIndex(initIdx);
    m_refreshBtn = new QPushButton("Compare", this);
    m_refreshBtn->setObjectName("PrimaryBtn");
    pickRow->addWidget(m_profileCombo, 1);
    pickRow->addWidget(m_refreshBtn);
    root->addLayout(pickRow);

    m_progBar = new QProgressBar(this);
    m_progBar->setRange(0, 100);
    m_progBar->setFixedHeight(8);
    root->addWidget(m_progBar);

    m_summaryLbl = new QLabel(this);
    m_summaryLbl->setWordWrap(true);
    root->addWidget(m_summaryLbl);

    m_table = new QTableWidget(0, 5, this);
    m_table->setHorizontalHeaderLabels({"Mod", "Client Version", "Server Version", "Compatibility Relation", "Notes"});
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    root->addWidget(m_table, 1);

    auto* foot = new QHBoxLayout();
    foot->addStretch();
    auto* closeBtn = new QPushButton("Close", this);
    foot->addWidget(closeBtn);
    root->addLayout(foot);

    m_clientCoord = new ServerModClassificationCoordinator(&m_state->contentBrowserManager(), this);
    m_serverCoord = new ServerModClassificationCoordinator(&m_state->contentBrowserManager(), this);

    connect(m_clientCoord, &ServerModClassificationCoordinator::classificationFinished,
            this, [this](const ProfileClassificationReport& r) {
        m_clientCls = r;
        m_clientDone = true;
        m_progBar->setValue(m_serverDone ? 100 : 55);
        if (m_serverDone) populateComparison();
    });
    connect(m_serverCoord, &ServerModClassificationCoordinator::classificationFinished,
            this, [this](const ProfileClassificationReport& r) {
        m_serverCls = r;
        m_serverDone = true;
        m_progBar->setValue(m_clientDone ? 100 : 55);
        if (m_clientDone) populateComparison();
    });

    connect(m_refreshBtn, &QPushButton::clicked, this, &ClientServerCompatDialog::runComparison);
    connect(m_profileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() { runComparison(); });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    if (m_profileCombo->count() > 0) runComparison();
}

void ClientServerCompatDialog::runComparison() {
    const auto* srv = m_state->serverRepository().findById(m_serverId);
    const QString pid = m_profileCombo->currentData().toString();
    const auto* prof = m_state->findTarget(pid);
    if (!srv || !prof) return;

    m_ready = false;
    m_clientDone = false;
    m_serverDone = false;
    m_progBar->setValue(10);
    m_summaryLbl->setText("Analyzing client and server mod environments...");
    m_table->setRowCount(0);

    const auto cSnap = m_state->installedContentService().refreshProfileSync(prof->id, false);
    const auto sMods = ServerConfigService::scanServerMods(*srv);
    const ServerTargetSpec srvSpec{srv->mcVersion, srv->loader, srv->loaderVersion};
    const ServerTargetSpec cliSpec{prof->mcVersion, prof->loader, prof->loaderVersion};

    m_clientCoord->startClassification(cSnap.mods, cliSpec, m_state->isOfflineMode(), false);
    m_serverCoord->startClassification(sMods, srvSpec, m_state->isOfflineMode(), false);
}

void ClientServerCompatDialog::populateComparison() {
    const auto* srv = m_state->serverRepository().findById(m_serverId);
    const auto* prof = m_state->findTarget(m_profileCombo->currentData().toString());
    if (!srv || !prof) return;

    m_report = ServerCompatibilityService::analyzeClientServerCompatibility(*prof, m_clientCls, *srv, m_serverCls);
    m_ready = true;

    QString sum = m_report.overallSummary;
    if (!m_report.warnings.isEmpty()) sum += "\n• " + m_report.warnings.join("\n• ");
    m_summaryLbl->setText(sum);

    m_table->setRowCount(m_report.comparisons.size());
    for (int i = 0; i < m_report.comparisons.size(); ++i) {
        const auto& c = m_report.comparisons[i];
        m_table->setItem(i, 0, new QTableWidgetItem(c.displayName.isEmpty() ? c.modId : c.displayName));
        m_table->setItem(i, 1, new QTableWidgetItem(c.clientVersion.isEmpty() ? "—" : c.clientVersion));
        m_table->setItem(i, 2, new QTableWidgetItem(c.serverVersion.isEmpty() ? "—" : c.serverVersion));
        m_table->setItem(i, 3, new QTableWidgetItem(clientServerModRelationName(c.relation)));
        m_table->setItem(i, 4, new QTableWidgetItem(c.detail));
    }
}

} // namespace hiko
