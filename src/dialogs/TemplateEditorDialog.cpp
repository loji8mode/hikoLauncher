#include "TemplateEditorDialog.h"
#include "../core/ContentMetadataParser.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QSplitter>
#include <QUuid>
#include <QVBoxLayout>

namespace hiko {

// ================= TemplateEditorDialog (Real Reusable Content Preset Editor) =================

TemplateEditorDialog::TemplateEditorDialog(AppState* state,
                                           const ContentPreset* existing,
                                           QWidget* parent)
    : QDialog(parent), m_state(state) {
    if (existing) {
        m_working = *existing;
    } else {
        m_working.id = "preset-" + QUuid::createUuid().toString(QUuid::Id128).left(16);
        m_working.name = "New Content Preset";
        m_working.iconKey = "sakura";
        m_working.defaultPolicy = PresetVersionPolicy::CompatibleVersions;
        m_working.defaultChannels = ReleaseChannelFlag::Release;
    }

    setWindowTitle(existing ? ("Edit Preset — " + existing->name) : "Create Reusable Content Preset");
    resize(820, 600);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* info = new QLabel(
        "A <b>Preset</b> is a reusable collection of mods, packs, and optional configs that can be applied to any compatible Minecraft profile. "
        "Presets are never independently launchable profiles and never include worlds or credentials.",
        this);
    info->setWordWrap(true);
    info->setObjectName("MutedText");
    root->addWidget(info);

    auto* topCard = new QFrame(this);
    topCard->setObjectName("Card");
    auto* fl = new QFormLayout(topCard);
    fl->setContentsMargins(12, 10, 12, 10);
    fl->setSpacing(7);

    m_nameEdit = new QLineEdit(m_working.name, topCard);
    m_descEdit = new QLineEdit(m_working.description, topCard);
    m_descEdit->setPlaceholderText("Short description of what this preset provides...");

    auto* row1 = new QHBoxLayout();
    m_iconCombo = new QComboBox(topCard);
    m_iconCombo->addItems({"sakura", "emerald", "cube", "fabric", "forge", "neoforge", "vanilla"});
    m_iconCombo->setCurrentText(m_working.iconKey.isEmpty() ? "sakura" : m_working.iconKey);

    m_defaultPolicyCombo = new QComboBox(topCard);
    m_defaultPolicyCombo->addItem("Compatible Versions (Reusable — Recommended)", static_cast<int>(PresetVersionPolicy::CompatibleVersions));
    m_defaultPolicyCombo->addItem("Exact Versions (Strict)", static_cast<int>(PresetVersionPolicy::ExactVersion));
    m_defaultPolicyCombo->addItem("Mixed Policy (Per-Item)", static_cast<int>(PresetVersionPolicy::Mixed));
    const int pIdx = m_defaultPolicyCombo->findData(static_cast<int>(m_working.defaultPolicy));
    if (pIdx >= 0) m_defaultPolicyCombo->setCurrentIndex(pIdx);

    m_defaultChannelCombo = new QComboBox(topCard);
    const ReleaseChannelMask chRel = ReleaseChannelFlag::Release;
    const ReleaseChannelMask chRelBeta = ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta;
    const ReleaseChannelMask chAll = ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta | ReleaseChannelFlag::Alpha;
    m_defaultChannelCombo->addItem("Release Only", static_cast<int>(chRel.toInt()));
    m_defaultChannelCombo->addItem("Release + Beta", static_cast<int>(chRelBeta.toInt()));
    m_defaultChannelCombo->addItem("Release + Beta + Alpha", static_cast<int>(chAll.toInt()));
    const int cIdx = m_defaultChannelCombo->findData(static_cast<int>(m_working.defaultChannels.toInt()));
    if (cIdx >= 0) m_defaultChannelCombo->setCurrentIndex(cIdx);

    row1->addWidget(new QLabel("Icon:", topCard));
    row1->addWidget(m_iconCombo);
    row1->addWidget(new QLabel("Policy:", topCard));
    row1->addWidget(m_defaultPolicyCombo, 1);
    row1->addWidget(new QLabel("Channel:", topCard));
    row1->addWidget(m_defaultChannelCombo);

    auto* row2 = new QHBoxLayout();
    m_mcRestrictEdit = new QLineEdit(m_working.restrictedMcVersion, topCard);
    m_mcRestrictEdit->setPlaceholderText("Any MC Version (leave blank for cross-version reuse)");
    m_loaderRestrictCombo = new QComboBox(topCard);
    m_loaderRestrictCombo->addItem("Any Mod Loader (Cross-Loader)", -1);
    m_loaderRestrictCombo->addItem("Fabric Only", static_cast<int>(LoaderType::Fabric));
    m_loaderRestrictCombo->addItem("Forge Only", static_cast<int>(LoaderType::Forge));
    m_loaderRestrictCombo->addItem("NeoForge Only", static_cast<int>(LoaderType::NeoForge));
    const int lIdx = m_loaderRestrictCombo->findData(m_working.restrictedLoader);
    if (lIdx >= 0) m_loaderRestrictCombo->setCurrentIndex(lIdx);

    row2->addWidget(m_mcRestrictEdit, 1);
    row2->addWidget(m_loaderRestrictCombo);

    fl->addRow("Preset Name:", m_nameEdit);
    fl->addRow("Description:", m_descEdit);
    fl->addRow("Defaults:", row1);
    fl->addRow("Optional Restrictions:", row2);
    root->addWidget(topCard);

    // Entry toolbar
    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);
    auto* addFromProfBtn = new QPushButton("+ Add from Profile...", this);
    addFromProfBtn->setObjectName("PrimaryBtn");
    auto* addMrBtn = new QPushButton("+ Add Modrinth ID...", this);
    auto* addCfgBtn = new QPushButton("+ Add Config File...", this);
    auto* rmBtn = new QPushButton("Remove Selected", this);
    rmBtn->setObjectName("DangerBtn");
    bar->addWidget(addFromProfBtn);
    bar->addWidget(addMrBtn);
    bar->addWidget(addCfgBtn);
    bar->addStretch();
    bar->addWidget(rmBtn);
    root->addLayout(bar);

