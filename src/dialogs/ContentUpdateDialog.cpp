#include "ContentUpdateDialog.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QTimer>
#include <QSplitter>
#include <QVBoxLayout>

namespace hiko {

namespace {

constexpr int kRoleRelPath = Qt::UserRole + 1;

QString formatBytes(qint64 bytes) {
    if (bytes < 0) return "—";
    if (bytes >= 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    if (bytes >= 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QString("%1 B").arg(bytes);
}

QString formatAge(qint64 checkedAtMs) {
    if (checkedAtMs <= 0) return {};
    const qint64 ageSec = qMax<qint64>(0, (QDateTime::currentMSecsSinceEpoch() - checkedAtMs) / 1000);
    if (ageSec < 60) return QString("%1s ago").arg(ageSec);
    if (ageSec < 3600) return QString("%1m ago").arg(ageSec / 60);
    return QString("%1h ago").arg(ageSec / 3600);
}

} // namespace

ContentUpdateDialog::ContentUpdateDialog(AppState* state,
                                         const QString& profileId,
                                         const ProfileUpdateReport& report,
                                         const QString& singleRelativePath,
                                         QWidget* parent)
    : QDialog(parent),
      m_state(state),
      m_profileId(profileId),
      m_report(report),
      m_singleRelativePath(singleRelativePath) {
    const auto* prof = m_state ? m_state->findTarget(m_profileId) : nullptr;
    const bool isSingle = !m_singleRelativePath.isEmpty();

    setWindowTitle(isSingle ? "Update Content Item" : "Update All Compatible Content");
    resize(860, 620);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    QString hdrText = prof
                          ? QString("<b>Profile:</b> %1 (MC %2 · %3%4 — unchanged by updates)")
                                .arg(prof->name.toHtmlEscaped(), prof->mcVersion.toHtmlEscaped(),
                                     loaderName(prof->loader),
                                     prof->loaderVersion.isEmpty() ? QString() : (" " + prof->loaderVersion))
                          : QString("<b>Profile Updates</b>");
    if (m_report.fromCache && m_report.checkedAtMs > 0) {
        hdrText += QString("  ·  <i>Cached check (%1)</i>").arg(formatAge(m_report.checkedAtMs));
    }
    auto* hdrLbl = new QLabel(hdrText, this);
    hdrLbl->setWordWrap(true);
    root->addWidget(hdrLbl);

    auto* sumRow = new QHBoxLayout();
    m_summaryLbl = new QLabel("Resolving compatible update plan...", this);
    m_summaryLbl->setWordWrap(true);
    m_sizeLbl = new QLabel(this);
    m_sizeLbl->setObjectName("MutedText");
    sumRow->addWidget(m_summaryLbl, 1);
    sumRow->addWidget(m_sizeLbl);
    root->addLayout(sumRow);

    auto* splitter = new QSplitter(Qt::Vertical, this);

    m_tree = new QTreeWidget(splitter);
    m_tree->setColumnCount(6);
    m_tree->setHeaderLabels({"Content Item", "Current", "Proposed", "Source", "Size", "Status / Notes"});
    m_tree->setRootIsDecorated(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(0, 185);
    m_tree->setColumnWidth(1, 145);
    m_tree->setColumnWidth(2, 165);
    m_tree->setColumnWidth(3, 80);
    m_tree->setColumnWidth(4, 72);
    splitter->addWidget(m_tree);

    auto* lowerPane = new QWidget(splitter);
    auto* ll = new QVBoxLayout(lowerPane);
    ll->setContentsMargins(0, 4, 0, 0);
    ll->setSpacing(6);

    m_planSummaryLbl = new QLabel("Combined Dependency & Replacement Plan: pending...", lowerPane);
    m_planSummaryLbl->setWordWrap(true);
    ll->addWidget(m_planSummaryLbl);

    auto* clHdr = new QLabel("Selected Release Changelog:", lowerPane);
    clHdr->setObjectName("SectionTitle");
    ll->addWidget(clHdr);

    m_changelogView = new QTextBrowser(lowerPane);
    m_changelogView->setOpenExternalLinks(false);
    m_changelogView->setReadOnly(true);
    m_changelogView->setPlaceholderText("Select an updatable item above to inspect its changelog.");
    ll->addWidget(m_changelogView, 1);
    splitter->addWidget(lowerPane);
    splitter->setStretchFactor(0, 62);
    splitter->setStretchFactor(1, 38);
    root->addWidget(splitter, 1);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setVisible(false);
    root->addWidget(m_progress);

    m_statusLbl = new QLabel(this);
    m_statusLbl->setObjectName("MutedText");
    m_statusLbl->setWordWrap(true);
    m_statusLbl->setVisible(false);
    root->addWidget(m_statusLbl);

    auto* foot = new QHBoxLayout();
    m_recalcBtn = new QPushButton("Recalculate Plan", this);
    foot->addWidget(m_recalcBtn);
    foot->addStretch();

    m_applyBtn = new QPushButton(isSingle ? "Apply Update" : "Apply Selected Updates", this);
    m_applyBtn->setObjectName("PrimaryBtn");
    m_applyBtn->setEnabled(false);
    m_cancelBtn = new QPushButton("Cancel", this);
    foot->addWidget(m_applyBtn);
    foot->addWidget(m_cancelBtn);
    root->addLayout(foot);

    // Index entries & initial selection
    for (const auto& e : m_report.entries) {
        if (isSingle && e.installedItem.relativePath != m_singleRelativePath) continue;
        m_entryByRelPath.insert(e.installedItem.relativePath, e);
        if (e.status == ContentUpdateStatus::UpdateAvailable) {
            m_selectedRelPaths.insert(e.installedItem.relativePath);
        }
    }

    connect(m_tree, &QTreeWidget::itemChanged, this, &ContentUpdateDialog::onItemCheckChanged);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ContentUpdateDialog::onCurrentItemChanged);
    connect(m_recalcBtn, &QPushButton::clicked, this, &ContentUpdateDialog::onRecalculateClicked);
    connect(m_applyBtn, &QPushButton::clicked, this, &ContentUpdateDialog::onApplyClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_applying && m_state) {
            m_state->contentTransactionService().cancelActiveTransaction();
        } else {
            if (m_coordinator) m_coordinator->cancel();
            reject();
        }
    });

