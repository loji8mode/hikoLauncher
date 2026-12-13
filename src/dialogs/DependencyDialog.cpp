#include "DependencyDialog.h"
#include "ContentDetailDialog.h"
#include "../core/ContentMetadataParser.h"

#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QTimer>
#include <QSqlQuery>
#include <QUrl>
#include <QVBoxLayout>

namespace hiko {

namespace {

constexpr int kRoleItemKind = Qt::UserRole + 1;       // "optional", "enable_disabled", "action", "conflict"
constexpr int kRoleProjectKey = Qt::UserRole + 2;     // "provider:projectId"
constexpr int kRoleProviderId = Qt::UserRole + 3;     // int(ProviderId)
constexpr int kRoleProjectId = Qt::UserRole + 4;      // QString
constexpr int kRoleProjectName = Qt::UserRole + 5;    // QString
constexpr int kRoleContentType = Qt::UserRole + 6;    // int(ContentType)

QString formatBytesShort(qint64 bytes) {
    if (bytes < 0) return "—";
    if (bytes >= 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    if (bytes >= 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QString("%1 B").arg(bytes);
}

} // namespace

DependencyDialog::DependencyDialog(const RemoteProjectSummary& project,
                                   AppState* state,
                                   const QString& targetProfileId,
                                   const QString& preselectedVersionId,
                                   QWidget* parent)
    : QDialog(parent),
      m_project(project),
      m_preselectedVersionId(preselectedVersionId),
      m_state(state),
      m_targetProfileId(targetProfileId) {
    setWindowTitle(QString("Install Plan — %1").arg(project.name));
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    const auto* prof = m_state ? m_state->findTarget(m_targetProfileId) : nullptr;
    auto* hdr = new QLabel(
        QString("<b>%1</b> (%2 · %3)<br>Destination Profile: <b>%4</b>")
            .arg(project.name.toHtmlEscaped(),
                 providerDisplayName(project.providerId),
                 contentTypeName(project.contentType),
                 prof ? QString("%1 (%2 · %3%4)")
                            .arg(prof->name, prof->mcVersion, loaderName(prof->loader),
                                 prof->loaderVersion.isEmpty() ? QString() : (" " + prof->loaderVersion))
                            .toHtmlEscaped()
                      : QString("None")),
        this);
    hdr->setWordWrap(true);
    root->addWidget(hdr);

    // Release & optional Data Pack world selectors
    auto* verRow = new QHBoxLayout();
    verRow->addWidget(new QLabel("Release:", this));
    m_versionCombo = new QComboBox(this);
    m_versionCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    verRow->addWidget(m_versionCombo, 1);
    root->addLayout(verRow);

    m_worldRow = new QWidget(this);
    auto* wl = new QHBoxLayout(m_worldRow);
    wl->setContentsMargins(0, 0, 0, 0);
    wl->addWidget(new QLabel("Destination World:", m_worldRow));
    m_worldCombo = new QComboBox(m_worldRow);
    wl->addWidget(m_worldCombo, 1);
    m_worldRow->setVisible(project.contentType == ContentType::DataPack);
    if (m_state && project.contentType == ContentType::DataPack) {
        const auto snap = m_state->installedContentService().snapshot(m_targetProfileId);
        for (const auto& w : snap.worlds) {
            m_worldCombo->addItem(QString("%1 (%2)").arg(w.displayName, w.folderName), w.folderName);
        }
        if (m_worldCombo->count() == 0) {
            m_worldCombo->addItem("No worlds found in this profile", QString());
        }
    }
    root->addWidget(m_worldRow);

    // Summary & estimated size row
    auto* sumRow = new QHBoxLayout();
    m_summaryLabel = new QLabel("Fetching compatible releases and resolving dependency graph...", this);
    m_summaryLabel->setWordWrap(true);
    m_sizeLabel = new QLabel(this);
    m_sizeLabel->setObjectName("MutedText");
    sumRow->addWidget(m_summaryLabel, 1);
    sumRow->addWidget(m_sizeLabel);
    root->addLayout(sumRow);

    // Grouped dependency plan tree (§10)
    m_planTree = new QTreeWidget(this);
    m_planTree->setColumnCount(6);
    m_planTree->setHeaderLabels({"Project / Item", "Current", "Proposed", "Source", "Size", "Status / Reason"});
    m_planTree->setRootIsDecorated(true);
    m_planTree->setAlternatingRowColors(true);
    m_planTree->setUniformRowHeights(false);
    m_planTree->header()->setStretchLastSection(true);
    m_planTree->setColumnWidth(0, 195);
    m_planTree->setColumnWidth(1, 80);
    m_planTree->setColumnWidth(2, 185);
    m_planTree->setColumnWidth(3, 82);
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

    // Footer buttons (§10)
    auto* foot = new QHBoxLayout();
    m_detailsBtn = new QPushButton("View Details", this);
    m_recalcBtn = new QPushButton("Recalculate Plan", this);
    foot->addWidget(m_detailsBtn);
    foot->addWidget(m_recalcBtn);
    foot->addStretch();

    m_officialBtn = new QPushButton("Open Official Page", this);
    m_officialBtn->setVisible(false);
    m_installBtn = new QPushButton("Install All Required", this);
    m_installBtn->setObjectName("PrimaryBtn");
    m_installBtn->setEnabled(false);
    m_cancelBtn = new QPushButton("Cancel", this);

    foot->addWidget(m_officialBtn);
    foot->addWidget(m_installBtn);
    foot->addWidget(m_cancelBtn);
    root->addLayout(foot);

    connect(m_versionCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &DependencyDialog::onVersionChanged);
    connect(m_planTree, &QTreeWidget::itemChanged, this, &DependencyDialog::onTreeItemChanged);
    connect(m_recalcBtn, &QPushButton::clicked, this, &DependencyDialog::onRecalculateClicked);
    connect(m_detailsBtn, &QPushButton::clicked, this, &DependencyDialog::onViewDetailsClicked);
    connect(m_installBtn, &QPushButton::clicked, this, &DependencyDialog::onInstallClicked);
    connect(m_officialBtn, &QPushButton::clicked, this, [this]() {
        QString url = m_project.websiteUrl;
        for (const auto& c : m_lastResult.conflicts) {
            if (!c.officialPageUrl.isEmpty()) { url = c.officialPageUrl; break; }
        }
        const QUrl u(url.trimmed());
        if (u.isValid() && u.scheme().toLower() == "https") QDesktopServices::openUrl(u);
    });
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
        m_coordinator = new DependencyResolutionCoordinator(&mgr, this);
        connect(m_coordinator, &DependencyResolutionCoordinator::progressMessage,
                this, &DependencyDialog::onResolutionProgress);
        connect(m_coordinator, &DependencyResolutionCoordinator::resolutionFinished,
                this, &DependencyDialog::onResolutionFinished);

        connect(&mgr, &ContentBrowserManager::versionsFinished, this, &DependencyDialog::onVersionsFinished);
        connect(&mgr.transactionService(), &ContentTransactionService::transactionProgress,
                this, &DependencyDialog::onTransactionProgress);
        connect(&mgr.transactionService(), &ContentTransactionService::transactionFinished,
                this, &DependencyDialog::onTransactionFinished);

        mgr.fetchVersions(m_project.providerId, m_project.projectId);
    }
}

DependencyDialog::~DependencyDialog() {
    if (m_coordinator) m_coordinator->cancel();
}

QVector<ContentPinRecord> DependencyDialog::loadProfilePins() const {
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

void DependencyDialog::onVersionsFinished(ProviderId pid,
                                          const QString& projectId,
                                          const QVector<RemoteVersionInfo>& versions,
                                          bool /*fromCache*/,
                                          bool /*cacheExpired*/,
                                          const QString& errorMessage) {
    if (pid != m_project.providerId || projectId.compare(m_project.projectId, Qt::CaseInsensitive) != 0) return;

    // Ignore subsequent notifications from coordinator's own dependency fetches once combo is populated
    if (!m_versions.isEmpty()) return;

    m_versions = versions;
    m_versionCombo->blockSignals(true);
    m_versionCombo->clear();

    if (!errorMessage.isEmpty()) {
        m_summaryLabel->setText(QString("Failed to load releases: %1").arg(errorMessage));
        m_versionCombo->blockSignals(false);
        return;
    }
    if (m_versions.isEmpty()) {
        m_summaryLabel->setText("No downloadable releases were found for this project.");
        m_versionCombo->blockSignals(false);
        return;
    }

    int chosenIdx = -1;
    for (int i = 0; i < m_versions.size(); ++i) {
        const auto& v = m_versions[i];
        QString label = QString("%1 [%2]").arg(v.versionNumber.isEmpty() ? v.name : v.versionNumber,
                                               remoteReleaseChannelName(v.channel));
        if (!v.mcVersions.isEmpty()) label += " · MC " + v.mcVersions.mid(0, 3).join(", ");
        if (!v.loaders.isEmpty()) label += " · " + v.loaders.join("/");
        if (!v.allowsDirectDownload) label += " · External Only";
        m_versionCombo->addItem(label);
        if (!m_preselectedVersionId.isEmpty() && v.versionId == m_preselectedVersionId) {
            chosenIdx = i;
        }
    }

    if (chosenIdx < 0) {
        const GameProfile* prof = m_state ? m_state->findTarget(m_targetProfileId) : nullptr;
        chosenIdx = ContentBrowserManager::selectBestVersionIndex(m_versions, prof, m_project.contentType);
    }
    m_versionCombo->setCurrentIndex(qBound(0, chosenIdx, m_versions.size() - 1));
    m_versionCombo->blockSignals(false);

    startPlanResolution();
}

void DependencyDialog::onVersionChanged(int /*idx*/) {
    m_selectedOptionalKeys.clear();
    m_allowEnableDisabledKeys.clear();
    startPlanResolution();
}

void DependencyDialog::onRecalculateClicked() {
    startPlanResolution();
}

void DependencyDialog::startPlanResolution() {
    const int idx = m_versionCombo->currentIndex();
    if (idx < 0 || idx >= m_versions.size() || !m_state || !m_coordinator) {
        m_installBtn->setEnabled(false);
        return;
    }
    const auto* prof = m_state->findTarget(m_targetProfileId);
    if (!prof) {
        m_summaryLabel->setText("Destination profile not found.");
        m_installBtn->setEnabled(false);
        return;
    }

    m_planResolved = false;
    m_installBtn->setEnabled(false);
    m_recalcBtn->setEnabled(false);
    m_summaryLabel->setText("Resolving dependency graph and compatibility constraints...");
    m_summaryLabel->setStyleSheet({});

    DependencyResolutionRequest req;
    req.profile = *prof;
    req.installedSnapshot = m_state->installedContentService().snapshot(m_targetProfileId);
    req.pins = loadProfilePins();
    req.selectedOptionalKeys = m_selectedOptionalKeys;
    req.allowEnableDisabledKeys = m_allowEnableDisabledKeys;
    req.allowOverridePinKeys = m_allowOverridePinKeys;
    req.defaultAllowedChannels = ReleaseChannelFlag::Release;

    RequestedInstallTarget target;
    target.providerId = m_project.providerId;
    target.projectId = m_project.projectId;
    target.preferredVersionId = m_versions[idx].versionId;
    target.contentType = m_project.contentType;
    if (m_project.contentType == ContentType::DataPack) {
        target.worldFolder = m_worldCombo->currentData().toString();
    }
    req.targets.push_back(target);

    m_coordinator->startResolution(req);
}

void DependencyDialog::onResolutionProgress(const QString& text) {
    m_summaryLabel->setText(text);
}

void DependencyDialog::onResolutionFinished(const DependencyResolutionResult& result) {
    m_lastResult = result;
    m_planResolved = true;
    m_recalcBtn->setEnabled(true);
    renderResolutionTree();
}

void DependencyDialog::renderResolutionTree() {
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

    auto addActionRow = [](QTreeWidgetItem* parent, const PlannedContentAction& a) {
        auto* row = new QTreeWidgetItem(parent);
        row->setText(0, a.project.name);
        row->setText(1, a.existingVersion.isEmpty() ? "—" : a.existingVersion);
        row->setText(2, a.selectedVersion.versionNumber.isEmpty() ? a.selectedVersion.name : a.selectedVersion.versionNumber);
        row->setText(3, providerDisplayName(a.project.providerId));
        row->setText(4, a.kind == PlannedActionKind::EnableDisabledDependency
                            ? "Local"
                            : formatBytesShort(a.selectedFile.sizeBytes));
        QString note = a.reason;
        if (a.compatibilityUnknown) note = "[Unknown Compat] " + note;
        row->setText(5, note);

        row->setData(0, kRoleItemKind, "action");
        row->setData(0, kRoleProjectKey, a.projectKey());
        row->setData(0, kRoleProviderId, static_cast<int>(a.project.providerId));
        row->setData(0, kRoleProjectId, a.project.projectId);
        row->setData(0, kRoleProjectName, a.project.name);
        row->setData(0, kRoleContentType, static_cast<int>(a.project.contentType));
        return row;
    };

    QVector<PlannedContentAction> mainActs, reqActs, updActs, optActs;
    for (const auto& a : m_lastResult.actions) {
        switch (a.kind) {
            case PlannedActionKind::InstallMain:               mainActs.push_back(a); break;
            case PlannedActionKind::InstallRequiredDependency: reqActs.push_back(a); break;
            case PlannedActionKind::UpdateExisting:
            case PlannedActionKind::EnableDisabledDependency:  updActs.push_back(a); break;
            case PlannedActionKind::InstallOptionalDependency: optActs.push_back(a); break;
            case PlannedActionKind::AlreadySatisfied:          break;
        }
    }

    if (!mainActs.isEmpty()) {
        auto* g = makeGroup(QString("Main Content (%1)").arg(mainActs.size()));
        for (const auto& a : mainActs) addActionRow(g, a);
    }

    if (!reqActs.isEmpty()) {
        auto* g = makeGroup(QString("New Required Dependencies (%1 — selected automatically)").arg(reqActs.size()));
        for (const auto& a : reqActs) addActionRow(g, a);
    }

    // Updates & Disabled-dep confirmations
    bool hasDisabledConfirm = false;
    for (const auto& c : m_lastResult.conflicts) {
        if (c.kind == DependencyConflictKind::DisabledDependencyNeedsConfirmation) hasDisabledConfirm = true;
    }
    if (!updActs.isEmpty() || hasDisabledConfirm) {
        auto* g = makeGroup("Dependencies Requiring Updates / Enabling");
        for (const auto& a : updActs) addActionRow(g, a);
        for (const auto& c : m_lastResult.conflicts) {
            if (c.kind != DependencyConflictKind::DisabledDependencyNeedsConfirmation) continue;
            auto* row = new QTreeWidgetItem(g);
            row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
            row->setCheckState(0, m_allowEnableDisabledKeys.contains(c.projectKey) ? Qt::Checked : Qt::Unchecked);
            row->setText(0, c.displayName + " (Currently Disabled)");
            row->setText(1, "Disabled");
            row->setText(2, "Enable");
            row->setText(3, "Local");
            row->setText(4, "0 B");
            row->setText(5, "Check to confirm re-enabling this installed dependency, then Recalculate Plan.");
            row->setData(0, kRoleItemKind, "enable_disabled");
            row->setData(0, kRoleProjectKey, c.projectKey);
        }
    }

    if (!m_lastResult.optionalChoices.isEmpty()) {
        auto* g = makeGroup(QString("Optional Dependencies (%1 — select & Recalculate Plan)").arg(m_lastResult.optionalChoices.size()));
        for (const auto& opt : m_lastResult.optionalChoices) {
            auto* row = new QTreeWidgetItem(g);
            if (!opt.alreadyInstalled && opt.compatibleAvailable) {
                row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
                row->setCheckState(0, m_selectedOptionalKeys.contains(opt.projectKey()) ? Qt::Checked : Qt::Unchecked);
            }
            row->setText(0, opt.displayName);
            row->setText(1, opt.alreadyInstalled ? "Installed" : "—");
            row->setText(2, opt.proposedVersion.isEmpty() ? "—" : opt.proposedVersion);
            row->setText(3, providerDisplayName(opt.providerId));
            row->setText(4, formatBytesShort(opt.downloadSizeBytes));
            row->setText(5, opt.note + (opt.requestedBy.isEmpty() ? QString() : (" (for " + opt.requestedBy.join(", ") + ")")));

            row->setData(0, kRoleItemKind, "optional");
            row->setData(0, kRoleProjectKey, opt.projectKey());
            row->setData(0, kRoleProviderId, static_cast<int>(opt.providerId));
            row->setData(0, kRoleProjectId, opt.projectId);
            row->setData(0, kRoleProjectName, opt.displayName);
            row->setData(0, kRoleContentType, static_cast<int>(ContentType::Mod));
        }
    }

    if (!m_lastResult.satisfiedDependencies.isEmpty()) {
        auto* g = makeGroup(QString("Already Satisfied Dependencies (%1 — reused)").arg(m_lastResult.satisfiedDependencies.size()));
        for (const auto& s : m_lastResult.satisfiedDependencies) {
            auto* row = addActionRow(g, s);
            row->setText(4, "Reused");
        }
    }

    if (!m_lastResult.conflicts.isEmpty() || !m_lastResult.unresolvedRelationships.isEmpty()) {
        auto* g = makeGroup(QString("Conflicts && Unresolved (%1)")
                                .arg(m_lastResult.conflicts.size() + m_lastResult.unresolvedRelationships.size()));
        for (const auto& c : m_lastResult.conflicts) {
            auto* row = new QTreeWidgetItem(g);
            row->setText(0, c.displayName.isEmpty() ? c.projectKey : c.displayName);
            row->setText(1, "—");
            row->setText(2, dependencyConflictKindName(c.kind));
            row->setText(3, "Conflict");
            row->setText(4, c.blocking ? "BLOCKING" : "Warn");
            row->setText(5, c.explanation);
            row->setForeground(2, QBrush(QColor("#ef4444")));
            row->setForeground(4, QBrush(QColor("#ef4444")));
            row->setData(0, kRoleItemKind, "conflict");
            row->setData(0, kRoleProjectKey, c.projectKey);
        }
        for (const QString& u : m_lastResult.unresolvedRelationships) {
            auto* row = new QTreeWidgetItem(g);
            row->setText(0, "Unresolved Relationship");
            row->setText(5, u);
        }
    }

    m_rebuildingTree = false;

    // Update summary & buttons
    m_sizeLabel->setText(QString("Estimated Download: %1").arg(formatBytesShort(m_lastResult.estimatedDownloadBytes)));

    bool showOfficial = false;
    for (const auto& c : m_lastResult.conflicts) {
        if (c.kind == DependencyConflictKind::DistributionRestricted || !c.officialPageUrl.isEmpty()) {
            showOfficial = true;
        }
    }
    m_officialBtn->setVisible(showOfficial);

    const bool profileLocked = m_state && m_state->installedContentService().isProfileLockedForModification(m_targetProfileId);
    if (profileLocked) {
        m_summaryLabel->setText(QString::fromUtf8("⚠ Destination profile is currently running Minecraft. Close the game before installing."));
        m_summaryLabel->setStyleSheet("color: #f59e0b; font-weight: 500;");
        m_installBtn->setEnabled(false);
    } else if (m_lastResult.hasBlockingConflicts || !m_lastResult.solved) {
        m_summaryLabel->setText(QString::fromUtf8("✕ Blocking conflict(s) prevent installing this plan. Resolve conflicts above and Recalculate Plan."));
        m_summaryLabel->setStyleSheet("color: #ef4444; font-weight: 600;");
        m_installBtn->setEnabled(false);
    } else if (m_lastResult.actions.isEmpty()) {
        m_summaryLabel->setText(QString::fromUtf8("✓ All selected content and dependencies are already installed and satisfied."));
        m_summaryLabel->setStyleSheet("color: #22c55e; font-weight: 500;");
        m_installBtn->setEnabled(false);
    } else {
        QString msg = QString::fromUtf8("✓ Ready: %1 file operation(s) planned").arg(m_lastResult.actions.size());
        if (!reqActs.isEmpty()) msg += QString(" (including %1 required dependency/dependencies)").arg(reqActs.size());
        if (!m_lastResult.satisfiedDependencies.isEmpty()) {
            msg += QString(" · %1 already satisfied").arg(m_lastResult.satisfiedDependencies.size());
        }
        if (!m_lastResult.warnings.isEmpty()) {
            msg += QString::fromUtf8("\n⚠ ") + m_lastResult.warnings.first();
            m_summaryLabel->setStyleSheet("color: #f59e0b; font-weight: 500;");
        } else {
            m_summaryLabel->setStyleSheet("color: #22c55e; font-weight: 500;");
        }
        m_summaryLabel->setText(msg);
        m_installBtn->setText(m_lastResult.actions.size() > 1
                                  ? QString("Install All Required (%1)").arg(m_lastResult.actions.size())
                                  : QString("Install"));
        m_installBtn->setEnabled(!m_installing);
    }
}

void DependencyDialog::onTreeItemChanged(QTreeWidgetItem* item, int column) {
    if (m_rebuildingTree || m_installing || !item || column != 0) return;
    const QString kind = item->data(0, kRoleItemKind).toString();
    const QString key = item->data(0, kRoleProjectKey).toString();
    if (key.isEmpty()) return;

    const bool checked = (item->checkState(0) == Qt::Checked);
    bool changed = false;
    if (kind == "optional") {
        if (checked) m_selectedOptionalKeys.insert(key);
        else m_selectedOptionalKeys.remove(key);
        changed = true;
    } else if (kind == "enable_disabled") {
        if (checked) m_allowEnableDisabledKeys.insert(key);
        else m_allowEnableDisabledKeys.remove(key);
        changed = true;
    }
    if (changed) {
        m_planResolved = false;
        if (m_installBtn) m_installBtn->setEnabled(false);
        if (!m_resolveScheduled) {
            m_resolveScheduled = true;
            QTimer::singleShot(0, this, [this]() {
                m_resolveScheduled = false;
                if (!m_installing) startPlanResolution();
            });
        }
    }
}

void DependencyDialog::onViewDetailsClicked() {
    auto* cur = m_planTree->currentItem();
    RemoteProjectSummary target = m_project;
    if (cur && !cur->data(0, kRoleProjectId).toString().isEmpty()) {
        target.providerId = static_cast<ProviderId>(cur->data(0, kRoleProviderId).toInt());
        target.projectId = cur->data(0, kRoleProjectId).toString();
        target.name = cur->data(0, kRoleProjectName).toString();
        target.contentType = static_cast<ContentType>(cur->data(0, kRoleContentType).toInt());
    }
    ContentDetailDialog dlg(target, m_state, m_targetProfileId, this);
    dlg.exec();
}

void DependencyDialog::onInstallClicked() {
    if (!m_state || !m_lastResult.solved || m_lastResult.hasBlockingConflicts || m_lastResult.actions.isEmpty()) return;

    ContentTransactionPlan plan;
    plan.profileId = m_targetProfileId;
    plan.summaryLabel = m_lastResult.actions.size() > 1
                            ? QString("Install %1 (+%2 deps)").arg(m_project.name).arg(m_lastResult.actions.size() - 1)
                            : QString("Install %1").arg(m_project.name);
    plan.actions = m_lastResult.actions;
    plan.allowReplaceExistingCollision = m_replaceCollisionCheck->isChecked();

    QString err;
    m_installing = true;
    m_installBtn->setEnabled(false);
    m_recalcBtn->setEnabled(false);
    m_versionCombo->setEnabled(false);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    m_statusLabel->setVisible(true);
    m_statusLabel->setText(QString("Staging %1 file operation(s)...").arg(plan.actions.size()));

    if (!m_state->contentTransactionService().startTransaction(plan, m_state->isOfflineMode(), &err)) {
        m_installing = false;
        m_installBtn->setEnabled(true);
        m_recalcBtn->setEnabled(true);
        m_versionCombo->setEnabled(true);
        m_progress->setVisible(false);
        m_statusLabel->setText(err);
        QMessageBox::warning(this, "Cannot Start Installation", err);
    }
}

void DependencyDialog::onTransactionProgress(const QString& label, const DownloadBatchProgress& prog) {
    if (!m_installing) return;
    const int pct = prog.totalBytes > 0
                        ? qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99)
                        : (prog.totalFiles > 0 ? qBound(0, (prog.completedFiles * 100) / prog.totalFiles, 99) : 0);
    m_progress->setValue(pct);
    m_statusLabel->setText(QString("%1 — %2/%3 files (%4%)")
                               .arg(label).arg(prog.completedFiles).arg(prog.totalFiles).arg(pct));
}

void DependencyDialog::onTransactionFinished(const ContentTransactionResult& result) {
    if (!m_installing) return;
    m_installing = false;
    m_recalcBtn->setEnabled(true);
    m_versionCombo->setEnabled(true);

    if (result.ok) {
        m_progress->setValue(100);
        m_statusLabel->setText(QString::fromUtf8("✓ Completed: %1 installed, %2 updated, %3 enabled.")
                                   .arg(result.installedCount).arg(result.updatedCount).arg(result.enabledCount));
        if (m_state) {
            emit m_state->toastRequested("Content Installed",
                                         QString("Installed %1 (%2 file(s) applied cleanly).")
                                             .arg(m_project.name)
                                             .arg(result.installedCount + result.updatedCount + result.enabledCount));
        }
        accept();
    } else if (result.cancelled) {
        m_progress->setVisible(false);
        m_statusLabel->setText("Installation cancelled. Original profile files remain untouched.");
        m_installBtn->setEnabled(true);
    } else {
        m_progress->setVisible(false);
        m_statusLabel->setText(result.errorMessage);
        m_installBtn->setEnabled(true);
        QMessageBox::warning(this, result.rolledBack ? "Installation Rolled Back" : "Installation Failed",
                             result.errorMessage);
    }
}

} // namespace hiko