    m_entriesTable = new QTableWidget(0, 6, this);
    m_entriesTable->setHorizontalHeaderLabels({"Content Item", "Type", "Source / ID", "Preferred Version", "Version Policy", "Required"});
    m_entriesTable->horizontalHeader()->setStretchLastSection(true);
    m_entriesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_entriesTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_entriesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_entriesTable->setAlternatingRowColors(true);
    root->addWidget(m_entriesTable, 1);

    auto* btns = new QHBoxLayout();
    btns->addStretch();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* saveBtn = new QPushButton("Save Preset", this);
    saveBtn->setObjectName("PrimaryBtn");
    btns->addWidget(cancelBtn);
    btns->addWidget(saveBtn);
    root->addLayout(btns);

    connect(addFromProfBtn, &QPushButton::clicked, this, &TemplateEditorDialog::onAddFromProfileClicked);
    connect(addMrBtn, &QPushButton::clicked, this, &TemplateEditorDialog::onAddModrinthProjectClicked);
    connect(addCfgBtn, &QPushButton::clicked, this, &TemplateEditorDialog::onAddConfigFileClicked);
    connect(rmBtn, &QPushButton::clicked, this, &TemplateEditorDialog::onRemoveSelectedClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(saveBtn, &QPushButton::clicked, this, &TemplateEditorDialog::onSaveClicked);

    rebuildEntriesTable();
}

void TemplateEditorDialog::rebuildEntriesTable() {
    m_entriesTable->setRowCount(m_working.entries.size());
    for (int i = 0; i < m_working.entries.size(); ++i) {
        const auto& e = m_working.entries[i];
        auto* nameIt = new QTableWidgetItem(e.displayName.isEmpty() ? e.fileName : e.displayName);
        nameIt->setData(Qt::UserRole, i);
        m_entriesTable->setItem(i, 0, nameIt);

        const QString typeStr = e.isConfigFile ? "Config" : contentTypeName(e.contentType);
        m_entriesTable->setItem(i, 1, new QTableWidgetItem(typeStr));

        const QString srcStr = e.isConfigFile
                                   ? e.configRelativePath
                                   : (e.hasProviderIdentity
                                          ? QString("%1:%2").arg(providerDisplayName(e.providerId), e.projectId)
                                          : (e.managedLocalPath.isEmpty() ? "Unknown Source" : "Managed Local File"));
        m_entriesTable->setItem(i, 2, new QTableWidgetItem(srcStr));

        const QString verStr = e.isConfigFile ? "—"
                                              : (e.preferredVersionNumber.isEmpty()
                                                     ? (e.preferredVersionId.isEmpty() ? "Any Compatible" : e.preferredVersionId)
                                                     : e.preferredVersionNumber);
        m_entriesTable->setItem(i, 3, new QTableWidgetItem(verStr));

        auto* polCombo = new QComboBox(m_entriesTable);
        polCombo->addItem("Compatible", static_cast<int>(PresetVersionPolicy::CompatibleVersions));
        polCombo->addItem("Exact", static_cast<int>(PresetVersionPolicy::ExactVersion));
        polCombo->setCurrentIndex(e.versionPolicy == PresetVersionPolicy::ExactVersion ? 1 : 0);
        polCombo->setEnabled(!e.isConfigFile && e.hasProviderIdentity);
        connect(polCombo, &QComboBox::currentIndexChanged, this, [this, i, polCombo](int idx) {
            if (i >= 0 && i < m_working.entries.size()) {
                m_working.entries[i].versionPolicy = static_cast<PresetVersionPolicy>(polCombo->itemData(idx).toInt());
            }
        });
        m_entriesTable->setCellWidget(i, 4, polCombo);

        auto* reqChk = new QCheckBox(e.required ? "Required" : "Optional", m_entriesTable);
        reqChk->setChecked(e.required);
        connect(reqChk, &QCheckBox::toggled, this, [this, i, reqChk](bool on) {
            if (i >= 0 && i < m_working.entries.size()) {
                m_working.entries[i].required = on;
                reqChk->setText(on ? "Required" : "Optional");
            }
        });
        m_entriesTable->setCellWidget(i, 5, reqChk);
    }
    m_entriesTable->resizeColumnsToContents();
    m_entriesTable->setColumnWidth(0, 195);
    m_entriesTable->setColumnWidth(2, 165);
    m_entriesTable->setColumnWidth(4, 108);
}

void TemplateEditorDialog::onAddFromProfileClicked() {
    if (!m_state || m_state->targets().isEmpty()) {
        QMessageBox::information(this, "No Profiles", "Create a profile first to import items from it.");
        return;
    }
    QStringList names;
    QStringList ids;
    for (const auto& t : m_state->targets()) {
        names << QString("%1 (%2 · %3)").arg(t.name, t.mcVersion, loaderName(t.loader));
        ids << t.id;
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, "Add Content from Profile", "Choose source profile:", names, 0, false, &ok);
    if (!ok) return;
    const int idx = names.indexOf(chosen);
    if (idx < 0) return;

    const QString pid = ids[idx];
    const auto snap = m_state->installedContentService().snapshot(pid);
    auto appendItems = [&](const QVector<InstalledContentItem>& list, ContentType ct) {
        for (const auto& it : list) {
            PresetEntry e;
            e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            e.contentType = ct;
            e.displayName = it.displayName;
            e.fileName = it.fileName;
            e.sha1 = it.sha1;
            e.sha512 = it.sha512;
            e.preferredVersionId = it.versionId;
            e.preferredVersionNumber = it.version;
            e.versionPolicy = PresetVersionPolicy::CompatibleVersions;
            e.required = true;
            ProviderId prov = ProviderId::LocalFiles;
            if (!it.providerId.isEmpty() && !it.projectId.isEmpty() && providerIdFromKey(it.providerId, &prov)
                && (prov == ProviderId::Modrinth || prov == ProviderId::CurseForge)) {
                e.providerId = prov;
                e.projectId = it.projectId;
                e.hasProviderIdentity = true;
            } else if (!it.isDirectory && QFileInfo::exists(it.absolutePath)) {
                e.managedLocalPath = m_state->presetService().storeManagedFileForPreset(m_working.id, it.absolutePath, it.fileName);
            }
            m_working.entries.push_back(std::move(e));
        }
    };
    appendItems(snap.mods, ContentType::Mod);
    appendItems(snap.resourcePacks, ContentType::ResourcePack);
    appendItems(snap.shaderPacks, ContentType::ShaderPack);
    rebuildEntriesTable();
}

void TemplateEditorDialog::onAddModrinthProjectClicked() {
    bool ok = false;
    const QString projId = QInputDialog::getText(
        this, "Add Modrinth Project",
        "Enter Modrinth project ID or slug (e.g. gvQqBUqZ for Lithium, uXXizFIs for FerriteCore):",
        QLineEdit::Normal, "", &ok).trimmed();
    if (!ok || projId.isEmpty()) return;

    QStringList types = {"Mod", "Resource Pack", "Shader Pack"};
    const QString ctStr = QInputDialog::getItem(this, "Content Type", "Select content type:", types, 0, false, &ok);
    if (!ok) return;

    PresetEntry e;
    e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.contentType = (ctStr == "Resource Pack") ? ContentType::ResourcePack
                    : (ctStr == "Shader Pack") ? ContentType::ShaderPack : ContentType::Mod;
    e.displayName = projId;
    e.providerId = ProviderId::Modrinth;
    e.projectId = projId;
    e.hasProviderIdentity = true;
    e.versionPolicy = PresetVersionPolicy::CompatibleVersions;
    e.required = true;
    m_working.entries.push_back(std::move(e));
    rebuildEntriesTable();
}

void TemplateEditorDialog::onAddConfigFileClicked() {
    if (!m_state) return;
    const QString src = QFileDialog::getOpenFileName(this, "Select Configuration File to Retain in Preset", QString(),
                                                     "Config Files (*.json *.toml *.cfg *.properties *.txt *.yml *.yaml);;All Files (*)");
    if (src.isEmpty()) return;
    bool ok = false;
    const QString defRel = "config/" + QFileInfo(src).fileName();
    const QString rel = QInputDialog::getText(
        this, "Destination Config Path",
        "Relative destination path inside target profile's game directory (never saves/ or credentials):",
        QLineEdit::Normal, defRel, &ok).trimmed();
    if (!ok || rel.isEmpty()) return;

    QString err;
    const QString stored = m_state->presetService().storeManagedFileForPreset(m_working.id, src, rel, &err);
    if (stored.isEmpty()) {
        QMessageBox::warning(this, "Invalid Config File", err);
        return;
    }

    PresetEntry e;
    e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    e.displayName = rel;
    e.fileName = QFileInfo(src).fileName();
    e.isConfigFile = true;
    e.configRelativePath = rel;
    e.managedLocalPath = stored;
    e.required = false;
    m_working.entries.push_back(std::move(e));
    rebuildEntriesTable();
}

void TemplateEditorDialog::onRemoveSelectedClicked() {
    QSet<int> rows;
    for (auto* it : m_entriesTable->selectedItems()) rows.insert(it->row());
    QList<int> sorted = rows.values();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    for (int r : sorted) {
        if (r >= 0 && r < m_working.entries.size()) m_working.entries.removeAt(r);
    }
    rebuildEntriesTable();
}

void TemplateEditorDialog::onSaveClicked() {
    const QString name = m_nameEdit->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, "Name Required", "Preset name cannot be empty.");
        return;
    }
    m_working.name = name;
    m_working.description = m_descEdit->text().trimmed();
    m_working.iconKey = m_iconCombo->currentText();
    m_working.restrictedMcVersion = m_mcRestrictEdit->text().trimmed();
    m_working.restrictedLoader = m_loaderRestrictCombo->currentData().toInt();
    m_working.defaultPolicy = static_cast<PresetVersionPolicy>(m_defaultPolicyCombo->currentData().toInt());
    m_working.defaultChannels = ReleaseChannelMask::fromInt(m_defaultChannelCombo->currentData().toInt());
    accept();
}

