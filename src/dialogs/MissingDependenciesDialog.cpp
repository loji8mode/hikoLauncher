#include "MissingDependenciesDialog.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QTimer>
#include <QSqlQuery>
#include <QVBoxLayout>

namespace hiko {

namespace {

constexpr int kRoleKind = Qt::UserRole + 1;    // "local_enable", "optional", "enable_disabled", "override_pin"
constexpr int kRoleKey = Qt::UserRole + 2;     // relPath or "provider:projectId"

QString formatBytesCompact(qint64 bytes) {
    if (bytes < 0) return QStringLiteral("—");
    if (bytes >= 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    if (bytes >= 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QString("%1 B").arg(bytes);
}

} // namespace

MissingDependenciesDialog::MissingDependenciesDialog(AppState* state,
                                                     const QString& targetProfileId,
                                                     const QString& singleModRelativePath,
                                                     QWidget* parent)
    : QDialog(parent),
      m_state(state),
      m_targetProfileId(targetProfileId),
      m_singleModRelativePath(singleModRelativePath) {
    const auto* prof = m_state ? m_state->findTarget(m_targetProfileId) : nullptr;
    QString scopeLabel = QStringLiteral("All Enabled Mods");
    if (!m_singleModRelativePath.isEmpty() && m_state) {
        const auto snap = m_state->installedContentService().snapshot(m_targetProfileId);
        for (const auto& m : snap.mods) {
            if (m.relativePath == m_singleModRelativePath) {
                scopeLabel = QString("Mod: %1").arg(m.displayName.isEmpty() ? m.fileName : m.displayName);
                break;
            }
        }
    }

    setWindowTitle(m_singleModRelativePath.isEmpty()
                       ? QStringLiteral("Install Missing Dependencies")
                       : QString("Install Missing Dependencies — %1").arg(scopeLabel));
    resize(880, 600);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* hdr = new QLabel(
        QString("<b>Install Missing Dependencies</b> (%1)<br>Browse Target Profile: <b>%2</b>")
            .arg(scopeLabel.toHtmlEscaped(),
                 prof ? QString("%1 (%2 · %3%4)")
                            .arg(prof->name, prof->mcVersion, loaderName(prof->loader),
                                 prof->loaderVersion.isEmpty() ? QString() : (" " + prof->loaderVersion))
                            .toHtmlEscaped()
                      : QStringLiteral("None")),
        this);
    hdr->setWordWrap(true);
    root->addWidget(hdr);

    auto* sumRow = new QHBoxLayout();
    m_summaryLabel = new QLabel("Analyzing installed mods and resolving missing dependencies...", this);
    m_summaryLabel->setWordWrap(true);
    m_sizeLabel = new QLabel(this);
    m_sizeLabel->setObjectName("MutedText");
    sumRow->addWidget(m_summaryLabel, 1);
    sumRow->addWidget(m_sizeLabel);
    root->addLayout(sumRow);

    m_planTree = new QTreeWidget(this);
    m_planTree->setColumnCount(6);
    m_planTree->setHeaderLabels({"Dependency / Mod ID", "Required By", "Version / Range", "Provider", "Size", "Action / Status"});
    m_planTree->setRootIsDecorated(true);
    m_planTree->setAlternatingRowColors(true);
    m_planTree->setUniformRowHeights(false);
    m_planTree->header()->setStretchLastSection(true);
    m_planTree->setColumnWidth(0, 195);
    m_planTree->setColumnWidth(1, 155);
    m_planTree->setColumnWidth(2, 160);
    m_planTree->setColumnWidth(3, 85);
    m_planTree->setColumnWidth(4, 72);
    root->addWidget(m_planTree, 1);

    m_replaceCollisionCheck = new QCheckBox("Allow replacing existing file(s) if an identical filename already exists", this);
    m_replaceCollisionCheck->setChecked(false);
    root->addWidget(m_replaceCollisionCheck);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setVisible(false);
    root->addWidget(m_progress);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName("MutedText");
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setVisible(false);
    root->addWidget(m_statusLabel);

    auto* foot = new QHBoxLayout();
    m_recalcBtn = new QPushButton("Recalculate Plan", this);
    foot->addWidget(m_recalcBtn);
    foot->addStretch();

    m_installBtn = new QPushButton("Install Missing Dependencies", this);
    m_installBtn->setObjectName("PrimaryBtn");
    m_installBtn->setEnabled(false);
    m_cancelBtn = new QPushButton("Cancel", this);

    foot->addWidget(m_installBtn);
    foot->addWidget(m_cancelBtn);
    root->addLayout(foot);

    connect(m_planTree, &QTreeWidget::itemChanged, this, &MissingDependenciesDialog::onTreeItemChanged);
    connect(m_recalcBtn, &QPushButton::clicked, this, &MissingDependenciesDialog::onRecalculateClicked);
    connect(m_installBtn, &QPushButton::clicked, this, &MissingDependenciesDialog::onInstallClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_installing && m_state) {
            m_state->contentTransactionService().cancelActiveTransaction();
        } else {
            if (m_coordinator) m_coordinator->cancel();
            reject();
        }
    });