    if (m_state) {
        auto& mgr = m_state->contentBrowserManager();
        m_coordinator = new DependencyResolutionCoordinator(&mgr, this);
        connect(m_coordinator, &DependencyResolutionCoordinator::progressMessage,
                this, &ContentUpdateDialog::onResolutionProgress);
        connect(m_coordinator, &DependencyResolutionCoordinator::resolutionFinished,
                this, &ContentUpdateDialog::onResolutionFinished);
        connect(&mgr.transactionService(), &ContentTransactionService::transactionProgress,
                this, &ContentUpdateDialog::onTransactionProgress);
        connect(&mgr.transactionService(), &ContentTransactionService::transactionFinished,
                this, &ContentUpdateDialog::onTransactionFinished);
    }

    populateUpdateTree();
    recalculateCombinedPlan();
}

ContentUpdateDialog::~ContentUpdateDialog() {
    if (m_coordinator) m_coordinator->cancel();
}

void ContentUpdateDialog::populateUpdateTree() {
    m_rebuilding = true;
    m_tree->clear();

    auto makeGroup = [this](const QString& title, bool expanded = true) {
        auto* grp = new QTreeWidgetItem(m_tree);
        grp->setText(0, title);
        QFont f = grp->font(0);
        f.setBold(true);
        grp->setFont(0, f);
        grp->setFirstColumnSpanned(true);
        grp->setExpanded(expanded);
        return grp;
    };

    QVector<ContentUpdateEntry> compatible, pinned, upToDate, blocked, unknownOrManual;
    for (const auto& e : m_report.entries) {
        if (!m_singleRelativePath.isEmpty() && e.installedItem.relativePath != m_singleRelativePath) continue;
        switch (e.status) {
            case ContentUpdateStatus::UpdateAvailable:
                compatible.push_back(e);
                break;
            case ContentUpdateStatus::Pinned:
                pinned.push_back(e);
                break;
            case ContentUpdateStatus::UpToDate:
                upToDate.push_back(e);
                break;
            case ContentUpdateStatus::NoCompatibleUpdate:
            case ContentUpdateStatus::BlockedByDependency:
            case ContentUpdateStatus::DistributionRestricted:
                blocked.push_back(e);
                break;
            case ContentUpdateStatus::UnknownSource:
            case ContentUpdateStatus::ManualOnly:
            case ContentUpdateStatus::UnavailableOffline:
                unknownOrManual.push_back(e);
                break;
        }
    }

    auto addRow = [this](QTreeWidgetItem* parent, const ContentUpdateEntry& e, bool checkable) {
        auto* row = new QTreeWidgetItem(parent);
        if (checkable) {
            row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
            row->setCheckState(0, m_selectedRelPaths.contains(e.installedItem.relativePath) ? Qt::Checked : Qt::Unchecked);
        }
        const QString name = e.installedItem.displayName.isEmpty() ? e.installedItem.fileName : e.installedItem.displayName;
        row->setText(0, name + (e.installedItem.enabled ? QString() : QString(" [Disabled]")));
        row->setText(1, e.currentVersionDisplay);
        row->setText(2, e.hasNewerCompatible ? e.latestEligibleVersion.versionNumber : "—");
        row->setText(3, e.hasProviderIdentity ? providerDisplayName(e.providerId) : "Local");
        row->setText(4, formatBytes(e.downloadSizeBytes));
        row->setText(5, e.explanation);
        row->setData(0, kRoleRelPath, e.installedItem.relativePath);
        return row;
    };

    if (!compatible.isEmpty()) {
        auto* g = makeGroup(QString("Compatible Updates (%1 — check/uncheck to include)").arg(compatible.size()), true);
        for (const auto& e : compatible) addRow(g, e, true);
    }
    if (!pinned.isEmpty()) {
        auto* g = makeGroup(QString("Pinned Items (%1 — excluded from bulk updates)").arg(pinned.size()), true);
        for (const auto& e : pinned) addRow(g, e, false);
    }
    if (!blocked.isEmpty()) {
        auto* g = makeGroup(QString("Blocked / No Compatible Release / External Only (%1)").arg(blocked.size()), true);
        for (const auto& e : blocked) addRow(g, e, false);
    }
    if (!unknownOrManual.isEmpty()) {
        auto* g = makeGroup(QString("Unknown Source / Manual Only / Offline (%1)").arg(unknownOrManual.size()), false);
        for (const auto& e : unknownOrManual) addRow(g, e, false);
    }
    if (!upToDate.isEmpty()) {
        auto* g = makeGroup(QString("Already Up to Date (%1)").arg(upToDate.size()), false);
        for (const auto& e : upToDate) addRow(g, e, false);
    }

    m_rebuilding = false;

    if (!compatible.isEmpty()) {
        const auto& first = compatible.first();
        m_changelogView->setMarkdown(first.changelog.trimmed().isEmpty()
                                         ? QString("No changelog provided for %1 %2.")
                                               .arg(first.installedItem.displayName, first.latestEligibleVersion.versionNumber)
                                         : first.changelog);
    }
}

QVector<ContentUpdateEntry> ContentUpdateDialog::selectedEntries() const {
    QVector<ContentUpdateEntry> out;
    for (const QString& rel : m_selectedRelPaths) {
        if (m_entryByRelPath.contains(rel)) {
            out.push_back(m_entryByRelPath.value(rel));
        }
    }
    return out;
}

void ContentUpdateDialog::onItemCheckChanged(QTreeWidgetItem* item, int column) {
    if (m_rebuilding || m_applying || !item || column != 0) return;
    const QString rel = item->data(0, kRoleRelPath).toString();
    if (rel.isEmpty()) return;
    if (item->checkState(0) == Qt::Checked) m_selectedRelPaths.insert(rel);
    else m_selectedRelPaths.remove(rel);
    m_planResolved = false;
    if (m_applyBtn) m_applyBtn->setEnabled(false);
    if (!m_recalcScheduled) {
        m_recalcScheduled = true;
        QTimer::singleShot(0, this, [this]() {
            m_recalcScheduled = false;
            if (!m_applying) recalculateCombinedPlan();
        });
    }
}

void ContentUpdateDialog::onCurrentItemChanged(QTreeWidgetItem* current, QTreeWidgetItem* /*previous*/) {
    if (!current) return;
    const QString rel = current->data(0, kRoleRelPath).toString();
    if (!m_entryByRelPath.contains(rel)) return;
    const auto& e = m_entryByRelPath.value(rel);
    if (!e.changelog.trimmed().isEmpty()) {
        m_changelogView->setMarkdown(e.changelog);
    } else {
        m_changelogView->setPlainText(e.explanation);
    }
}

void ContentUpdateDialog::onRecalculateClicked() {
    recalculateCombinedPlan();
}

void ContentUpdateDialog::recalculateCombinedPlan() {
    if (!m_state || !m_coordinator) return;

    const auto sel = selectedEntries();
    if (sel.isEmpty()) {
        m_planResolved = true;
        m_lastResolution = DependencyResolutionResult{};
        m_summaryLbl->setText("No compatible updates selected.");
        m_summaryLbl->setStyleSheet({});
        m_planSummaryLbl->setText("Select one or more compatible updates above to resolve a combined update plan.");
        m_sizeLbl->setText("Estimated Download: 0 B");
        m_applyBtn->setEnabled(false);
        return;
    }

    m_planResolved = false;
    m_applyBtn->setEnabled(false);
    m_recalcBtn->setEnabled(false);
    m_summaryLbl->setText(QString("Resolving combined dependency graph for %1 selected update(s)...").arg(sel.size()));
    m_summaryLbl->setStyleSheet({});

    const auto req = m_state->contentUpdateService().buildUpdateResolutionRequest(m_profileId, sel);
    m_coordinator->startResolution(req);
}

void ContentUpdateDialog::onResolutionProgress(const QString& text) {
    m_planSummaryLbl->setText(text);
}

void ContentUpdateDialog::onResolutionFinished(const DependencyResolutionResult& result) {
    m_lastResolution = result;
    m_planResolved = true;
    m_recalcBtn->setEnabled(true);
    m_sizeLbl->setText(QString("Estimated Download: %1").arg(formatBytes(result.estimatedDownloadBytes)));

    const bool locked = m_state && m_state->installedContentService().isProfileLockedForModification(m_profileId);
    if (locked) {
        m_summaryLbl->setText(QString::fromUtf8("⚠ Profile is currently running Minecraft. Close the game before updating."));
        m_summaryLbl->setStyleSheet("color: #f59e0b; font-weight: 500;");
        m_applyBtn->setEnabled(false);
        return;
    }

    if (!result.solved || result.hasBlockingConflicts) {
        QStringList errs;
        for (const auto& c : result.conflicts) errs << ("• " + c.explanation);
        m_summaryLbl->setText(QString::fromUtf8("✕ Conflicting or blocked update plan. Uncheck conflicting item(s) to update remaining compatible items."));
        m_summaryLbl->setStyleSheet("color: #ef4444; font-weight: 600;");
        m_planSummaryLbl->setText(errs.join("\n"));
        m_applyBtn->setEnabled(false);
        return;
    }

    int updCnt = 0, newDepCnt = 0, enableCnt = 0;
    QStringList lines;
    for (const auto& a : result.actions) {
        if (a.kind == PlannedActionKind::UpdateExisting) {
            ++updCnt;
            lines << QString("• Replace %1 (%2 -> %3)%4")
                         .arg(a.project.name, a.existingVersion, a.selectedVersion.versionNumber,
                              a.preserveDisabledState && a.existingWasDisabled ? " [stays disabled]" : "");
        } else if (a.kind == PlannedActionKind::InstallRequiredDependency) {
            ++newDepCnt;
            lines << QString("• Install new required dependency: %1 (%2)").arg(a.project.name, a.selectedVersion.versionNumber);
        } else if (a.kind == PlannedActionKind::EnableDisabledDependency) {
            ++enableCnt;
            lines << QString("• Enable dependency: %1").arg(a.project.name);
        }
    }

    m_summaryLbl->setText(QString::fromUtf8("✓ Ready: %1 update(s), %2 new required dep(s)%3 — transactional rollback protected.")
                              .arg(updCnt).arg(newDepCnt)
                              .arg(enableCnt > 0 ? QString(", %1 re-enabled").arg(enableCnt) : QString()));
    m_summaryLbl->setStyleSheet("color: #22c55e; font-weight: 500;");
    m_planSummaryLbl->setText(lines.isEmpty() ? "No filesystem changes required." : lines.join("\n"));
    m_applyBtn->setEnabled(!result.actions.isEmpty() && !m_applying);
}

void ContentUpdateDialog::onApplyClicked() {
    if (!m_state || !m_lastResolution.solved || m_lastResolution.hasBlockingConflicts || m_lastResolution.actions.isEmpty()) return;

    ContentTransactionPlan plan;
    plan.profileId = m_profileId;
    plan.summaryLabel = m_singleRelativePath.isEmpty()
                            ? QString("Bulk Update (%1 file(s))").arg(m_lastResolution.actions.size())
                            : QString("Update Content (%1 file(s))").arg(m_lastResolution.actions.size());
    plan.actions = m_lastResolution.actions;
    plan.allowReplaceExistingCollision = false; // Explicit updates replace ONLY their own existingRelativePath!

    QString err;
    m_applying = true;
    m_applyBtn->setEnabled(false);
    m_recalcBtn->setEnabled(false);
    m_tree->setEnabled(false);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    m_statusLbl->setVisible(true);
    m_statusLbl->setText("Downloading and validating replacement files in staging...");

    if (!m_state->contentTransactionService().startTransaction(plan, m_state->isOfflineMode(), &err)) {
        m_applying = false;
        m_applyBtn->setEnabled(true);
        m_recalcBtn->setEnabled(true);
        m_tree->setEnabled(true);
        m_progress->setVisible(false);
        m_statusLbl->setText(err);
        QMessageBox::warning(this, "Cannot Apply Updates", err);
    }
}

void ContentUpdateDialog::onTransactionProgress(const QString& label, const DownloadBatchProgress& prog) {
    if (!m_applying) return;
    const int pct = prog.totalBytes > 0
                        ? qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99)
                        : (prog.totalFiles > 0 ? qBound(0, (prog.completedFiles * 100) / prog.totalFiles, 99) : 0);
    m_progress->setValue(pct);
    m_statusLbl->setText(QString("%1 — %2/%3 files (%4%)")
                             .arg(label).arg(prog.completedFiles).arg(prog.totalFiles).arg(pct));
}

void ContentUpdateDialog::onTransactionFinished(const ContentTransactionResult& result) {
    if (!m_applying) return;
    m_applying = false;
    m_recalcBtn->setEnabled(true);
    m_tree->setEnabled(true);

    if (result.ok) {
        m_progress->setValue(100);
        m_statusLbl->setText(QString::fromUtf8("✓ Applied %1 update(s) and %2 new dependency/dependencies safely.")
                                 .arg(result.updatedCount).arg(result.installedCount));
        if (m_state) {
            emit m_state->toastRequested("Content Updated",
                                         QString("Updated %1 item(s) safely.").arg(result.updatedCount));
        }
        accept();
    } else if (result.cancelled) {
        m_progress->setVisible(false);
        m_statusLbl->setText("Update cancelled. Original files remain untouched.");
        m_applyBtn->setEnabled(true);
    } else {
        m_progress->setVisible(false);
        m_statusLbl->setText(result.errorMessage);
        m_applyBtn->setEnabled(true);
        QMessageBox::warning(this, result.rolledBack ? "Update Rolled Back" : "Update Failed",
                             result.errorMessage);
    }
}

} // namespace hiko