// ================= ApplyTemplatePreviewDialog (Real Multi-Profile Cross-Version Preset Apply) =================

ApplyTemplatePreviewDialog::ApplyTemplatePreviewDialog(const ContentPreset& preset,
                                                       AppState* state,
                                                       const QString& defaultProfileId,
                                                       QWidget* parent)
    : QDialog(parent), m_preset(preset), m_state(state) {
    setWindowTitle(QString("Apply Preset — %1").arg(preset.name));
    resize(920, 650);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* hdr = new QLabel(
        QString("<b>Apply Preset '%1'</b> — Independently resolves compatible versions & dependencies per selected profile. "
                "Existing Minecraft versions, loaders, unrelated mods, and worlds are never modified or removed.")
            .arg(preset.name.toHtmlEscaped()),
        this);
    hdr->setWordWrap(true);
    root->addWidget(hdr);

    auto* split = new QSplitter(Qt::Horizontal, this);
    split->setChildrenCollapsible(false);

    // Left: Multi-profile destination selector (§23)
    auto* leftWrap = new QFrame(split);
    leftWrap->setObjectName("Card");
    leftWrap->setMinimumWidth(240);
    auto* ll = new QVBoxLayout(leftWrap);
    ll->setContentsMargins(10, 10, 10, 10);
    ll->setSpacing(6);
    auto* pTitle = new QLabel("<b>Destination Profiles</b>", leftWrap);
    ll->addWidget(pTitle);

    m_profileCheckList = new QListWidget(leftWrap);
    if (m_state) {
        const QString defId = defaultProfileId.isEmpty() ? m_state->browseTargetProfileId() : defaultProfileId;
        for (const auto& t : m_state->targets()) {
            auto* it = new QListWidgetItem(
                QString("%1\nMC %2 · %3").arg(t.name, t.mcVersion, loaderName(t.loader)),
                m_profileCheckList);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setData(Qt::UserRole, t.id);
            it->setCheckState(t.id == defId ? Qt::Checked : Qt::Unchecked);
        }
    }
    ll->addWidget(m_profileCheckList, 1);
    split->addWidget(leftWrap);

    // Right: Per-profile resolved compatibility preview tree (§21)
    auto* rightWrap = new QWidget(split);
    auto* rl = new QVBoxLayout(rightWrap);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(6);

    auto* sumRow = new QHBoxLayout();
    m_summaryLbl = new QLabel("Resolving preset compatibility for selected profile(s)...", rightWrap);
    m_summaryLbl->setWordWrap(true);
    m_sizeLbl = new QLabel(rightWrap);
    m_sizeLbl->setObjectName("MutedText");
    sumRow->addWidget(m_summaryLbl, 1);
    sumRow->addWidget(m_sizeLbl);
    rl->addLayout(sumRow);

    m_tree = new QTreeWidget(rightWrap);
    m_tree->setColumnCount(5);
    m_tree->setHeaderLabels({"Profile / Item", "Policy", "Proposed", "Size", "Status / Notes"});
    m_tree->setRootIsDecorated(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(0, 210);
    m_tree->setColumnWidth(1, 88);
    m_tree->setColumnWidth(2, 145);
    m_tree->setColumnWidth(3, 72);
    rl->addWidget(m_tree, 1);

    m_overwriteCfgChk = new QCheckBox("Allow overwriting existing configuration files (existing configs are preserved when unchecked)", rightWrap);
    m_overwriteCfgChk->setChecked(false);
    rl->addWidget(m_overwriteCfgChk);

    split->addWidget(rightWrap);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 8);
    root->addWidget(split, 1);

    m_progress = new QProgressBar(this);
    m_progress->setVisible(false);
    root->addWidget(m_progress);

    m_statusLbl = new QLabel(this);
    m_statusLbl->setObjectName("MutedText");
    m_statusLbl->setWordWrap(true);
    root->addWidget(m_statusLbl);

    auto* btns = new QHBoxLayout();
    m_recalcBtn = new QPushButton("Recalculate Plan", this);
    m_applyBtn = new QPushButton("Apply Preset", this);
    m_applyBtn->setObjectName("PrimaryBtn");
    m_applyBtn->setEnabled(false);
    m_cancelBtn = new QPushButton("Cancel", this);
    btns->addWidget(m_recalcBtn);
    btns->addStretch();
    btns->addWidget(m_applyBtn);
    btns->addWidget(m_cancelBtn);
    root->addLayout(btns);

    if (m_state) {
        m_coordinator = new PresetApplicationCoordinator(
            &m_state->presetService(), &m_state->profileRepository(),
            &m_state->installedContentService(), &m_state->contentUpdateService(),
            &m_state->contentBrowserManager(), &m_state->dataPaths(), this);
        connect(m_coordinator, &PresetApplicationCoordinator::resolutionProgress,
                this, &ApplyTemplatePreviewDialog::onResolutionProgress);
        connect(m_coordinator, &PresetApplicationCoordinator::allPlansFinished,
                this, &ApplyTemplatePreviewDialog::onAllPlansFinished);
        connect(&m_state->contentTransactionService(), &ContentTransactionService::transactionProgress,
                this, &ApplyTemplatePreviewDialog::onTransactionProgress);
        connect(&m_state->contentTransactionService(), &ContentTransactionService::transactionFinished,
                this, &ApplyTemplatePreviewDialog::onTransactionFinished);
    }

    connect(m_profileCheckList, &QListWidget::itemChanged, this, &ApplyTemplatePreviewDialog::onTargetListChanged);
    connect(m_tree, &QTreeWidget::itemChanged, this, &ApplyTemplatePreviewDialog::onPreviewTreeChanged);
    connect(m_overwriteCfgChk, &QCheckBox::toggled, this, [this](bool) { startResolution(); });
    connect(m_recalcBtn, &QPushButton::clicked, this, &ApplyTemplatePreviewDialog::onRecalculateClicked);
    connect(m_applyBtn, &QPushButton::clicked, this, &ApplyTemplatePreviewDialog::onApplyClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_applying && m_state) {
            m_state->contentTransactionService().cancelActiveTransaction();
        } else {
            reject();
        }
    });

    startResolution();
}