    if (m_state) {
        auto& mgr = m_state->contentBrowserManager();
        m_coordinator = new MissingDependencyCoordinator(&mgr, &m_state->installedContentService(), this);
        connect(m_coordinator, &MissingDependencyCoordinator::progressMessage,
                this, &MissingDependenciesDialog::onProgressMessage);
        connect(m_coordinator, &MissingDependencyCoordinator::resolutionFinished,
                this, &MissingDependenciesDialog::onResolutionFinished);
        connect(&mgr.transactionService(), &ContentTransactionService::transactionProgress,
                this, &MissingDependenciesDialog::onTransactionProgress);
        connect(&mgr.transactionService(), &ContentTransactionService::transactionFinished,
                this, &MissingDependenciesDialog::onTransactionFinished);
        startResolution();
    }
}

MissingDependenciesDialog::~MissingDependenciesDialog() {
    if (m_coordinator) m_coordinator->cancel();
}

QVector<ContentPinRecord> MissingDependenciesDialog::loadProfilePins() const {
    QVector<ContentPinRecord> pins;
    if (!m_state || !m_state->database().isOpen() || m_targetProfileId.isEmpty()) return pins;

    QSqlQuery q(m_state->database().connection());
    q.prepare(R"(
        SELECT content_type, relative_path, provider_id, project_id,
               pinned_version_id, pinned_version_number, exclude_from_bulk_updates, allowed_channels, updated_at
        FROM content_pins
        WHERE profile_id = ?
    )");
    q.addBindValue(m_targetProfileId);
    if (q.exec()) {
        while (q.next()) {
            ContentPinRecord p;
            p.profileId = m_targetProfileId;
            p.contentType = static_cast<LocalContentType>(q.value(0).toInt());
            p.relativePath = q.value(1).toString();
            p.providerId = q.value(2).toString();
            p.projectId = q.value(3).toString();
            p.pinnedVersionId = q.value(4).toString();
            p.pinnedVersionNumber = q.value(5).toString();
            p.excludeFromBulkUpdates = (q.value(6).toInt() != 0);
            p.allowedChannels = ReleaseChannelMask::fromInt(q.value(7).toInt());
            p.updatedAt = q.value(8).toString();
            pins.push_back(std::move(p));
        }
    }
    return pins;
}

void MissingDependenciesDialog::startResolution() {
    if (!m_state || !m_coordinator) return;
    const auto* prof = m_state->findTarget(m_targetProfileId);
    if (!prof) {
        m_summaryLabel->setText("Browse destination profile not found.");
        m_installBtn->setEnabled(false);
        return;
    }

    m_planReady = false;
    m_installBtn->setEnabled(false);
    m_recalcBtn->setEnabled(false);
    m_summaryLabel->setStyleSheet({});
    m_summaryLabel->setText("Scanning installed mods and resolving missing dependencies...");

    const auto snap = m_state->installedContentService().refreshProfileSync(m_targetProfileId, false);
    const auto pins = loadProfilePins();
    const auto defaultCh = m_state->contentUpdateService().defaultAllowedChannels();

    m_coordinator->startResolution(*prof, snap, pins, m_singleModRelativePath,
                                   m_selectedOptionalKeys, m_allowEnableDisabledKeys, m_allowOverridePinKeys,
                                   defaultCh, m_state->isOfflineMode());
}

void MissingDependenciesDialog::onProgressMessage(const QString& text) {
    m_summaryLabel->setText(text);
}

void MissingDependenciesDialog::onResolutionFinished(const MissingDependencyPlan& plan) {
    m_lastPlan = plan;
    m_planReady = true;
    m_recalcBtn->setEnabled(true);
    renderPlanTree();
}

void MissingDependenciesDialog::renderPlanTree() {
    m_rebuildingTree = true;
    m_planTree->clear();

    auto makeGroup = [this](const QString& title) {
        auto* grp = new QTreeWidgetItem(m_planTree);
        grp->setText(0, title);
        QFont f = grp->font(0);
        f.setBold(true);
        grp->setFont(0, f);
        grp->setFirstColumnSpanned(true);
        grp->setExpanded(true);
        return grp;
    };

    const auto& solver = m_lastPlan.solverResult;

    QVector<PlannedContentAction> directInstalls;
    QVector<PlannedContentAction> transitiveInstalls;
    QVector<PlannedContentAction> updatesAndEnables;

    // Direct target project keys from the initial missing-dep analysis
    QSet<QString> directMissingKeys;
    for (const auto& r : m_lastPlan.analysis.requirements) {
        if (r.hasResolvedIdentity) {
            directMissingKeys.insert(makeProviderProjectKey(r.resolvedProviderId, r.resolvedProjectId));
        }
    }

    for (const auto& act : solver.actions) {
        if (act.kind == PlannedActionKind::UpdateExisting || act.kind == PlannedActionKind::EnableDisabledDependency) {
            updatesAndEnables.push_back(act);
        } else if (act.kind == PlannedActionKind::InstallOptionalDependency) {
            transitiveInstalls.push_back(act);
        } else if (directMissingKeys.contains(act.projectKey())) {
            directInstalls.push_back(act);
        } else {
            transitiveInstalls.push_back(act);
        }
    }

    if (!directInstalls.isEmpty()) {
        auto* grp = makeGroup(QString("Missing Required Dependencies to Install (%1)").arg(directInstalls.size()));
        for (const auto& act : directInstalls) {
            auto* row = new QTreeWidgetItem(grp);
            row->setText(0, act.project.name);
            row->setText(1, act.requiredBy.isEmpty() ? QStringLiteral("Installed mod") : act.requiredBy.join(", "));
            row->setText(2, act.selectedVersion.versionNumber);
            row->setText(3, providerDisplayName(act.project.providerId));
            row->setText(4, formatBytesCompact(act.selectedFile.sizeBytes));
            row->setText(5, act.reason);
        }
    }

    if (!transitiveInstalls.isEmpty()) {
        auto* grp = makeGroup(QString("Additional Transitive Dependencies (%1)").arg(transitiveInstalls.size()));
        for (const auto& act : transitiveInstalls) {
            auto* row = new QTreeWidgetItem(grp);
            row->setText(0, act.project.name);
            row->setText(1, act.requiredBy.isEmpty() ? QStringLiteral("Transitive") : act.requiredBy.join(", "));
            row->setText(2, act.selectedVersion.versionNumber);
            row->setText(3, providerDisplayName(act.project.providerId));
            row->setText(4, formatBytesCompact(act.selectedFile.sizeBytes));
            row->setText(5, act.reason);
        }
    }

    // Existing mods to enable (disabled local) or update (incompatible version)
    if (!m_lastPlan.localEnableActions.isEmpty() || !updatesAndEnables.isEmpty()) {
        const int cnt = m_lastPlan.localEnableActions.size() + updatesAndEnables.size();
        auto* grp = makeGroup(QString("Existing Mods to Enable or Update (%1)").arg(cnt));
        for (const auto& en : m_lastPlan.localEnableActions) {
            auto* row = new QTreeWidgetItem(grp);
            row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
            const bool checked = !m_uncheckedLocalEnableRelPaths.contains(en.relativePath);
            row->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
            row->setData(0, kRoleKind, QStringLiteral("local_enable"));
            row->setData(0, kRoleKey, en.relativePath);
            row->setText(0, QString("%1 (%2)").arg(en.displayName, en.depModId));
            row->setText(1, en.requiredByMods.join(", "));
            row->setText(2, en.version.isEmpty() ? QStringLiteral("Installed") : en.version);
            row->setText(3, QStringLiteral("Local (.disabled)"));
            row->setText(4, QStringLiteral("0 B"));
            row->setText(5, QStringLiteral("Enable existing disabled mod (no download needed)"));
        }
        for (const auto& act : updatesAndEnables) {
            auto* row = new QTreeWidgetItem(grp);
            row->setText(0, act.project.name);
            row->setText(1, act.requiredBy.join(", "));
            row->setText(2, act.kind == PlannedActionKind::UpdateExisting
                                ? QString("%1 → %2").arg(act.existingVersion, act.selectedVersion.versionNumber)
                                : act.selectedVersion.versionNumber);
            row->setText(3, providerDisplayName(act.project.providerId));
            row->setText(4, act.kind == PlannedActionKind::EnableDisabledDependency
                                ? QStringLiteral("0 B")
                                : formatBytesCompact(act.selectedFile.sizeBytes));
            row->setText(5, act.reason);
        }
    }

    if (!solver.optionalChoices.isEmpty()) {
        auto* grp = makeGroup(QString("Optional Dependencies — Unchecked by Default (%1)").arg(solver.optionalChoices.size()));
        for (const auto& opt : solver.optionalChoices) {
            auto* row = new QTreeWidgetItem(grp);
            if (!opt.alreadyInstalled && opt.compatibleAvailable) {
                row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
                row->setCheckState(0, opt.selected ? Qt::Checked : Qt::Unchecked);
                row->setData(0, kRoleKind, QStringLiteral("optional"));
                row->setData(0, kRoleKey, opt.projectKey());
            }
            row->setText(0, opt.displayName);
            row->setText(1, opt.requestedBy.join(", "));
            row->setText(2, opt.proposedVersion.isEmpty() ? QStringLiteral("—") : opt.proposedVersion);
            row->setText(3, providerDisplayName(opt.providerId));
            row->setText(4, formatBytesCompact(opt.downloadSizeBytes));
            row->setText(5, opt.note);
        }
    }

    if (!solver.satisfiedDependencies.isEmpty()) {
        auto* grp = makeGroup(QString("Already Satisfied (%1)").arg(solver.satisfiedDependencies.size()));
        grp->setExpanded(false);
        for (const auto& sat : solver.satisfiedDependencies) {
            auto* row = new QTreeWidgetItem(grp);
            row->setText(0, sat.project.name);
            row->setText(1, sat.requiredBy.join(", "));
            row->setText(2, sat.existingVersion);
            row->setText(3, providerDisplayName(sat.project.providerId));
            row->setText(4, QStringLiteral("0 B"));
            row->setText(5, sat.reason);
        }
    }

    const int problemCount = solver.conflicts.size() + m_lastPlan.unresolved.size();
    if (problemCount > 0) {
        auto* grp = makeGroup(QString("Conflicts & Unresolved Requirements (%1)").arg(problemCount));
        for (const auto& c : solver.conflicts) {
            auto* row = new QTreeWidgetItem(grp);
            if (c.kind == DependencyConflictKind::DisabledDependencyNeedsConfirmation) {
                row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
                row->setCheckState(0, m_allowEnableDisabledKeys.contains(c.projectKey) ? Qt::Checked : Qt::Unchecked);
                row->setData(0, kRoleKind, QStringLiteral("enable_disabled"));
                row->setData(0, kRoleKey, c.projectKey);
            } else if (c.kind == DependencyConflictKind::PinnedDependencyConflict) {
                row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
                row->setCheckState(0, m_allowOverridePinKeys.contains(c.projectKey) ? Qt::Checked : Qt::Unchecked);
                row->setData(0, kRoleKind, QStringLiteral("override_pin"));
                row->setData(0, kRoleKey, c.projectKey);
            }
            row->setText(0, c.displayName.isEmpty() ? dependencyConflictKindName(c.kind) : c.displayName);
            row->setText(1, c.involvedItems.join(", "));
            row->setText(2, dependencyConflictKindName(c.kind));
            row->setText(3, QStringLiteral("—"));
            row->setText(4, QStringLiteral("—"));
            row->setText(5, c.explanation);
            row->setForeground(5, QColor("#E57373"));
        }
        for (const auto& u : m_lastPlan.unresolved) {
            auto* row = new QTreeWidgetItem(grp);
            row->setText(0, u.depModId);
            row->setText(1, u.requiredByMods.join(", "));
            row->setText(2, u.requiredRanges.isEmpty() ? QStringLiteral("*") : u.requiredRanges.join(", "));
            row->setText(3, QStringLiteral("Unresolved"));
            row->setText(4, QStringLiteral("—"));
            row->setText(5, u.reason);
            row->setForeground(5, QColor("#E6B86A"));
        }
    }

    // Summary & Install button enablement
    int checkedLocalEnables = 0;
    for (const auto& en : m_lastPlan.localEnableActions) {
        if (!m_uncheckedLocalEnableRelPaths.contains(en.relativePath)) ++checkedLocalEnables;
    }
    const int remoteActions = solver.actions.size();
    const int totalExecActions = checkedLocalEnables + remoteActions;

    m_sizeLabel->setText(QString("Est. Download: %1").arg(formatBytesCompact(solver.estimatedDownloadBytes)));

    if (m_lastPlan.nothingMissing) {
        m_summaryLabel->setStyleSheet("color: #72D6A0; font-weight: 600;");
        m_summaryLabel->setText("All declared required dependencies are already satisfied for this profile.");
        m_installBtn->setEnabled(false);
        m_installBtn->setText("No Missing Dependencies");
    } else if (solver.hasBlockingConflicts) {
        m_summaryLabel->setStyleSheet("color: #E57373; font-weight: 600;");
        m_summaryLabel->setText(QString("Blocking conflict detected (%1 conflict%2). Review conflicts below before installing; existing mods will not be silently removed.")
                                    .arg(solver.conflicts.size())
                                    .arg(solver.conflicts.size() == 1 ? "" : "s"));
        m_installBtn->setEnabled(false);
        m_installBtn->setText("Resolve Conflicts First");
    } else if (totalExecActions == 0) {
        m_summaryLabel->setStyleSheet("color: #E6B86A; font-weight: 600;");
        m_summaryLabel->setText(QString("%1 required dependency could not be automatically resolved from enabled providers. Review details below.")
                                    .arg(m_lastPlan.unresolved.size()));
        m_installBtn->setEnabled(false);
        m_installBtn->setText("Nothing to Install");
    } else {
        m_summaryLabel->setStyleSheet("color: #72D6A0; font-weight: 600;");
        QString msg = QString("Ready to apply %1 dependency action%2 (%3 to download/update, %4 disabled mod%5 to enable).")
                          .arg(totalExecActions)
                          .arg(totalExecActions == 1 ? "" : "s")
                          .arg(remoteActions)
                          .arg(checkedLocalEnables)
                          .arg(checkedLocalEnables == 1 ? "" : "s");
        if (!m_lastPlan.unresolved.isEmpty()) {
            msg += QString(" Note: %1 other dependency could not be confidently identified and remains unresolved.")
                       .arg(m_lastPlan.unresolved.size());
        }
        m_summaryLabel->setText(msg);
        m_installBtn->setEnabled(true);
        m_installBtn->setText(QString("Apply %1 Dependency Action%2")
                                  .arg(totalExecActions)
                                  .arg(totalExecActions == 1 ? "" : "s"));
    }

    m_rebuildingTree = false;
}

void MissingDependenciesDialog::onTreeItemChanged(QTreeWidgetItem* item, int column) {
    if (m_rebuildingTree || m_installing || !item || column != 0) return;
    const QString kind = item->data(0, kRoleKind).toString();
    const QString key = item->data(0, kRoleKey).toString();
    if (kind.isEmpty() || key.isEmpty()) return;

    const bool checked = (item->checkState(0) == Qt::Checked);
    if (kind == "local_enable") {
        if (checked) m_uncheckedLocalEnableRelPaths.remove(key);
        else m_uncheckedLocalEnableRelPaths.insert(key);
        // Defer tree rebuild so QTreeWidgetItem::setData unwinds completely before m_planTree->clear() (§3, §15)
        if (!m_renderScheduled) {
            m_renderScheduled = true;
            QTimer::singleShot(0, this, [this]() {
                m_renderScheduled = false;
                if (!m_installing) renderPlanTree();
            });
        }
        return;
    }
    if (kind == "optional") {
        if (checked) m_selectedOptionalKeys.insert(key);
        else m_selectedOptionalKeys.remove(key);
    } else if (kind == "enable_disabled") {
        if (checked) m_allowEnableDisabledKeys.insert(key);
        else m_allowEnableDisabledKeys.remove(key);
    } else if (kind == "override_pin") {
        if (checked) m_allowOverridePinKeys.insert(key);
        else m_allowOverridePinKeys.remove(key);
    }
    m_planReady = false;
    if (m_installBtn) m_installBtn->setEnabled(false);
    if (!m_resolveScheduled) {
        m_resolveScheduled = true;
        QTimer::singleShot(0, this, [this]() {
            m_resolveScheduled = false;
            if (!m_installing) startResolution();
        });
    }
}

void MissingDependenciesDialog::onRecalculateClicked() {
    startResolution();
}

void MissingDependenciesDialog::onInstallClicked() {
    if (!m_state || !m_planReady || m_installing) return;
    if (m_lastPlan.solverResult.hasBlockingConflicts) {
        QMessageBox::warning(this, "Blocking Conflicts", "Resolve all blocking dependency conflicts before applying.");
        return;
    }

    // Build ONE unified transactional ContentTransactionPlan combining local disabled enables + remote installs/updates
    ContentTransactionPlan plan;
    plan.profileId = m_targetProfileId;
    plan.summaryLabel = QStringLiteral("Install Missing Dependencies");
    plan.allowReplaceExistingCollision = m_replaceCollisionCheck->isChecked();

    for (const auto& en : m_lastPlan.localEnableActions) {
        if (m_uncheckedLocalEnableRelPaths.contains(en.relativePath)) continue;
        PlannedContentAction act;
        act.kind = PlannedActionKind::EnableDisabledDependency;
        act.project.contentType = ContentType::Mod;
        act.project.name = en.displayName;
        act.existingRelativePath = en.relativePath;
        act.existingVersion = en.version;
        act.existingWasDisabled = true;
        act.requiredBy = en.requiredByMods;
        plan.actions.push_back(std::move(act));
    }
    for (const auto& act : m_lastPlan.solverResult.actions) {
        plan.actions.push_back(act);
    }
    if (plan.actions.isEmpty()) return;

    // Attach optional CurseForge key header if any action uses CurseForge
    for (const auto& act : plan.actions) {
        if (act.project.providerId == ProviderId::CurseForge) {
            const QString cfKey = m_state->providerRegistry().curseForgeApiKeyForAuth();
            if (!cfKey.isEmpty()) {
                plan.extraHeaders.push_back({"x-api-key", cfKey.toUtf8()});
            }
            break;
        }
    }

    QString immErr;
    if (!m_state->contentTransactionService().startTransaction(plan, m_state->isOfflineMode(), &immErr)) {
        QMessageBox::warning(this, "Cannot Install Dependencies", immErr);
        return;
    }

    m_installing = true;
    m_installBtn->setEnabled(false);
    m_recalcBtn->setEnabled(false);
    m_planTree->setEnabled(false);
    m_progress->setVisible(true);
    m_progress->setValue(0);
    m_statusLabel->setVisible(true);
    m_statusLabel->setText("Staging and validating dependency downloads...");
}

void MissingDependenciesDialog::onTransactionProgress(const QString& label, const DownloadBatchProgress& prog) {
    if (!m_installing) return;
    if (prog.totalBytes > 0) {
        m_progress->setRange(0, 100);
        m_progress->setValue(qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99));
    } else {
        m_progress->setRange(0, 0);
    }
    m_statusLabel->setText(label);
}

void MissingDependenciesDialog::onTransactionFinished(const ContentTransactionResult& result) {
    if (!m_installing) return;
    m_installing = false;
    m_progress->setRange(0, 100);
    m_planTree->setEnabled(true);
    m_recalcBtn->setEnabled(true);

    if (result.cancelled) {
        m_progress->setVisible(false);
        m_statusLabel->setText("Dependency installation cancelled. No partial files were left behind.");
        m_installBtn->setEnabled(true);
        return;
    }
    if (!result.ok) {
        m_progress->setVisible(false);
        m_statusLabel->setText("Failed: " + result.errorMessage);
        QMessageBox::warning(this, "Dependency Installation Failed",
                             result.errorMessage
                                 + (result.rolledBack
                                        ? "\n\nAll partial changes were rolled back automatically."
                                        : QString()));
        m_installBtn->setEnabled(true);
        return;
    }

    m_progress->setValue(100);
    m_statusLabel->setText(QString("Installed %1, updated %2, enabled %3 dependency file(s) cleanly.")
                               .arg(result.installedCount)
                               .arg(result.updatedCount)
                               .arg(result.enabledCount));
    accept();
}

} // namespace hiko