ApplyTemplatePreviewDialog::~ApplyTemplatePreviewDialog() {
    if (m_coordinator) m_coordinator->cancel();
}

QStringList ApplyTemplatePreviewDialog::checkedProfileIds() const {
    QStringList ids;
    for (int i = 0; i < m_profileCheckList->count(); ++i) {
        auto* it = m_profileCheckList->item(i);
        if (it && it->checkState() == Qt::Checked) {
            ids << it->data(Qt::UserRole).toString();
        }
    }
    return ids;
}

void ApplyTemplatePreviewDialog::onTargetListChanged(QListWidgetItem*) {
    if (!m_applying) startResolution();
}

void ApplyTemplatePreviewDialog::onRecalculateClicked() {
    startResolution();
}

void ApplyTemplatePreviewDialog::startResolution() {
    if (!m_coordinator) return;
    const QStringList pids = checkedProfileIds();
    m_plansReady = false;
    m_plans.clear();
    m_applyBtn->setEnabled(false);
    m_tree->clear();

    if (pids.isEmpty()) {
        m_summaryLbl->setText("Select at least one destination profile on the left.");
        m_summaryLbl->setStyleSheet("");
        return;
    }

    m_summaryLbl->setText(QString("Resolving preset '%1' independently for %2 profile(s)...").arg(m_preset.name).arg(pids.size()));
    m_summaryLbl->setStyleSheet("");
    m_progress->setVisible(true);
    m_progress->setRange(0, 0);
    m_coordinator->resolveForProfiles(m_preset, pids, m_excludedEntryIds, m_selectedOptDepKeys, m_overwriteCfgChk->isChecked());
}

void ApplyTemplatePreviewDialog::onResolutionProgress(const QString& text) {
    m_statusLbl->setText(text);
}

void ApplyTemplatePreviewDialog::onAllPlansFinished(const QVector<PresetProfilePlan>& plans) {
    m_plans = plans;
    m_plansReady = true;
    m_progress->setVisible(false);
    renderPlansTree();
}

void ApplyTemplatePreviewDialog::renderPlansTree() {
    m_rebuilding = true;
    m_tree->clear();

    qint64 totalDl = 0;
    int readyProfiles = 0;
    int blockedProfiles = 0;
    int totalActions = 0;

    for (const auto& plan : m_plans) {
        totalDl += qMax<qint64>(0, plan.estimatedDownloadBytes);
        const int actCount = plan.dependencyResult.actions.size() + plan.localFileCopies.size() + plan.configPlans.size();
        totalActions += actCount;
        if (plan.hasBlockingIssues) ++blockedProfiles;
        else ++readyProfiles;

        auto* pNode = new QTreeWidgetItem(m_tree);
        pNode->setText(0, QString("%1 (MC %2 · %3)").arg(plan.profileName, plan.mcVersion, loaderName(plan.loader)));
        pNode->setText(4, plan.hasBlockingIssues ? "Blocked — see issues below" : QString("%1 change(s) ready").arg(actCount));
        QFont pf = pNode->font(0);
        pf.setBold(true);
        pNode->setFont(0, pf);
        pNode->setForeground(4, plan.hasBlockingIssues ? QColor("#ef4444") : QColor("#22c55e"));
        pNode->setExpanded(true);

        for (const auto& ri : plan.items) {
            auto* it = new QTreeWidgetItem(pNode);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(0, m_excludedEntryIds.contains(ri.entry.id) ? Qt::Unchecked : Qt::Checked);
            it->setText(0, ri.entry.displayName);
            it->setText(1, ri.entry.isConfigFile ? "Config" : (ri.entry.versionPolicy == PresetVersionPolicy::ExactVersion ? "Exact" : "Compatible"));
            it->setText(2, ri.proposedVersion.isEmpty() ? "—" : ri.proposedVersion);
            it->setText(3, ri.estimatedBytes > 0 ? ContentMetadataParser::formatByteSize(ri.estimatedBytes) : "—");
            it->setText(4, ri.explanation);
            it->setData(0, Qt::UserRole, ri.entry.id);
            it->setData(0, Qt::UserRole + 1, "entry");
            if (ri.blocksApplication) it->setForeground(4, QColor("#ef4444"));
            else if (ri.status == PresetItemPlanStatus::UnavailableForTarget || ri.status == PresetItemPlanStatus::ConfigConflict) {
                it->setForeground(4, QColor("#f59e0b"));
            } else if (ri.status == PresetItemPlanStatus::NewCompatible || ri.status == PresetItemPlanStatus::RequiresUpdate) {
                it->setForeground(4, QColor("#22c55e"));
            }
        }

        // Auto-resolved required dependencies (not already in preset directly)
        for (const auto& act : plan.dependencyResult.actions) {
            if (act.kind != PlannedActionKind::InstallRequiredDependency
                && act.kind != PlannedActionKind::InstallOptionalDependency) continue;
            auto* it = new QTreeWidgetItem(pNode);
            it->setText(0, QString("↳ %1 (Auto Dependency)").arg(act.project.name));
            it->setText(1, "Required Dep");
            it->setText(2, act.selectedVersion.versionNumber);
            it->setText(3, act.selectedFile.sizeBytes > 0 ? ContentMetadataParser::formatByteSize(act.selectedFile.sizeBytes) : "—");
            it->setText(4, act.reason);
            it->setForeground(4, QColor("#22c55e"));
        }

        for (const QString& b : plan.blockingReasons) {
            auto* it = new QTreeWidgetItem(pNode);
            it->setText(0, QString::fromUtf8("✕ Blocking Issue"));
            it->setText(4, b);
            it->setForeground(0, QColor("#ef4444"));
            it->setForeground(4, QColor("#ef4444"));
        }
    }

    m_sizeLbl->setText(QString("Estimated Download: %1").arg(ContentMetadataParser::formatByteSize(totalDl)));
    if (blockedProfiles > 0 && readyProfiles == 0) {
        m_summaryLbl->setText(QString::fromUtf8("✕ Preset application blocked on %1 profile(s). Uncheck unavailable required item(s) or adjust preset.").arg(blockedProfiles));
        m_summaryLbl->setStyleSheet("color: #ef4444; font-weight: 600;");
        m_applyBtn->setEnabled(false);
    } else if (blockedProfiles > 0) {
        m_summaryLbl->setText(QString::fromUtf8("⚠ %1 profile(s) ready, %2 blocked (only ready profiles will be applied).").arg(readyProfiles).arg(blockedProfiles));
        m_summaryLbl->setStyleSheet("color: #f59e0b; font-weight: 600;");
        m_applyBtn->setEnabled(!m_applying && totalActions > 0);
    } else {
        m_summaryLbl->setText(QString::fromUtf8("✓ Ready to apply preset to %1 profile(s) (%2 total operations) — transactional rollback protected.")
                                  .arg(readyProfiles).arg(totalActions));
        m_summaryLbl->setStyleSheet("color: #22c55e; font-weight: 500;");
        m_applyBtn->setEnabled(!m_applying && totalActions > 0);
    }
    m_statusLbl->setText("Review resolved changes above before applying.");
    m_rebuilding = false;
}

void ApplyTemplatePreviewDialog::onPreviewTreeChanged(QTreeWidgetItem* item, int column) {
    if (m_rebuilding || !item || column != 0) return;
    if (item->data(0, Qt::UserRole + 1).toString() != "entry") return;
    const QString eid = item->data(0, Qt::UserRole).toString();
    if (item->checkState(0) == Qt::Checked) m_excludedEntryIds.remove(eid);
    else m_excludedEntryIds.insert(eid);
    startResolution();
}

void ApplyTemplatePreviewDialog::onApplyClicked() {
    if (!m_state || !m_plansReady || m_applying) return;

    m_applyQueue.clear();
    m_applyResults.clear();
    for (const auto& p : m_plans) {
        if (!p.hasBlockingIssues) m_applyQueue.push_back(p);
    }
    if (m_applyQueue.isEmpty()) return;

    m_applying = true;
    m_applyBtn->setEnabled(false);
    m_recalcBtn->setEnabled(false);
    m_profileCheckList->setEnabled(false);
    m_progress->setVisible(true);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    applyNextProfileInQueue();
}

void ApplyTemplatePreviewDialog::applyNextProfileInQueue() {
    if (!m_applying || !m_state) return;
    if (m_applyQueue.isEmpty()) {
        m_applying = false;
        m_progress->setVisible(false);
        int okCnt = 0, failCnt = 0;
        QStringList notes;
        for (const auto& r : m_applyResults) {
            if (r.ok) {
                ++okCnt;
                notes << QString("• %1: %2 installed, %3 updated, %4 config(s)")
                             .arg(r.profileName).arg(r.installedCount).arg(r.updatedCount).arg(r.configsAppliedCount);
            } else {
                ++failCnt;
                notes << QString("• %1 FAILED: %2").arg(r.profileName, r.errorMessage);
            }
        }
        emit m_state->toastRequested(
            failCnt == 0 ? "Preset Applied" : "Preset Applied with Issues",
            QString("Applied '%1' to %2 profile(s) (%3 failed).").arg(m_preset.name).arg(okCnt).arg(failCnt));
        if (okCnt > 0) accept();
        else {
            m_applyBtn->setEnabled(true);
            m_recalcBtn->setEnabled(true);
            m_profileCheckList->setEnabled(true);
            m_statusLbl->setText(notes.join("\n"));
        }
        return;
    }

    m_activeApplyPlan = m_applyQueue.takeFirst();
    m_statusLbl->setText(QString("Applying preset '%1' to '%2'...").arg(m_preset.name, m_activeApplyPlan.profileName));

    if (!m_activeApplyPlan.dependencyResult.actions.isEmpty()) {
        ContentTransactionPlan txnPlan;
        txnPlan.profileId = m_activeApplyPlan.profileId;
        txnPlan.summaryLabel = QString("Preset '%1' -> %2").arg(m_preset.name, m_activeApplyPlan.profileName);
        txnPlan.actions = m_activeApplyPlan.dependencyResult.actions;
        txnPlan.allowReplaceExistingCollision = true;

        QString immErr;
        if (!m_state->contentTransactionService().startTransaction(txnPlan, m_state->isOfflineMode(), &immErr)) {
            PresetApplyResult r;
            r.ok = false;
            r.profileId = m_activeApplyPlan.profileId;
            r.profileName = m_activeApplyPlan.profileName;
            r.errorMessage = immErr;
            m_applyResults.push_back(r);
            applyNextProfileInQueue();
        }
        return;
    }

    // No remote provider downloads needed for this profile — apply local/config extras directly!
    int cfgs = 0, locs = 0;
    QString err;
    const bool ok = m_state->presetService().applyStagedPresetExtras(
        m_activeApplyPlan, m_overwriteCfgChk->isChecked(), &cfgs, &locs, &err);
    PresetApplyResult r;
    r.ok = ok;
    r.profileId = m_activeApplyPlan.profileId;
    r.profileName = m_activeApplyPlan.profileName;
    r.installedCount = locs;
    r.configsAppliedCount = cfgs;
    r.errorMessage = err;
    m_applyResults.push_back(r);
    applyNextProfileInQueue();
}

void ApplyTemplatePreviewDialog::onTransactionProgress(const QString& label, const DownloadBatchProgress& prog) {
    if (!m_applying) return;
    m_statusLbl->setText(label);
    if (prog.totalBytes > 0) {
        m_progress->setValue(qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99));
    } else if (prog.totalFiles > 0) {
        m_progress->setValue(qBound(0, (prog.completedFiles * 100) / prog.totalFiles, 99));
    }
}

void ApplyTemplatePreviewDialog::onTransactionFinished(const ContentTransactionResult& res) {
    if (!m_applying || res.profileId != m_activeApplyPlan.profileId) return;

    PresetApplyResult pr;
    pr.profileId = m_activeApplyPlan.profileId;
    pr.profileName = m_activeApplyPlan.profileName;
    pr.cancelled = res.cancelled;
    pr.rolledBack = res.rolledBack;

    if (!res.ok) {
        pr.ok = false;
        pr.errorMessage = res.errorMessage;
        m_applyResults.push_back(pr);
        if (res.cancelled) m_applyQueue.clear();
        applyNextProfileInQueue();
        return;
    }

    int cfgs = 0, locs = 0;
    QString extraErr;
    const bool extraOk = m_state->presetService().applyStagedPresetExtras(
        m_activeApplyPlan, m_overwriteCfgChk->isChecked(), &cfgs, &locs, &extraErr);
    pr.ok = extraOk;
    pr.installedCount = res.installedCount + locs;
    pr.updatedCount = res.updatedCount;
    pr.configsAppliedCount = cfgs;
    pr.errorMessage = extraErr;
    m_applyResults.push_back(pr);
    applyNextProfileInQueue();
}

} // namespace hiko
