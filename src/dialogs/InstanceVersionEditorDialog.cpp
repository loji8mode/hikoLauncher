#include "InstanceVersionEditorDialog.h"
#include "DependencyDialog.h"
#include "../core/DependencyResolver.h"
#include "../core/DirectoryOpener.h"
#include "ContentUpdateDialog.h"
#include "CopyContentDialog.h"
#include "CreateServerWizard.h"
#include "JavaInstallDialog.h"
#include "ProfileExportDialog.h"
#include "SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"
#include "../widgets/ProfileMediaManager.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace hiko {

static QColor compatStatusColor(LocalCompatStatus s) {
    switch (s) {
        case LocalCompatStatus::Compatible: return QColor("#72D6A0");
        case LocalCompatStatus::Incompatible:
        case LocalCompatStatus::DuplicateModId: return QColor("#E57373");
        case LocalCompatStatus::MissingDependency:
        case LocalCompatStatus::DisabledDependency: return QColor("#E6B86A");
        case LocalCompatStatus::UnknownCompatibility: return QColor("#9FA8B3");
    }
    return QColor("#9FA8B3");
}

InstanceVersionEditorDialog::InstanceVersionEditorDialog(AppState* state,
                                                         const QString& targetId,
                                                         int initialSection,
                                                         QWidget* parent)
    : QDialog(parent), m_state(state), m_targetId(targetId) {
    if (auto* t = m_state->findTarget(targetId)) {
        m_working = *t;
        m_state->installedContentService().watchProfile(targetId);
        m_state->installedContentService().refreshProfileSync(targetId, false);
        if (auto* fresh = m_state->findTarget(targetId)) {
            m_working = *fresh;
        }
    }
    m_origMcVersion = m_working.mcVersion;
    m_origLoader = m_working.loader;
    m_origLoaderVersion = m_working.loaderVersion;

    setWindowTitle(QString("%1 — Profile Editor").arg(m_working.name));
    resize(1080, 690);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    // Header
    auto* hdr = new QFrame(this);
    hdr->setObjectName("Card");
    auto* hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(12, 10, 12, 10);
    hl->setSpacing(12);

    m_headerIconLbl = new QLabel(hdr);
    m_headerIconLbl->setPixmap(IconFactory::targetIcon(m_working, 40));
    hl->addWidget(m_headerIconLbl);

    auto* titleCol = new QVBoxLayout();
    auto* nameLbl = new QLabel(m_working.name, hdr);
    nameLbl->setObjectName("PageTitle");
    auto* metaLbl = new QLabel(
        QString("Minecraft %1  •  %2%3  •  %4")
            .arg(m_working.mcVersion, loaderName(m_working.loader),
                 m_working.loaderVersion.isEmpty() ? "" : (" " + m_working.loaderVersion),
                 m_working.gameDir.isEmpty() ? m_working.installPath : m_working.gameDir),
        hdr);
    metaLbl->setObjectName("SecondaryText");
    titleCol->addWidget(nameLbl);
    titleCol->addWidget(metaLbl);
    hl->addLayout(titleCol, 1);

    hl->addWidget(new Badge(profileOriginName(m_working.origin),
                            m_working.origin == ProfileOrigin::StandardVersion ? BadgeTone::Info : BadgeTone::Pink, hdr));
    hl->addWidget(new Badge(profileInstallStateName(m_working.installState),
                            m_working.installed ? BadgeTone::Green : BadgeTone::Warning, hdr));

    auto* selBtn = new QPushButton("Select on Home", hdr);
    selBtn->setObjectName("PrimaryBtn");
    connect(selBtn, &QPushButton::clicked, this, [this]() {
        if (!commitTargetChanges()) return;
        m_state->setSelectedTarget(m_working.id);
        accept();
    });
    hl->addWidget(selBtn);
    root->addWidget(hdr);

    // Main split: left section nav + right stacked content
    auto* body = new QHBoxLayout();
    body->setSpacing(12);

    m_sectionList = new QListWidget(this);
    m_sectionList->setFixedWidth(186);
    m_sectionList->addItems({
        "General",
        "Mods",
        "Resource Packs",
        "Shader Packs",
        "Data Packs",
        "Worlds",
        "Multiplayer Servers",
        "Java & Memory",
        "Launch Arguments",
        "Backups",
        "Logs",
        "Texture Packs (Legacy)"
    });

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(buildOverviewPage());
    m_stack->addWidget(buildModsPage());
    m_stack->addWidget(buildPacksPage(
        LocalContentType::ResourcePack, "Resource Packs",
        "Installed resource packs in resourcepacks/. Installing here does not automatically activate or reorder packs inside Minecraft."));
    m_stack->addWidget(buildPacksPage(
        LocalContentType::ShaderPack, "Shader Packs",
        "Installed shader packs in shaderpacks/. Shader rendering requires a shader mod (such as Iris or Oculus) and in-game selection."));
    m_stack->addWidget(buildDataPacksPage());
    m_stack->addWidget(buildWorldsPage());
    m_stack->addWidget(buildMpServersPage());
    m_stack->addWidget(buildJavaMemoryPage());
    m_stack->addWidget(buildLaunchSettingsPage());
    m_stack->addWidget(buildBackupsPage());
    m_stack->addWidget(buildLogsPage());
    m_stack->addWidget(buildPacksPage(
        LocalContentType::TexturePack, "Texture Packs (Legacy)",
        "Legacy pre-1.6 texture packs stored in texturepacks/ where applicable."));

    body->addWidget(m_sectionList);
    body->addWidget(m_stack, 1);
    root->addLayout(body, 1);

    connect(m_sectionList, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    m_sectionList->setCurrentRow(qBound(0, initialSection, m_sectionList->count() - 1));

    // Footer
    auto* footer = new QHBoxLayout();
    auto* note = new QLabel("Unified profile editor backed by InstalledContentService — local file changes take effect immediately.", this);
    note->setObjectName("MutedText");
    auto* cancelBtn = new QPushButton("Close", this);
    auto* saveBtn = new QPushButton("Save Changes", this);
    saveBtn->setObjectName("PrimaryBtn");
    footer->addWidget(note);
    footer->addStretch();
    footer->addWidget(cancelBtn);
    footer->addWidget(saveBtn);
    root->addLayout(footer);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(saveBtn, &QPushButton::clicked, this, [this]() {
        if (!commitTargetChanges()) return;
        accept();
    });

    connect(m_state, &AppState::installedContentChanged, this, [this](const QString& pid) {
        if (pid == m_targetId) refreshAllContentViews();
    });

    refreshAllContentViews();
}

InstanceVersionEditorDialog::~InstanceVersionEditorDialog() {
    if (m_state && !m_targetId.isEmpty() &&
        m_targetId != m_state->selectedTargetId() &&
        m_targetId != m_state->browseTargetProfileId()) {
        m_state->installedContentService().unwatchProfile(m_targetId);
    }
}

bool InstanceVersionEditorDialog::eventFilter(QObject* watched, QEvent* event) {
    auto matchTableType = [this](QObject* obj, LocalContentType* typeOut) -> bool {
        if (obj == m_modsTable || (m_modsTable && obj == m_modsTable->viewport())) {
            *typeOut = LocalContentType::Mod; return true;
        }
        if (obj == m_rpTable || (m_rpTable && obj == m_rpTable->viewport())) {
            *typeOut = LocalContentType::ResourcePack; return true;
        }
        if (obj == m_spTable || (m_spTable && obj == m_spTable->viewport())) {
            *typeOut = LocalContentType::ShaderPack; return true;
        }
        if (obj == m_dpTable || (m_dpTable && obj == m_dpTable->viewport())) {
            *typeOut = LocalContentType::DataPack; return true;
        }
        if (obj == m_tpTable || (m_tpTable && obj == m_tpTable->viewport())) {
            *typeOut = LocalContentType::TexturePack; return true;
        }
        if (obj == m_worldsTable || (m_worldsTable && obj == m_worldsTable->viewport())) {
            *typeOut = LocalContentType::World; return true;
        }
        return false;
    };

    LocalContentType dropType = LocalContentType::Mod;
    if (matchTableType(watched, &dropType)) {
        if (event->type() == QEvent::DragEnter) {
            auto* de = static_cast<QDragEnterEvent*>(event);
            if (de->mimeData()->hasUrls()) {
                de->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto* drop = static_cast<QDropEvent*>(event);
            QStringList paths;
            for (const QUrl& u : drop->mimeData()->urls()) {
                if (u.isLocalFile()) paths << u.toLocalFile();
            }
            if (!paths.isEmpty()) {
                importDroppedFiles(dropType, paths);
                drop->acceptProposedAction();
                return true;
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void InstanceVersionEditorDialog::refreshAllContentViews() {
    const auto snap = m_state->installedContentService().snapshot(m_targetId);
    if (m_diskSummaryLbl) {
        const int enabledMods = snap.enabledModCount();
        const QString modStr = (snap.mods.size() == enabledMods)
            ? QString("%1 mods").arg(snap.mods.size())
            : QString("%1 mods (%2 enabled)").arg(snap.mods.size()).arg(enabledMods);
        m_diskSummaryLbl->setText(
            QString("%1  •  %2 resource packs  •  %3 shaders  •  %4 worlds (%5 data packs)")
                .arg(modStr)
                .arg(snap.resourcePacks.size())
                .arg(snap.shaderPacks.size())
                .arg(snap.worlds.size())
                .arg(snap.totalDataPackCount()));
    }
    rebuildModsTable();
    rebuildPackTable(LocalContentType::ResourcePack);
    rebuildPackTable(LocalContentType::ShaderPack);
    rebuildPackTable(LocalContentType::TexturePack);
    rebuildWorldsTable();
    rebuildDataPacksWorldSelector();
    rebuildDataPacksTable();
}

void InstanceVersionEditorDialog::importDroppedFiles(LocalContentType type, const QStringList& paths) {
    auto& svc = m_state->installedContentService();
    if (type == LocalContentType::World) {
        for (const QString& p : paths) {
            QString created, err;
            const QFileInfo fi(p);
            const bool ok = fi.isDir()
                ? svc.importWorldFromFolder(m_targetId, p, &created, &err)
                : svc.importWorldFromZip(m_targetId, p, &created, &err);
            if (!ok) QMessageBox::warning(this, "Import World Failed", err);
        }
        return;
    }

    QStringList conflicts;
    QString err;
    if (type == LocalContentType::DataPack) {
        const QString wf = m_dpWorldCombo ? m_dpWorldCombo->currentData().toString() : QString();
        if (wf.isEmpty()) {
            QMessageBox::information(this, "Select a World", "Create or import a world first to add data packs.");
            return;
        }
        svc.importDataPacks(m_targetId, wf, paths, false, &conflicts, &err);
        if (!conflicts.isEmpty()) {
            const auto ans = QMessageBox::question(
                this, "Replace Existing Data Packs?",
                QString("%1 data pack(s) already exist in '%2/datapacks/':\n%3\n\nReplace them?")
                    .arg(conflicts.size()).arg(wf, conflicts.join(", ")));
            if (ans == QMessageBox::Yes) {
                svc.importDataPacks(m_targetId, wf, paths, true, nullptr, &err);
            }
        }
        if (!err.isEmpty()) QMessageBox::warning(this, "Add Data Packs", err);
        return;
    }

    svc.importFiles(m_targetId, type, paths, false, &conflicts, &err);
    if (!conflicts.isEmpty()) {
        const auto ans = QMessageBox::question(
            this, "Replace Existing Files?",
            QString("%1 file(s) already exist in this profile:\n%2\n\nReplace them?")
                .arg(conflicts.size()).arg(conflicts.join(", ")));
        if (ans == QMessageBox::Yes) {
            svc.importFiles(m_targetId, type, paths, true, nullptr, &err);
        }
    }
    if (!err.isEmpty()) QMessageBox::warning(this, "Import Local Content", err);
}

QStringList InstanceVersionEditorDialog::selectedRelativePaths(QTableWidget* table, int pathColumn) const {
    QStringList rels;
    if (!table || !table->selectionModel()) return rels;
    const auto rows = table->selectionModel()->selectedRows();
    for (const auto& idx : rows) {
        if (auto* it = table->item(idx.row(), pathColumn)) {
            const QString r = it->data(Qt::UserRole).toString();
            if (!r.isEmpty()) rels << r;
        }
    }
    return rels;
}

void InstanceVersionEditorDialog::showContentItemDetails(const InstalledContentItem& item) {
    QString sha1 = item.sha1;
    QString sha512 = item.sha512;
    if (!item.isDirectory && sha1.isEmpty()) {
        m_state->installedContentService().ensureItemHashes(m_targetId, item.type, item.relativePath, &sha1, &sha512);
    }

    QStringList lines;
    lines << QString("Name: %1").arg(item.displayName);
    lines << QString("File: %1").arg(item.fileName);
    lines << QString("Path: %1").arg(item.absolutePath);
    if (!item.modId.isEmpty()) lines << QString("Mod ID: %1").arg(item.modId);
    if (!item.additionalModIds.isEmpty()) lines << QString("Additional Provided IDs: %1").arg(item.additionalModIds.join(", "));
    if (!item.detectedLoader.isEmpty()) lines << QString("Detected Loader: %1").arg(item.detectedLoader);
    if (!item.version.isEmpty()) lines << QString("Version / Format: %1").arg(item.version);
    if (!item.authors.isEmpty()) lines << QString("Author(s): %1").arg(item.authors.join(", "));
    if (item.type == LocalContentType::Mod) {
        lines << QString("Enabled: %1").arg(item.enabled ? "Yes (.jar)" : "No (.jar.disabled)");
        lines << QString("Side: %1").arg(modSideName(item.side));
        if (!item.declaredMcVersionRange.isEmpty()) lines << QString("Declared Minecraft Range: %1").arg(item.declaredMcVersionRange);
    }
    lines << QString("Metadata Source: %1").arg(item.metadataSource);
    lines << QString("Compatibility: %1").arg(item.compatSummary);
    if (!item.compatDetails.isEmpty()) lines << "Notes: " + item.compatDetails.join(" ");
    lines << QString("Size: %1  •  Modified: %2").arg(item.sizeText, item.lastModifiedText);
    if (!sha1.isEmpty()) lines << QString("SHA-1: %1").arg(sha1);
    if (!sha512.isEmpty()) lines << QString("SHA-512: %1...").arg(sha512.left(48));
    if (!item.dependencies.isEmpty()) {
        QStringList depLines;
        for (const auto& d : item.dependencies) {
            depLines << QString("  • %1 %2 (%3)")
                            .arg(d.modId, d.versionRange.isEmpty() ? "*" : d.versionRange,
                                 d.required ? "required" : "optional");
        }
        lines << "" << "Declared Dependencies:" << depLines.join("\n");
    }
    if (!item.description.isEmpty()) lines << "" << item.description;
    QMessageBox::information(this, "Details — " + item.displayName, lines.join("\n"));
}

void InstanceVersionEditorDialog::showWorldDetails(const InstalledWorldItem& world) {
    QStringList lines;
    lines << QString("World Display Name (level.dat): %1").arg(world.displayName);
    lines << QString("Save Folder Name: %1").arg(world.folderName);
    lines << QString("Path: %1").arg(world.absolutePath);
    lines << QString("Minecraft Version: %1 (DataVersion %2)")
                 .arg(world.mcVersionName.isEmpty() ? "Unknown" : world.mcVersionName)
                 .arg(world.dataVersion);
    lines << QString("Game Mode: %1").arg(world.gameMode);
    if (!world.seedText.isEmpty()) lines << QString("Seed: %1").arg(world.seedText);
    lines << QString("Last Played: %1").arg(world.lastPlayedText);
    lines << QString("Folder Size: %1").arg(world.sizeText);
    lines << QString("Compatibility: %1").arg(world.compatibilityNote);
    lines << QString("Data Packs in datapacks/: %1").arg(world.dataPacks.size());
    if (!world.nbtEnabledDataPacks.isEmpty()) {
        lines << QString("level.dat Enabled Packs (read-only): %1").arg(world.nbtEnabledDataPacks.join(", "));
    }
    if (!world.nbtDisabledDataPacks.isEmpty()) {
        lines << QString("level.dat Disabled Packs (read-only): %1").arg(world.nbtDisabledDataPacks.join(", "));
    }
    QMessageBox::information(this, "World Details — " + world.displayName, lines.join("\n"));
}

QWidget* InstanceVersionEditorDialog::buildOverviewPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(12);

    auto* topSplit = new QHBoxLayout();
    topSplit->setSpacing(12);

    auto* card = new QFrame(page);
    card->setObjectName("Card");
    auto* fl = new QFormLayout(card);
    fl->setSpacing(9);

    m_nameEdit = new QLineEdit(m_working.name, card);

    auto* iconRow = new QHBoxLayout();
    m_iconCombo = new QComboBox(card);
    m_iconCombo->addItems({"sakura", "emerald", "cube", "fabric", "forge", "neoforge", "vanilla"});
    m_iconCombo->setCurrentText(m_working.iconKey.isEmpty() ? "cube" : m_working.iconKey);
    auto* browseIconBtn = new QPushButton("Choose Image...", card);
    auto* resetIconBtn = new QPushButton("Default", card);
    m_iconPathEdit = new QLineEdit(m_working.customIconPath, card);
    m_iconPathEdit->setVisible(false);
    iconRow->addWidget(m_iconCombo, 1);
    iconRow->addWidget(browseIconBtn);
    iconRow->addWidget(resetIconBtn);

    auto* coverRow = new QHBoxLayout();
    m_coverCombo = new QComboBox(card);
    for (const QString& k : IconFactory::availableCoverKeys()) {
        m_coverCombo->addItem(IconFactory::coverDisplayName(k), k);
    }
    const int covIdx = m_coverCombo->findData(m_working.coverKey);
    if (covIdx >= 0) m_coverCombo->setCurrentIndex(covIdx);
    auto* browseCovBtn = new QPushButton("Choose Image...", card);
    m_coverPathEdit = new QLineEdit(m_working.coverImagePath, card);
    m_coverPathEdit->setVisible(false);
    coverRow->addWidget(m_coverCombo, 1);
    coverRow->addWidget(browseCovBtn);

    m_mcVerCombo = new QComboBox(card);
    m_mcVerCombo->setEditable(false);
    const auto& realVersions = m_state->versionService().versions();
    bool hasCurrentVer = false;
    for (const auto& v : realVersions) {
        m_mcVerCombo->addItem(v.id);
        if (v.id == m_working.mcVersion) hasCurrentVer = true;
    }
    if (!hasCurrentVer && !m_working.mcVersion.isEmpty()) {
        m_mcVerCombo->insertItem(0, m_working.mcVersion);
    }
    m_mcVerCombo->setCurrentText(m_working.mcVersion);

    auto* loaderRow = new QHBoxLayout();
    m_loaderCombo = new QComboBox(card);
    m_loaderCombo->addItems({"Vanilla", "Fabric", "Forge", "NeoForge"});
    m_loaderCombo->setCurrentIndex(static_cast<int>(m_working.loader));
    m_loaderVerCombo = new QComboBox(card);
    m_refreshLoaderBtn = new QPushButton("Refresh", card);
    loaderRow->addWidget(m_loaderCombo);
    loaderRow->addWidget(m_loaderVerCombo, 1);
    loaderRow->addWidget(m_refreshLoaderBtn);

    m_loaderStatusLbl = new QLabel(card);
    m_loaderStatusLbl->setObjectName("MutedText");
    m_loaderStatusLbl->setWordWrap(true);

    fl->addRow("Profile Name:", m_nameEdit);
    fl->addRow("Icon:", iconRow);
    fl->addRow("Cover Image:", coverRow);
    fl->addRow("Minecraft Version:", m_mcVerCombo);
    fl->addRow("Loader:", loaderRow);
    fl->addRow("", m_loaderStatusLbl);
    fl->addRow("Origin / Source:", new QLabel(m_working.sourceMetadata.isEmpty() ? profileOriginName(m_working.origin) : m_working.sourceMetadata, card));
    fl->addRow("Game Directory:", new QLabel(m_working.gameDir.isEmpty() ? m_working.installPath : m_working.gameDir, card));
    m_diskSummaryLbl = new QLabel(card);
    m_diskSummaryLbl->setWordWrap(true);
    fl->addRow("Local Disk Content:", m_diskSummaryLbl);
    topSplit->addWidget(card, 1);

    auto* covCard = new QFrame(page);
    covCard->setObjectName("Card");
    covCard->setFixedWidth(250);
    auto* cvl = new QVBoxLayout(covCard);
    cvl->setContentsMargins(10, 10, 10, 10);
    cvl->setSpacing(6);
    auto* covTitle = new QLabel("Cover Preview", covCard);
    covTitle->setObjectName("SectionTitle");
    m_coverPreviewLbl = new QLabel(covCard);
    m_coverPreviewLbl->setFixedSize(228, 134);
    auto* resetCovBtn = new QPushButton("Restore Default Cover", covCard);
    cvl->addWidget(covTitle);
    cvl->addWidget(m_coverPreviewLbl);
    cvl->addWidget(resetCovBtn);
    cvl->addStretch();
    topSplit->addWidget(covCard);

    lay->addLayout(topSplit);

    auto updateVisuals = [this]() {
        LaunchTarget tmp = m_working;
        tmp.iconKey = m_iconCombo->currentText();
        tmp.customIconPath = m_iconPathEdit->text().trimmed();
        tmp.coverKey = m_coverCombo->currentData().toString();
        tmp.coverImagePath = m_coverPathEdit->text().trimmed();
        if (m_headerIconLbl) m_headerIconLbl->setPixmap(IconFactory::targetIcon(tmp, 40));
        m_coverPreviewLbl->setPixmap(IconFactory::profileCoverPixmap(tmp, m_coverPreviewLbl->size()));
    };
    connect(m_iconCombo, &QComboBox::currentIndexChanged, this, [this, updateVisuals]() {
        m_iconPathEdit->clear();
        updateVisuals();
    });
    connect(browseIconBtn, &QPushButton::clicked, this, [this, updateVisuals]() {
        const QString img = QFileDialog::getOpenFileName(this, "Choose Profile Icon", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (img.isEmpty()) return;
        QString err;
        const QString managed = ProfileMediaManager::importIconImage(m_state->dataPaths(), m_working.id, img, &err);
        if (managed.isEmpty()) {
            QMessageBox::warning(this, "Invalid Icon Image", err);
            return;
        }
        m_iconPathEdit->setText(managed);
        updateVisuals();
    });
    connect(resetIconBtn, &QPushButton::clicked, this, [this, updateVisuals]() {
        m_iconPathEdit->clear();
        updateVisuals();
    });
    connect(m_coverCombo, &QComboBox::currentIndexChanged, this, [this, updateVisuals]() {
        m_coverPathEdit->clear();
        updateVisuals();
    });
    connect(browseCovBtn, &QPushButton::clicked, this, [this, updateVisuals]() {
        const QString img = QFileDialog::getOpenFileName(this, "Choose Profile Cover Image", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (img.isEmpty()) return;
        QString err;
        const QString managed = ProfileMediaManager::importCoverImage(m_state->dataPaths(), m_working.id, img, &err);
        if (managed.isEmpty()) {
            QMessageBox::warning(this, "Invalid Cover Image", err);
            return;
        }
        m_coverPathEdit->setText(managed);
        updateVisuals();
    });
    connect(resetCovBtn, &QPushButton::clicked, this, [this, updateVisuals]() {
        m_coverPathEdit->clear();
        updateVisuals();
    });
    updateVisuals();

    auto* actions = new QHBoxLayout();
    auto* openDir = new QPushButton("Open Game Folder", page);
    auto* repairBtn = new QPushButton("Verify / Repair Files", page);
    auto* exportBtn = new QPushButton("Export Profile...", page);
    auto* createSrvBtn = new QPushButton("Create Local Server...", page);
    createSrvBtn->setObjectName("PinkBtn");
    actions->addWidget(openDir);
    actions->addWidget(repairBtn);
    actions->addWidget(exportBtn);
    actions->addWidget(createSrvBtn);
    actions->addStretch();
    lay->addLayout(actions);
    lay->addStretch();

    connect(exportBtn, &QPushButton::clicked, this, [this]() {
        ProfileExportDialog dlg(m_state, m_targetId, this);
        dlg.exec();
    });

    connect(openDir, &QPushButton::clicked, this, [this]() {
        const QString targetDir = m_working.gameDir.isEmpty() ? m_working.installPath : m_working.gameDir;
        const auto res = DirectoryOpener::openDirectory(targetDir, true);
        if (!res.ok) {
            QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
        }
    });
    connect(m_mcVerCombo, &QComboBox::currentTextChanged, this, [this](const QString&) {
        refreshEditorLoaderVersions(false);
    });
    connect(m_loaderCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        refreshEditorLoaderVersions(false);
    });
    connect(m_refreshLoaderBtn, &QPushButton::clicked, this, [this]() {
        refreshEditorLoaderVersions(true);
    });
    connect(&m_state->loaderMetadataService(), &LoaderMetadataService::versionsUpdated,
            this, &InstanceVersionEditorDialog::applyEditorLoaderQueryResult);
    refreshEditorLoaderVersions(false);

    connect(repairBtn, &QPushButton::clicked, this, [this]() {
        if (!commitTargetChanges()) return;
        QString err;
        if (!m_state->startVerifyOrRepair(m_working.id, &err)) {
            QMessageBox::warning(this, "Verify / Repair Files", err);
        }
    });
    connect(createSrvBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 2, m_working.name, this);
        wiz.exec();
    });
    return page;
}

QWidget* InstanceVersionEditorDialog::buildModsPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(8);

    // Search, Filter, Sort
    auto* top = new QHBoxLayout();
    m_modSearch = new QLineEdit(page);
    m_modSearch->setPlaceholderText("Search installed mods (or drag & drop .jar files into table)...");
    m_modSearch->setClearButtonEnabled(true);

    m_modFilter = new QComboBox(page);
    m_modFilter->addItems({
        "All States",
        "Enabled",
        "Disabled",
        "Compatible",
        "Incompatible / Duplicate",
        "Missing / Disabled Deps",
        "Unknown Compatibility",
        "Client Side",
        "Server Side",
        "Both Sides"
    });

    m_modSort = new QComboBox(page);
    m_modSort->addItems({"Sort: Name (A-Z)", "Sort: Compatibility", "Sort: Enabled", "Sort: Size"});

    top->addWidget(m_modSearch, 1);
    top->addWidget(m_modFilter);
    top->addWidget(m_modSort);
    lay->addLayout(top);

    // Action Bar
    auto* bar = new QHBoxLayout();
    bar->setSpacing(4);
    auto* addLocalBtn = new QPushButton("+ Local JAR", page);
    addLocalBtn->setObjectName("PrimaryBtn");
    auto* refreshModsBtn = new QPushButton("Refresh", page);
    auto* enableBtn = new QPushButton("Enable", page);
    auto* disableBtn = new QPushButton("Disable", page);
    auto* copyBtn = new QPushButton("Copy...", page);
    copyBtn->setToolTip("Copy selected mod(s) to another profile");
    auto* detailsBtn = new QPushButton("Details", page);
    m_checkModUpdatesBtn = new QPushButton("Check Updates", page);
    m_checkModUpdatesBtn->setToolTip("Check Modrinth & configured providers for compatible updates");
    m_updateAllModsBtn = new QPushButton("Update All", page);
    m_updateAllModsBtn->setEnabled(false);
    m_updateAllModsBtn->setToolTip("Preview and apply all compatible unpinned updates together");
    auto* removeBtn = new QPushButton("Remove", page);
    removeBtn->setObjectName("DangerBtn");
    auto* openModsDir = new QPushButton("Folder", page);
    openModsDir->setToolTip("Open this profile's mods folder in file manager");

    bar->addWidget(addLocalBtn);
    bar->addWidget(refreshModsBtn);
    bar->addWidget(enableBtn);
    bar->addWidget(disableBtn);
    bar->addWidget(copyBtn);
    bar->addWidget(detailsBtn);
    bar->addWidget(m_checkModUpdatesBtn);
    bar->addWidget(m_updateAllModsBtn);
    bar->addWidget(removeBtn);
    bar->addStretch();
    bar->addWidget(openModsDir);
    lay->addLayout(bar);

    m_modsTable = new QTableWidget(0, 7, page);
    m_modsTable->setHorizontalHeaderLabels({"State", "Mod", "Version", "Loader / Side", "Compatibility", "File", "Size"});
    m_modsTable->horizontalHeader()->setStretchLastSection(true);
    m_modsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modsTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_modsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_modsTable->setAlternatingRowColors(true);
    m_modsTable->setIconSize(QSize(24, 24));
    m_modsTable->setContextMenuPolicy(Qt::CustomContextMenu);
    m_modsTable->setAcceptDrops(true);
    m_modsTable->viewport()->setAcceptDrops(true);
    m_modsTable->installEventFilter(this);
    m_modsTable->viewport()->installEventFilter(this);
    lay->addWidget(m_modsTable, 1);

    auto* legend = new QLabel(
        "Reversible enable/disable renames between .jar and .jar.disabled. "
        "Right-click a mod to Pin/Unpin its version, configure Release/Beta/Alpha channels, or apply an individual compatible update.",
        page);
    legend->setObjectName("MutedText");
    legend->setWordWrap(true);
    lay->addWidget(legend);

    auto syncUpdateButtons = [this]() {
        m_lastUpdateReport = m_state->contentUpdateService().lastReportForProfile(m_targetId);
        const int updCount = m_lastUpdateReport.updatableCount();
        m_updateAllModsBtn->setText(updCount > 0 ? QString("Update All (%1)").arg(updCount) : QString("Update All"));
        m_updateAllModsBtn->setEnabled(updCount > 0);
        m_updateAllModsBtn->setObjectName(updCount > 0 ? "PrimaryBtn" : "");
        m_updateAllModsBtn->style()->unpolish(m_updateAllModsBtn);
        m_updateAllModsBtn->style()->polish(m_updateAllModsBtn);
    };
    syncUpdateButtons();

    connect(m_modSearch, &QLineEdit::textChanged, this, &InstanceVersionEditorDialog::rebuildModsTable);
    connect(m_modFilter, &QComboBox::currentIndexChanged, this, &InstanceVersionEditorDialog::rebuildModsTable);
    connect(m_modSort, &QComboBox::currentIndexChanged, this, &InstanceVersionEditorDialog::rebuildModsTable);

    connect(refreshModsBtn, &QPushButton::clicked, this, [this]() {
        m_state->installedContentService().refreshProfileSync(m_targetId, false);
    });
    connect(addLocalBtn, &QPushButton::clicked, this, [this]() {
        const QStringList files = QFileDialog::getOpenFileNames(this, "Add Local Mod JAR(s)", "", "Java Archives (*.jar)");
        if (!files.isEmpty()) importDroppedFiles(LocalContentType::Mod, files);
    });
    connect(enableBtn, &QPushButton::clicked, this, [this]() {
        const QStringList rels = selectedRelativePaths(m_modsTable, 1);
        if (rels.isEmpty()) return;
        QStringList errs;
        m_state->installedContentService().setModsEnabledBulk(m_targetId, rels, true, &errs);
        if (!errs.isEmpty()) QMessageBox::warning(this, "Enable Mods", errs.join("\n"));
    });
    connect(disableBtn, &QPushButton::clicked, this, [this]() {
        const QStringList rels = selectedRelativePaths(m_modsTable, 1);
        if (rels.isEmpty()) return;
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        QStringList depWarnings;
        for (const QString& rel : rels) {
            for (const auto& w : DependencyResolver::findDependentInstalledMods(snap, rel)) {
                depWarnings << QString("• %1 requires %2 (%3)").arg(w.dependentDisplayName, rel, w.declaredRequirement);
            }
        }
        if (!depWarnings.isEmpty()) {
            const auto ans = QMessageBox::warning(
                this, "Dependent Mods Warning",
                QString("Other installed mods depend on the selected mod(s):\n\n%1\n\nDisable anyway?")
                    .arg(depWarnings.join("\n")),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
        }
        QStringList errs;
        m_state->installedContentService().setModsEnabledBulk(m_targetId, rels, false, &errs);
        if (!errs.isEmpty()) QMessageBox::warning(this, "Disable Mods", errs.join("\n"));
    });
    connect(copyBtn, &QPushButton::clicked, this, [this]() {
        const QStringList rels = selectedRelativePaths(m_modsTable, 1);
        if (rels.isEmpty()) return;
        CopyContentDialog dlg(m_state, m_targetId, LocalContentType::Mod, rels, QString(), this);
        dlg.exec();
    });
    connect(m_checkModUpdatesBtn, &QPushButton::clicked, this, [this]() {
        m_checkModUpdatesBtn->setEnabled(false);
        m_checkModUpdatesBtn->setText("Checking...");
        m_state->contentUpdateService().checkUpdatesForProfile(m_targetId, true);
    });
    connect(m_updateAllModsBtn, &QPushButton::clicked, this, [this]() {
        ContentUpdateDialog dlg(m_state, m_targetId, m_lastUpdateReport, QString(), this);
        if (dlg.exec() == QDialog::Accepted) {
            m_state->contentUpdateService().checkUpdatesForProfile(m_targetId, true);
        }
    });
    connect(&m_state->contentUpdateService(), &ContentUpdateService::updateCheckFinished, this,
            [this, syncUpdateButtons](const ProfileUpdateReport& report) {
                if (report.profileId != m_targetId) return;
                if (m_checkModUpdatesBtn) {
                    m_checkModUpdatesBtn->setEnabled(true);
                    m_checkModUpdatesBtn->setText("Check Updates");
                }
                syncUpdateButtons();
                rebuildModsTable();
            });
    connect(&m_state->contentUpdateService(), &ContentUpdateService::pinsChanged, this,
            [this, syncUpdateButtons](const QString& pid) {
                if (pid != m_targetId) return;
                syncUpdateButtons();
                rebuildModsTable();
            });
    connect(m_modsTable, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const int r = m_modsTable->rowAt(pos.y());
        if (r < 0 || !m_modsTable->item(r, 1)) return;
        const QString rel = m_modsTable->item(r, 1)->data(Qt::UserRole).toString();
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        const InstalledContentItem* modPtr = nullptr;
        for (const auto& m : snap.mods) {
            if (m.relativePath == rel) { modPtr = &m; break; }
        }
        if (!modPtr) return;
        const InstalledContentItem mod = *modPtr;

        QMenu menu(this);
        const ContentUpdateEntry* updEntry = nullptr;
        if (m_lastUpdateReport.profileId == m_targetId) {
            for (const auto& ue : m_lastUpdateReport.entries) {
                if (ue.installedItem.relativePath == rel) { updEntry = &ue; break; }
            }
        }
        if (updEntry && updEntry->status == ContentUpdateStatus::UpdateAvailable) {
            const QString verTxt = updEntry->latestEligibleVersion.versionNumber.isEmpty()
                ? updEntry->latestEligibleVersion.name : updEntry->latestEligibleVersion.versionNumber;
            menu.addAction(QString("Update to %1...").arg(verTxt), [this, rel]() {
                if (m_state->modpackService().isModpackManagedFile(m_targetId, rel)) {
                    const auto ans = QMessageBox::warning(
                        this, "Modifying Original Modpack Content",
                        QString("'%1' was installed as part of a managed modpack. Updating it individually may diverge from the original modpack's tested configuration.\n\nProceed to update preview?")
                            .arg(rel),
                        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
                    if (ans != QMessageBox::Yes) return;
                }
                ContentUpdateDialog dlg(m_state, m_targetId, m_lastUpdateReport, rel, this);
                if (dlg.exec() == QDialog::Accepted) {
                    m_state->contentUpdateService().checkUpdatesForProfile(m_targetId, true);
                }
            });
            menu.addSeparator();
        }

        const ContentPinRecord pinRec = m_state->contentUpdateService().pinForItem(m_targetId, LocalContentType::Mod, rel);
        if (pinRec.isPinned()) {
            menu.addAction("Unpin Version", [this, rel]() {
                m_state->contentUpdateService().unpinItem(m_targetId, LocalContentType::Mod, rel);
            });
        } else {
            menu.addAction("Pin Current Version", [this, mod]() {
                m_state->contentUpdateService().pinItemVersion(m_targetId, mod, true);
            });
        }

        QMenu* chanMenu = menu.addMenu("Allowed Release Channels");
        const ReleaseChannelMask curMask = pinRec.allowedChannels == ReleaseChannelFlag::None
            ? m_state->contentUpdateService().defaultAllowedChannels()
            : pinRec.allowedChannels;
        auto addChanOpt = [&](const QString& label, ReleaseChannelMask mask) {
            QAction* a = chanMenu->addAction(label, [this, mod, mask]() {
                m_state->contentUpdateService().setItemAllowedChannels(m_targetId, mod, mask);
            });
            a->setCheckable(true);
            a->setChecked(curMask == mask);
        };
        addChanOpt("Release Only (Recommended)", ReleaseChannelFlag::Release);
        addChanOpt("Release + Beta", ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta);
        addChanOpt("Release + Beta + Alpha", ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta | ReleaseChannelFlag::Alpha);

        menu.addSeparator();
        menu.addAction("Details...", [this, mod]() { showContentItemDetails(mod); });
        menu.exec(m_modsTable->viewport()->mapToGlobal(pos));
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_modsTable->currentRow();
        if (r < 0) return;
        const QString rel = m_modsTable->item(r, 1)->data(Qt::UserRole).toString();
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        for (const auto& m : snap.mods) {
            if (m.relativePath == rel) {
                showContentItemDetails(m);
                break;
            }
        }
    });
    connect(m_modsTable, &QTableWidget::cellDoubleClicked, this, [this](int r, int) {
        if (r < 0) return;
        const QString rel = m_modsTable->item(r, 1)->data(Qt::UserRole).toString();
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        for (const auto& m : snap.mods) {
            if (m.relativePath == rel) {
                showContentItemDetails(m);
                break;
            }
        }
    });
    connect(removeBtn, &QPushButton::clicked, this, [this]() {
        const QStringList rels = selectedRelativePaths(m_modsTable, 1);
        if (rels.isEmpty()) return;
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        QStringList depWarnings;
        for (const QString& rel : rels) {
            for (const auto& w : DependencyResolver::findDependentInstalledMods(snap, rel)) {
                depWarnings << QString("• %1 requires %2 (%3)").arg(w.dependentDisplayName, rel, w.declaredRequirement);
            }
        }
        QString prompt = QString("Permanently delete %1 selected mod file%2 from '%3'?")
                             .arg(rels.size()).arg(rels.size() == 1 ? "" : "s", m_working.name);
        if (!depWarnings.isEmpty()) {
            prompt += QString("\n\nWarning — other installed mods depend on the selected mod(s):\n%1")
                          .arg(depWarnings.join("\n"));
        }
        const auto ans = QMessageBox::warning(
            this, "Confirm Mod Removal", prompt,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        QString err;
        m_state->installedContentService().removeItems(m_targetId, LocalContentType::Mod, rels, &err);
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Mods", err);
    });
    connect(openModsDir, &QPushButton::clicked, this, [this]() {
        const QString dir = m_state->installedContentService().contentDirectoryPath(m_targetId, LocalContentType::Mod);
        const auto res = DirectoryOpener::openDirectory(dir, true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Mods Folder", res.errorMessage);
    });

    rebuildModsTable();
    return page;
}

void InstanceVersionEditorDialog::rebuildModsTable() {
    if (!m_modsTable) return;
    const auto snap = m_state->installedContentService().snapshot(m_targetId);
    const QString q = m_modSearch ? m_modSearch->text().trimmed() : QString();
    const int fIdx = m_modFilter ? m_modFilter->currentIndex() : 0;

    QVector<InstalledContentItem> list;
    for (const auto& m : snap.mods) {
        if (!q.isEmpty()) {
            const QString hay = m.displayName + " " + m.fileName + " " + m.modId + " " + m.authors.join(" ");
            if (!hay.contains(q, Qt::CaseInsensitive)) continue;
        }
        if (fIdx == 1 && !m.enabled) continue;
        if (fIdx == 2 && m.enabled) continue;
        if (fIdx == 3 && m.compatStatus != LocalCompatStatus::Compatible) continue;
        if (fIdx == 4 && m.compatStatus != LocalCompatStatus::Incompatible && m.compatStatus != LocalCompatStatus::DuplicateModId) continue;
        if (fIdx == 5 && m.compatStatus != LocalCompatStatus::MissingDependency && m.compatStatus != LocalCompatStatus::DisabledDependency) continue;
        if (fIdx == 6 && m.compatStatus != LocalCompatStatus::UnknownCompatibility) continue;
        if (fIdx == 7 && m.side != ModSide::Client) continue;
        if (fIdx == 8 && m.side != ModSide::Server) continue;
        if (fIdx == 9 && m.side != ModSide::Both) continue;
        list.push_back(m);
    }

    const int sIdx = m_modSort ? m_modSort->currentIndex() : 0;
    std::sort(list.begin(), list.end(), [sIdx](const InstalledContentItem& a, const InstalledContentItem& b) {
        if (sIdx == 1) return static_cast<int>(a.compatStatus) < static_cast<int>(b.compatStatus);
        if (sIdx == 2) return a.enabled > b.enabled;
        if (sIdx == 3) return a.fileSizeBytes > b.fileSizeBytes;
        return a.displayName.compare(b.displayName, Qt::CaseInsensitive) < 0;
    });

    const auto pinList = m_state->contentUpdateService().pinsForProfile(m_targetId);
    QHash<QString, ContentPinRecord> pins;
    for (const auto& p : pinList) pins.insert(p.relativePath, p);
    m_modsTable->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto& m = list[i];
        auto* stIt = new QTableWidgetItem(m.enabled ? "Enabled" : "Disabled");
        stIt->setForeground(m.enabled ? QColor("#72D6A0") : QColor("#8D96A0"));
        m_modsTable->setItem(i, 0, stIt);

        const bool isPinned = pins.contains(m.relativePath) && pins.value(m.relativePath).isPinned();
        const QString dispName = isPinned ? (m.displayName + "  [Pinned]") : m.displayName;
        auto* nameIt = new QTableWidgetItem(QIcon(IconFactory::installedContentPixmap(m, 24)), dispName);
        nameIt->setData(Qt::UserRole, m.relativePath);
        nameIt->setToolTip(m.description.isEmpty() ? m.fileName : m.description);
        m_modsTable->setItem(i, 1, nameIt);

        QString verTxt = m.version.isEmpty() ? "—" : m.version;
        QColor verColor;
        QString verTip;
        if (m_lastUpdateReport.profileId == m_targetId) {
            for (const auto& ue : m_lastUpdateReport.entries) {
                if (ue.installedItem.relativePath == m.relativePath) {
                    verTip = ue.explanation;
                    if (ue.status == ContentUpdateStatus::UpdateAvailable) {
                        const QString cand = ue.latestEligibleVersion.versionNumber.isEmpty()
                            ? ue.latestEligibleVersion.name : ue.latestEligibleVersion.versionNumber;
                        verTxt += QString(" → %1").arg(cand);
                        verColor = QColor("#72D6A0");
                    } else if (ue.status == ContentUpdateStatus::Pinned && ue.hasNewerCompatible) {
                        const QString cand = ue.latestEligibleVersion.versionNumber.isEmpty()
                            ? ue.latestEligibleVersion.name : ue.latestEligibleVersion.versionNumber;
                        verTxt += QString(" (Pinned; %1 avail)").arg(cand);
                        verColor = QColor("#E6B86A");
                    } else if (ue.status == ContentUpdateStatus::UnavailableOffline) {
                        verTxt += " [Offline]";
                        verColor = QColor("#E6B86A");
                    } else if (ue.status == ContentUpdateStatus::DistributionRestricted) {
                        verTxt += " [External]";
                        verColor = QColor("#E6B86A");
                    }
                    break;
                }
            }
        }
        auto* verIt = new QTableWidgetItem(verTxt);
        if (verColor.isValid()) verIt->setForeground(verColor);
        if (!verTip.isEmpty()) verIt->setToolTip(verTip);
        m_modsTable->setItem(i, 2, verIt);
        const QString ldSide = m.detectedLoader.isEmpty()
            ? modSideName(m.side)
            : QString("%1 • %2").arg(m.detectedLoader, modSideName(m.side));
        m_modsTable->setItem(i, 3, new QTableWidgetItem(ldSide));

        auto* compIt = new QTableWidgetItem(m.compatSummary);
        compIt->setForeground(compatStatusColor(m.compatStatus));
        m_modsTable->setItem(i, 4, compIt);

        m_modsTable->setItem(i, 5, new QTableWidgetItem(m.fileName));
        m_modsTable->setItem(i, 6, new QTableWidgetItem(m.sizeText));
    }
    m_modsTable->resizeColumnsToContents();
}

QWidget* InstanceVersionEditorDialog::buildWorldsPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(10);

    auto* info = new QFrame(page);
    info->setObjectName("BannerInfo");
    auto* il = new QHBoxLayout(info);
    auto* lbl = new QLabel(
        "<b>Real World Management (saves/):</b> Worlds always remain accessible inside Minecraft's Singleplayer menu. "
        "hikoLauncher reads level.dat read-only, never silently overwrites saves, and never modifies NBT display names when renaming folders.",
        info);
    lbl->setWordWrap(true);
    il->addWidget(lbl);
    lay->addWidget(info);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);
    auto* importBtn = new QPushButton("Import ▾", page);
    importBtn->setObjectName("PrimaryBtn");
    importBtn->setToolTip("Import a Minecraft world from a local folder or ZIP archive");
    auto* exportBtn = new QPushButton("Export ZIP", page);
    auto* dupBtn = new QPushButton("Duplicate", page);
    auto* renBtn = new QPushButton("Rename Folder", page);
    renBtn->setToolTip("Rename save folder only (preserves level.dat NBT display name)");
    auto* copyBtn = new QPushButton("Copy...", page);
    copyBtn->setToolTip("Copy world independently to another profile");
    auto* detailsBtn = new QPushButton("Details", page);
    auto* delBtn = new QPushButton("Delete", page);
    delBtn->setObjectName("DangerBtn");
    auto* refreshBtn = new QPushButton("Refresh", page);
    auto* openBtn = new QPushButton("Open Folder", page);

    bar->addWidget(importBtn);
    bar->addWidget(exportBtn);
    bar->addWidget(dupBtn);
    bar->addWidget(renBtn);
    bar->addWidget(copyBtn);
    bar->addWidget(detailsBtn);
    bar->addWidget(delBtn);
    bar->addStretch();
    bar->addWidget(refreshBtn);
    bar->addWidget(openBtn);
    lay->addLayout(bar);

    m_worldsTable = new QTableWidget(0, 7, page);
    m_worldsTable->setHorizontalHeaderLabels({"World Name", "Folder", "MC Version", "Mode", "Last Played", "Size", "Compatibility"});
    m_worldsTable->horizontalHeader()->setStretchLastSection(true);
    m_worldsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_worldsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_worldsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_worldsTable->setAlternatingRowColors(true);
    m_worldsTable->setIconSize(QSize(28, 28));
    m_worldsTable->setAcceptDrops(true);
    m_worldsTable->viewport()->setAcceptDrops(true);
    m_worldsTable->installEventFilter(this);
    m_worldsTable->viewport()->installEventFilter(this);
    lay->addWidget(m_worldsTable, 1);

    auto currentWorldFolder = [this]() -> QString {
        const int r = m_worldsTable->currentRow();
        if (r < 0 || !m_worldsTable->item(r, 0)) return {};
        return m_worldsTable->item(r, 0)->data(Qt::UserRole).toString();
    };

    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        m_state->installedContentService().refreshProfileSync(m_targetId, false);
    });
    connect(importBtn, &QPushButton::clicked, this, [this, importBtn]() {
        QMenu menu(this);
        menu.addAction("Import World from Folder...", [this]() {
            const QString dir = QFileDialog::getExistingDirectory(this, "Import World Folder");
            if (dir.isEmpty()) return;
            QString created, err;
            if (!m_state->installedContentService().importWorldFromFolder(m_targetId, dir, &created, &err)) {
                QMessageBox::warning(this, "Import World Failed", err);
            }
        });
        menu.addAction("Import World from ZIP Archive...", [this]() {
            const QString f = QFileDialog::getOpenFileName(this, "Import World ZIP Archive", "", "World Archives (*.zip)");
            if (f.isEmpty()) return;
            QString created, err;
            if (!m_state->installedContentService().importWorldFromZip(m_targetId, f, &created, &err)) {
                QMessageBox::warning(this, "Import World Failed", err);
            }
        });
        menu.exec(importBtn->mapToGlobal(QPoint(0, importBtn->height() + 2)));
    });
    connect(exportBtn, &QPushButton::clicked, this, [this, currentWorldFolder]() {
        const QString wf = currentWorldFolder();
        if (wf.isEmpty()) return;
        const QString dst = QFileDialog::getSaveFileName(this, "Export World to ZIP", wf + ".zip", "ZIP Archives (*.zip)");
        if (dst.isEmpty()) return;
        QString err;
        if (!m_state->installedContentService().exportWorldToZip(m_targetId, wf, dst, &err)) {
            QMessageBox::warning(this, "Export World Failed", err);
        } else {
            QMessageBox::information(this, "World Exported", "Safely exported world archive to:\n" + dst);
        }
    });
    connect(dupBtn, &QPushButton::clicked, this, [this, currentWorldFolder]() {
        const QString wf = currentWorldFolder();
        if (wf.isEmpty()) return;
        QString created, err;
        if (!m_state->installedContentService().duplicateWorld(m_targetId, wf, "", &created, &err)) {
            QMessageBox::warning(this, "Duplicate World Failed", err);
        }
    });
    connect(renBtn, &QPushButton::clicked, this, [this, currentWorldFolder]() {
        const QString wf = currentWorldFolder();
        if (wf.isEmpty()) return;
        bool ok = false;
        const QString nn = QInputDialog::getText(
            this, "Rename World Folder",
            "New folder name inside saves/ (renames directory only; preserves level.dat NBT LevelName):",
            QLineEdit::Normal, wf, &ok);
        if (!ok || nn.trimmed().isEmpty()) return;
        QString err;
        if (!m_state->installedContentService().renameWorldFolder(m_targetId, wf, nn.trimmed(), &err)) {
            QMessageBox::warning(this, "Rename World Folder Failed", err);
        }
    });
    connect(copyBtn, &QPushButton::clicked, this, [this, currentWorldFolder]() {
        const QString wf = currentWorldFolder();
        if (wf.isEmpty()) return;
        CopyContentDialog dlg(m_state, m_targetId, LocalContentType::World, {"saves/" + wf}, QString(), this);
        dlg.exec();
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this, currentWorldFolder]() {
        const QString wf = currentWorldFolder();
        if (wf.isEmpty()) return;
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        if (const auto* w = snap.findWorld(wf)) showWorldDetails(*w);
    });
    connect(m_worldsTable, &QTableWidget::cellDoubleClicked, this, [this, currentWorldFolder](int, int) {
        const QString wf = currentWorldFolder();
        if (wf.isEmpty()) return;
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        if (const auto* w = snap.findWorld(wf)) showWorldDetails(*w);
    });
    connect(delBtn, &QPushButton::clicked, this, [this, currentWorldFolder]() {
        const QString wf = currentWorldFolder();
        if (wf.isEmpty()) return;
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        const auto* w = snap.findWorld(wf);
        const QString disp = w ? w->displayName : wf;
        const QString sz = w ? w->sizeText : "";
        const auto ans = QMessageBox::warning(
            this, "Confirm Permanent World Deletion",
            QString("Permanently delete world '%1'?\nFolder: saves/%2 (%3)\n\nThis cannot be undone.")
                .arg(disp, wf, sz),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        QString err;
        if (!m_state->installedContentService().deleteWorld(m_targetId, wf, &err)) {
            QMessageBox::warning(this, "Delete World Failed", err);
        }
    });
    connect(openBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = m_state->installedContentService().contentDirectoryPath(m_targetId, LocalContentType::World);
        const auto res = DirectoryOpener::openDirectory(dir, true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Worlds Folder", res.errorMessage);
    });

    rebuildWorldsTable();
    return page;
}

void InstanceVersionEditorDialog::rebuildWorldsTable() {
    if (!m_worldsTable) return;
    const auto snap = m_state->installedContentService().snapshot(m_targetId);
    m_worldsTable->setRowCount(snap.worlds.size());
    for (int i = 0; i < snap.worlds.size(); ++i) {
        const auto& w = snap.worlds[i];
        auto* nameIt = new QTableWidgetItem(QIcon(IconFactory::worldIconPixmap(w, 28)), w.displayName);
        nameIt->setData(Qt::UserRole, w.folderName);
        m_worldsTable->setItem(i, 0, nameIt);
        m_worldsTable->setItem(i, 1, new QTableWidgetItem(w.folderName));
        m_worldsTable->setItem(i, 2, new QTableWidgetItem(w.mcVersionName.isEmpty() ? "Unknown" : w.mcVersionName));
        m_worldsTable->setItem(i, 3, new QTableWidgetItem(w.gameMode));
        m_worldsTable->setItem(i, 4, new QTableWidgetItem(w.lastPlayedText));
        m_worldsTable->setItem(i, 5, new QTableWidgetItem(w.sizeText));
        auto* compIt = new QTableWidgetItem(w.compatibilityNote);
        if (w.versionMismatchWarning) compIt->setForeground(QColor("#E6B86A"));
        m_worldsTable->setItem(i, 6, compIt);
    }
    m_worldsTable->resizeColumnsToContents();
}

QTableWidget* InstanceVersionEditorDialog::tableForPackType(LocalContentType type) const {
    if (type == LocalContentType::ResourcePack) return m_rpTable;
    if (type == LocalContentType::ShaderPack) return m_spTable;
    if (type == LocalContentType::TexturePack) return m_tpTable;
    if (type == LocalContentType::DataPack) return m_dpTable;
    return nullptr;
}

QLineEdit* InstanceVersionEditorDialog::searchForPackType(LocalContentType type) const {
    if (type == LocalContentType::ResourcePack) return m_rpSearch;
    if (type == LocalContentType::ShaderPack) return m_spSearch;
    if (type == LocalContentType::TexturePack) return m_tpSearch;
    if (type == LocalContentType::DataPack) return m_dpSearch;
    return nullptr;
}

QWidget* InstanceVersionEditorDialog::buildPacksPage(LocalContentType type,
                                                     const QString& title,
                                                     const QString& note) {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(8);

    auto* info = new QFrame(page);
    info->setObjectName("BannerInfo");
    auto* il = new QHBoxLayout(info);
    auto* lbl = new QLabel(note, info);
    lbl->setWordWrap(true);
    il->addWidget(lbl);
    lay->addWidget(info);

    auto* hdr = new QHBoxLayout();
    hdr->setSpacing(6);
    auto* search = new QLineEdit(page);
    search->setPlaceholderText(QString("Search %1 (or drag & drop .zip / folders)...").arg(title.toLower()));
    search->setClearButtonEnabled(true);
    auto* addZipBtn = new QPushButton("+ Add ZIP", page);
    addZipBtn->setObjectName("PrimaryBtn");
    auto* addFolderBtn = new QPushButton("+ Add Folder", page);
    auto* copyBtn = new QPushButton("Copy to Profile...", page);
    auto* detailsBtn = new QPushButton("Details", page);
    auto* remBtn = new QPushButton("Remove", page);
    remBtn->setObjectName("DangerBtn");
    auto* refreshBtn = new QPushButton("Refresh", page);
    auto* openBtn = new QPushButton("Open Folder", page);

    hdr->addWidget(search, 1);
    hdr->addWidget(addZipBtn);
    hdr->addWidget(addFolderBtn);
    hdr->addWidget(copyBtn);
    hdr->addWidget(detailsBtn);
    hdr->addWidget(remBtn);
    hdr->addWidget(refreshBtn);
    hdr->addWidget(openBtn);
    lay->addLayout(hdr);

    auto* table = new QTableWidget(0, 5, page);
    table->setHorizontalHeaderLabels({"Name", "Format / Type", "Description / Notes", "Modified", "Size"});
    table->horizontalHeader()->setStretchLastSection(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->setIconSize(QSize(26, 26));
    table->setAcceptDrops(true);
    table->viewport()->setAcceptDrops(true);
    table->installEventFilter(this);
    table->viewport()->installEventFilter(this);
    lay->addWidget(table, 1);

    if (type == LocalContentType::ResourcePack) { m_rpTable = table; m_rpSearch = search; }
    else if (type == LocalContentType::ShaderPack) { m_spTable = table; m_spSearch = search; }
    else if (type == LocalContentType::TexturePack) { m_tpTable = table; m_tpSearch = search; }

    connect(search, &QLineEdit::textChanged, this, [this, type]() { rebuildPackTable(type); });
    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        m_state->installedContentService().refreshProfileSync(m_targetId, false);
    });
    connect(addZipBtn, &QPushButton::clicked, this, [this, type, title]() {
        const QStringList files = QFileDialog::getOpenFileNames(this, "Add " + title, "", "ZIP Archives (*.zip)");
        if (!files.isEmpty()) importDroppedFiles(type, files);
    });
    connect(addFolderBtn, &QPushButton::clicked, this, [this, type, title]() {
        const QString dir = QFileDialog::getExistingDirectory(this, "Add " + title + " Folder");
        if (!dir.isEmpty()) importDroppedFiles(type, {dir});
    });
    connect(copyBtn, &QPushButton::clicked, this, [this, type, table]() {
        const QStringList rels = selectedRelativePaths(table, 0);
        if (rels.isEmpty()) return;
        CopyContentDialog dlg(m_state, m_targetId, type, rels, QString(), this);
        dlg.exec();
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this, type, table]() {
        const int r = table->currentRow();
        if (r < 0 || !table->item(r, 0)) return;
        const QString rel = table->item(r, 0)->data(Qt::UserRole).toString();
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        const auto& vec = (type == LocalContentType::ResourcePack) ? snap.resourcePacks
                        : (type == LocalContentType::ShaderPack) ? snap.shaderPacks
                        : snap.texturePacks;
        for (const auto& it : vec) {
            if (it.relativePath == rel) { showContentItemDetails(it); break; }
        }
    });
    connect(remBtn, &QPushButton::clicked, this, [this, type, title, table]() {
        const QStringList rels = selectedRelativePaths(table, 0);
        if (rels.isEmpty()) return;
        const auto ans = QMessageBox::warning(
            this, "Confirm Removal",
            QString("Permanently remove %1 selected %2 item%3 from '%4'?")
                .arg(rels.size()).arg(title, rels.size() == 1 ? "" : "s", m_working.name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        QString err;
        m_state->installedContentService().removeItems(m_targetId, type, rels, &err);
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Failed", err);
    });
    connect(openBtn, &QPushButton::clicked, this, [this, type, title]() {
        const QString dir = m_state->installedContentService().contentDirectoryPath(m_targetId, type);
        const auto res = DirectoryOpener::openDirectory(dir, true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open " + title + " Folder", res.errorMessage);
    });

    rebuildPackTable(type);
    return page;
}

void InstanceVersionEditorDialog::rebuildPackTable(LocalContentType type) {
    QTableWidget* table = tableForPackType(type);
    if (!table) return;
    const auto snap = m_state->installedContentService().snapshot(m_targetId);
    const auto& vec = (type == LocalContentType::ResourcePack) ? snap.resourcePacks
                    : (type == LocalContentType::ShaderPack) ? snap.shaderPacks
                    : snap.texturePacks;
    QLineEdit* search = searchForPackType(type);
    const QString q = search ? search->text().trimmed() : QString();

    QVector<InstalledContentItem> filtered;
    for (const auto& it : vec) {
        if (!q.isEmpty() &&
            !it.displayName.contains(q, Qt::CaseInsensitive) &&
            !it.fileName.contains(q, Qt::CaseInsensitive) &&
            !it.description.contains(q, Qt::CaseInsensitive)) {
            continue;
        }
        filtered.push_back(it);
    }

    table->setRowCount(filtered.size());
    for (int i = 0; i < filtered.size(); ++i) {
        const auto& p = filtered[i];
        auto* nameIt = new QTableWidgetItem(QIcon(IconFactory::installedContentPixmap(p, 26)), p.displayName);
        nameIt->setData(Qt::UserRole, p.relativePath);
        nameIt->setToolTip(p.fileName);
        table->setItem(i, 0, nameIt);
        table->setItem(i, 1, new QTableWidgetItem(p.packFormatSummary.isEmpty() ? p.version : p.packFormatSummary));
        table->setItem(i, 2, new QTableWidgetItem(p.description.isEmpty() ? p.compatSummary : p.description));
        table->setItem(i, 3, new QTableWidgetItem(p.lastModifiedText));
        table->setItem(i, 4, new QTableWidgetItem(p.sizeText));
    }
    table->resizeColumnsToContents();
}

QWidget* InstanceVersionEditorDialog::buildDataPacksPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(8);

    auto* info = new QFrame(page);
    info->setObjectName("BannerInfo");
    auto* il = new QHBoxLayout(info);
    auto* lbl = new QLabel(
        "<b>World-Specific Data Packs:</b> Data packs are stored inside each world's <code>saves/&lt;world&gt;/datapacks/</code> folder. "
        "hikoLauncher reads level.dat pack state read-only and never silently rewrites level.dat.",
        info);
    lbl->setWordWrap(true);
    il->addWidget(lbl);
    lay->addWidget(info);

    auto* worldRow = new QHBoxLayout();
    worldRow->setSpacing(8);
    auto* wLbl = new QLabel("Target World:", page);
    wLbl->setStyleSheet("font-weight: 600;");
    m_dpWorldCombo = new QComboBox(page);
    m_dpWorldCombo->setMinimumWidth(240);
    m_dpSearch = new QLineEdit(page);
    m_dpSearch->setPlaceholderText("Filter data packs (or drag & drop .zip / folders)...");
    m_dpSearch->setClearButtonEnabled(true);
    worldRow->addWidget(wLbl);
    worldRow->addWidget(m_dpWorldCombo);
    worldRow->addWidget(m_dpSearch, 1);
    lay->addLayout(worldRow);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);
    auto* addZipBtn = new QPushButton("+ Add Data Pack ZIP", page);
    addZipBtn->setObjectName("PrimaryBtn");
    auto* addFolderBtn = new QPushButton("+ Add Folder", page);
    auto* copyBtn = new QPushButton("Copy to Another World...", page);
    auto* detailsBtn = new QPushButton("Details", page);
    auto* remBtn = new QPushButton("Remove", page);
    remBtn->setObjectName("DangerBtn");
    auto* refreshBtn = new QPushButton("Refresh", page);
    auto* openBtn = new QPushButton("Open Data Packs Folder", page);
    bar->addWidget(addZipBtn);
    bar->addWidget(addFolderBtn);
    bar->addWidget(copyBtn);
    bar->addWidget(detailsBtn);
    bar->addWidget(remBtn);
    bar->addStretch();
    bar->addWidget(refreshBtn);
    bar->addWidget(openBtn);
    lay->addLayout(bar);

    m_dpTable = new QTableWidget(0, 5, page);
    m_dpTable->setHorizontalHeaderLabels({"Data Pack", "Format", "Description / Compatibility", "Modified", "Size"});
    m_dpTable->horizontalHeader()->setStretchLastSection(true);
    m_dpTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_dpTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_dpTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dpTable->setAlternatingRowColors(true);
    m_dpTable->setIconSize(QSize(26, 26));
    m_dpTable->setAcceptDrops(true);
    m_dpTable->viewport()->setAcceptDrops(true);
    m_dpTable->installEventFilter(this);
    m_dpTable->viewport()->installEventFilter(this);
    lay->addWidget(m_dpTable, 1);

    m_dpNbtInfoLbl = new QLabel(page);
    m_dpNbtInfoLbl->setObjectName("MutedText");
    m_dpNbtInfoLbl->setWordWrap(true);
    lay->addWidget(m_dpNbtInfoLbl);

    connect(m_dpWorldCombo, &QComboBox::currentIndexChanged, this, &InstanceVersionEditorDialog::rebuildDataPacksTable);
    connect(m_dpSearch, &QLineEdit::textChanged, this, &InstanceVersionEditorDialog::rebuildDataPacksTable);
    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        m_state->installedContentService().refreshProfileSync(m_targetId, false);
    });
    connect(addZipBtn, &QPushButton::clicked, this, [this]() {
        const QStringList files = QFileDialog::getOpenFileNames(this, "Add World Data Pack ZIP(s)", "", "ZIP Archives (*.zip)");
        if (!files.isEmpty()) importDroppedFiles(LocalContentType::DataPack, files);
    });
    connect(addFolderBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, "Add World Data Pack Folder");
        if (!dir.isEmpty()) importDroppedFiles(LocalContentType::DataPack, {dir});
    });
    connect(copyBtn, &QPushButton::clicked, this, [this]() {
        const QString wf = m_dpWorldCombo->currentData().toString();
        const QStringList rels = selectedRelativePaths(m_dpTable, 0);
        if (wf.isEmpty() || rels.isEmpty()) return;
        CopyContentDialog dlg(m_state, m_targetId, LocalContentType::DataPack, rels, wf, this);
        dlg.exec();
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this]() {
        const QString wf = m_dpWorldCombo->currentData().toString();
        const int r = m_dpTable->currentRow();
        if (wf.isEmpty() || r < 0 || !m_dpTable->item(r, 0)) return;
        const QString rel = m_dpTable->item(r, 0)->data(Qt::UserRole).toString();
        const auto snap = m_state->installedContentService().snapshot(m_targetId);
        if (const auto* w = snap.findWorld(wf)) {
            for (const auto& dp : w->dataPacks) {
                if (dp.relativePath == rel) { showContentItemDetails(dp); break; }
            }
        }
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const QString wf = m_dpWorldCombo->currentData().toString();
        const QStringList rels = selectedRelativePaths(m_dpTable, 0);
        if (wf.isEmpty() || rels.isEmpty()) return;
        const auto ans = QMessageBox::warning(
            this, "Confirm Data Pack Removal",
            QString("Permanently remove %1 selected data pack%2 from world '%3'?")
                .arg(rels.size()).arg(rels.size() == 1 ? "" : "s", wf),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        QString err;
        m_state->installedContentService().removeDataPacks(m_targetId, wf, rels, &err);
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Data Packs Failed", err);
    });
    connect(openBtn, &QPushButton::clicked, this, [this]() {
        const QString wf = m_dpWorldCombo->currentData().toString();
        if (wf.isEmpty()) {
            QMessageBox::information(this, "No World Selected", "Create or import a world first to open its datapacks folder.");
            return;
        }
        const QString dir = m_state->installedContentService().contentDirectoryPath(m_targetId, LocalContentType::DataPack, wf);
        const auto res = DirectoryOpener::openDirectory(dir, true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Data Packs Folder", res.errorMessage);
    });

    rebuildDataPacksWorldSelector();
    rebuildDataPacksTable();
    return page;
}

void InstanceVersionEditorDialog::rebuildDataPacksWorldSelector() {
    if (!m_dpWorldCombo) return;
    const QString prev = m_dpWorldCombo->currentData().toString();
    m_dpWorldCombo->blockSignals(true);
    m_dpWorldCombo->clear();

    const auto snap = m_state->installedContentService().snapshot(m_targetId);
    int idx = 0;
    bool matchedPrev = false;
    bool pickedWithPacks = false;
    for (int i = 0; i < snap.worlds.size(); ++i) {
        const auto& w = snap.worlds[i];
        m_dpWorldCombo->addItem(
            QString("%1  (folder: %2 • %3 pack%4)")
                .arg(w.displayName, w.folderName).arg(w.dataPacks.size()).arg(w.dataPacks.size() == 1 ? "" : "s"),
            w.folderName);
        if (!prev.isEmpty() && w.folderName == prev) {
            idx = i;
            matchedPrev = true;
        } else if (!matchedPrev && !pickedWithPacks && !w.dataPacks.isEmpty()) {
            idx = i;
            pickedWithPacks = true;
        }
    }
    if (m_dpWorldCombo->count() > 0) {
        m_dpWorldCombo->setCurrentIndex(idx);
    } else {
        m_dpWorldCombo->addItem("No worlds in this profile yet", "");
    }
    m_dpWorldCombo->blockSignals(false);
}

void InstanceVersionEditorDialog::rebuildDataPacksTable() {
    if (!m_dpTable || !m_dpWorldCombo) return;
    const QString wf = m_dpWorldCombo->currentData().toString();
    const auto snap = m_state->installedContentService().snapshot(m_targetId);
    const auto* world = snap.findWorld(wf);
    if (!world) {
        m_dpTable->setRowCount(0);
        if (m_dpNbtInfoLbl) m_dpNbtInfoLbl->setText("Create a world in Minecraft or import a world in the Worlds tab to manage world data packs.");
        return;
    }

    const QString q = m_dpSearch ? m_dpSearch->text().trimmed() : QString();
    QVector<InstalledContentItem> filtered;
    for (const auto& dp : world->dataPacks) {
        if (!q.isEmpty() && !dp.displayName.contains(q, Qt::CaseInsensitive) && !dp.fileName.contains(q, Qt::CaseInsensitive)) continue;
        filtered.push_back(dp);
    }

    m_dpTable->setRowCount(filtered.size());
    for (int i = 0; i < filtered.size(); ++i) {
        const auto& dp = filtered[i];
        auto* nameIt = new QTableWidgetItem(QIcon(IconFactory::installedContentPixmap(dp, 26)), dp.displayName);
        nameIt->setData(Qt::UserRole, dp.relativePath);
        m_dpTable->setItem(i, 0, nameIt);
        m_dpTable->setItem(i, 1, new QTableWidgetItem(dp.packFormatSummary.isEmpty() ? dp.version : dp.packFormatSummary));
        m_dpTable->setItem(i, 2, new QTableWidgetItem(dp.description.isEmpty() ? dp.compatSummary : dp.description));
        m_dpTable->setItem(i, 3, new QTableWidgetItem(dp.lastModifiedText));
        m_dpTable->setItem(i, 4, new QTableWidgetItem(dp.sizeText));
    }
    m_dpTable->resizeColumnsToContents();

    if (m_dpNbtInfoLbl) {
        if (!world->nbtEnabledDataPacks.isEmpty()) {
            m_dpNbtInfoLbl->setText(QString("Read-only level.dat Enabled DataPacks: %1")
                                        .arg(world->nbtEnabledDataPacks.join(", ")));
        } else {
            m_dpNbtInfoLbl->setText(QString("Showing data packs inside saves/%1/datapacks/.").arg(world->folderName));
        }
    }
}

QWidget* InstanceVersionEditorDialog::buildMpServersPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(8);

    auto* hdr = new QHBoxLayout();
    auto* info = new QLabel("Minecraft Multiplayer server list (servers.dat). Separate from Local Server Hosting.", page);
    info->setObjectName("SecondaryText");
    auto* addBtn = new QPushButton("+ Add Server Address", page);
    auto* remBtn = new QPushButton("Remove", page);
    hdr->addWidget(info, 1);
    hdr->addWidget(addBtn);
    hdr->addWidget(remBtn);
    lay->addLayout(hdr);

    m_mpTable = new QTableWidget(0, 3, page);
    m_mpTable->setHorizontalHeaderLabels({"Server Name", "Address", "Description / MOTD"});
    m_mpTable->horizontalHeader()->setStretchLastSection(true);
    m_mpTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_mpTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    lay->addWidget(m_mpTable, 1);

    connect(addBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString addr = QInputDialog::getText(this, "Add Multiplayer Server", "Server address (host:port):", QLineEdit::Normal, "127.0.0.1:25565", &ok);
        if (ok && !addr.trimmed().isEmpty()) {
            m_working.multiplayerServers.push_back({"Custom Server", addr.trimmed(), "Added in hikoLauncher", true});
            rebuildMpServersTable();
        }
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_mpTable->currentRow();
        if (r >= 0 && r < m_working.multiplayerServers.size()) {
            m_working.multiplayerServers.removeAt(r);
            rebuildMpServersTable();
        }
    });

    rebuildMpServersTable();
    return page;
}

void InstanceVersionEditorDialog::rebuildMpServersTable() {
    if (!m_mpTable) return;
    m_mpTable->setRowCount(m_working.multiplayerServers.size());
    for (int i = 0; i < m_working.multiplayerServers.size(); ++i) {
        const auto& s = m_working.multiplayerServers[i];
        m_mpTable->setItem(i, 0, new QTableWidgetItem(s.name));
        m_mpTable->setItem(i, 1, new QTableWidgetItem(s.address));
        m_mpTable->setItem(i, 2, new QTableWidgetItem(s.motd));
    }
    m_mpTable->resizeColumnsToContents();
}

QWidget* InstanceVersionEditorDialog::buildJavaMemoryPage() {
    auto* page = new QWidget(this);
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(10);

    // Ensure official Mojang javaVersion metadata is fetched/cached for this profile's MC version
    m_state->versionService().ensureVersionJavaMetadata(m_working.mcVersion, m_state->isOfflineMode());

    auto* f = new QFormLayout();
    f->setSpacing(9);

    m_javaReqLbl = new QLabel(page);
    m_javaReqLbl->setWordWrap(true);
    m_javaReqLbl->setObjectName("SecondaryText");
    f->addRow("Minecraft Requirement:", m_javaReqLbl);

    m_javaModeCombo = new QComboBox(page);
    m_javaModeCombo->addItem("Inherit Global Java Setting", static_cast<int>(JavaOverrideMode::InheritGlobal));
    m_javaModeCombo->addItem("Automatic Compatible Java (This Profile)", static_cast<int>(JavaOverrideMode::AutoForProfile));
    m_javaModeCombo->addItem("Manual Java Executable Override", static_cast<int>(JavaOverrideMode::ManualPath));
    const int modeIdx = m_javaModeCombo->findData(static_cast<int>(m_working.javaOverrideMode));
    if (modeIdx >= 0) m_javaModeCombo->setCurrentIndex(modeIdx);
    f->addRow("Java Selection Mode:", m_javaModeCombo);

    auto* manualWrap = new QWidget(page);
    auto* ml = new QVBoxLayout(manualWrap);
    ml->setContentsMargins(0, 0, 0, 0);
    ml->setSpacing(5);

    m_javaCombo = new QComboBox(manualWrap);
    auto repopulateJavaCombo = [this]() {
        const QString curPath = m_javaManualEdit ? m_javaManualEdit->text().trimmed() : m_working.javaPath;
        m_javaCombo->blockSignals(true);
        m_javaCombo->clear();
        m_javaCombo->addItem("Select detected Java runtime...", "");
        int matchIdx = 0;
        for (const auto& j : m_state->javaRuntimes()) {
            const QString label = QString("Java %1 (%2, %3) — %4%5")
                                      .arg(j.version.isEmpty() ? "?" : j.version,
                                           j.vendor.isEmpty() ? "Unknown" : j.vendor,
                                           javaOriginName(j.origin),
                                           j.path,
                                           j.verified ? "" : " [INVALID]");
            m_javaCombo->addItem(label, j.path);
            if (!curPath.isEmpty() && (j.path == curPath || j.canonicalPath == curPath)) {
                matchIdx = m_javaCombo->count() - 1;
            }
        }
        m_javaCombo->setCurrentIndex(matchIdx);
        m_javaCombo->blockSignals(false);
    };
    repopulateJavaCombo();

    auto* pathRow = new QHBoxLayout();
    pathRow->setSpacing(6);
    m_javaManualEdit = new QLineEdit(m_working.javaPath, manualWrap);
    m_javaManualEdit->setPlaceholderText("/usr/lib/jvm/.../bin/java");
    m_javaBrowseBtn = new QPushButton("Browse...", manualWrap);
    auto* installJavaBtn = new QPushButton("Install Java...", manualWrap);
    installJavaBtn->setObjectName("PinkBtn");
    pathRow->addWidget(m_javaManualEdit, 1);
    pathRow->addWidget(m_javaBrowseBtn);
    pathRow->addWidget(installJavaBtn);

    ml->addWidget(m_javaCombo);
    ml->addLayout(pathRow);
    f->addRow("Manual Java Override:", manualWrap);

    m_javaEffLbl = new QLabel(page);
    m_javaEffLbl->setWordWrap(true);
    f->addRow("Effective Java:", m_javaEffLbl);

    // Memory override section (§12)
    const auto& sys = m_state->systemInfo();
    const auto rec = LaunchConfig::computeRecommendedMemory(sys.totalRamMb, sys.availableRamMb);

    m_useGlobalMem = new QCheckBox("Use global memory allocation settings", page);
    m_useGlobalMem->setChecked(m_working.useGlobalMemory);
    m_minRamSpin = new QSpinBox(page);
    m_minRamSpin->setRange(256, qMax(1024, sys.totalRamMb - 512));
    m_minRamSpin->setSingleStep(256);
    m_minRamSpin->setValue(m_working.minRamMb);
    m_minRamSpin->setSuffix(" MB");
    m_minRamSpin->setEnabled(!m_working.useGlobalMemory);

    m_maxRamSpin = new QSpinBox(page);
    m_maxRamSpin->setRange(512, qMax(1024, sys.totalRamMb - 512));
    m_maxRamSpin->setSingleStep(256);
    m_maxRamSpin->setValue(m_working.maxRamMb);
    m_maxRamSpin->setSuffix(" MB");
    m_maxRamSpin->setEnabled(!m_working.useGlobalMemory);

    m_memWarnLbl = new QLabel(page);
    m_memWarnLbl->setWordWrap(true);

    // Linux Integrations (§13)
    m_useGlobalPerf = new QCheckBox("Use global GameMode / MangoHud settings", page);
    m_useGlobalPerf->setChecked(m_working.useGlobalPerf);
    m_gameModeChk = new QCheckBox(
        QString("Run with Feral GameMode (%1)").arg(sys.hasGameMode ? "gamemoderun detected" : "not installed"), page);
    m_gameModeChk->setChecked(m_working.enableGameMode);
    m_gameModeChk->setEnabled(!m_working.useGlobalPerf && sys.hasGameMode);
    m_mangoHudChk = new QCheckBox(
        QString("Enable MangoHud overlay (%1)").arg(sys.hasMangoHud ? "mangohud detected" : "not installed"), page);
    m_mangoHudChk->setChecked(m_working.enableMangoHud);
    m_mangoHudChk->setEnabled(!m_working.useGlobalPerf && sys.hasMangoHud);

    f->addRow(m_useGlobalMem);
    f->addRow("Minimum Heap (-Xms):", m_minRamSpin);
    f->addRow("Maximum Heap (-Xmx):", m_maxRamSpin);
    f->addRow("System Memory:", new QLabel(QString("%1 MB total / %2 MB available (Recommended: %3–%4 MB)")
                                               .arg(sys.totalRamMb).arg(sys.availableRamMb)
                                               .arg(rec.recommendedMinMb).arg(rec.recommendedMaxMb), page));
    f->addRow("", m_memWarnLbl);
    f->addRow("Linux Integrations:", m_useGlobalPerf);
    f->addRow("", m_gameModeChk);
    f->addRow("", m_mangoHudChk);

    outer->addLayout(f);
    outer->addStretch();

    auto updateManualEnabled = [this]() {
        const auto mode = static_cast<JavaOverrideMode>(m_javaModeCombo->currentData().toInt());
        const bool manual = (mode == JavaOverrideMode::ManualPath);
        m_javaCombo->setEnabled(manual);
        m_javaManualEdit->setEnabled(manual);
        m_javaBrowseBtn->setEnabled(manual);
        refreshEffectiveConfigPreview();
    };
    updateManualEnabled();

    connect(m_javaModeCombo, &QComboBox::currentIndexChanged, this, [updateManualEnabled](int) { updateManualEnabled(); });
    connect(m_javaCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString p = m_javaCombo->currentData().toString();
        if (!p.isEmpty()) m_javaManualEdit->setText(p);
        refreshEffectiveConfigPreview();
    });
    connect(m_javaManualEdit, &QLineEdit::textChanged, this, [this](const QString&) { refreshEffectiveConfigPreview(); });
    connect(m_javaBrowseBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Select Java Executable", "/usr/lib/jvm");
        if (!p.isEmpty()) {
            m_javaManualEdit->setText(p);
            m_state->addManualJava(p);
            refreshEffectiveConfigPreview();
        }
    });
    connect(installJavaBtn, &QPushButton::clicked, this, [this, repopulateJavaCombo]() {
        const auto req = m_state->javaRequirementForProfile(m_working);
        JavaInstallDialog dlg(m_state, req.recommendedMajor, this);
        if (dlg.exec() == QDialog::Accepted) {
            repopulateJavaCombo();
            refreshEffectiveConfigPreview();
        }
    });
    connect(m_useGlobalMem, &QCheckBox::toggled, this, [this](bool on) {
        m_minRamSpin->setEnabled(!on);
        m_maxRamSpin->setEnabled(!on);
        refreshEffectiveConfigPreview();
    });
    connect(m_minRamSpin, &QSpinBox::valueChanged, this, [this](int v) {
        if (v > m_maxRamSpin->value()) {
            m_maxRamSpin->blockSignals(true);
            m_maxRamSpin->setValue(v);
            m_maxRamSpin->blockSignals(false);
        }
        refreshEffectiveConfigPreview();
    });
    connect(m_maxRamSpin, &QSpinBox::valueChanged, this, [this](int v) {
        if (v < m_minRamSpin->value()) {
            m_minRamSpin->blockSignals(true);
            m_minRamSpin->setValue(v);
            m_minRamSpin->blockSignals(false);
        }
        refreshEffectiveConfigPreview();
    });
    connect(m_useGlobalPerf, &QCheckBox::toggled, this, [this, sys](bool on) {
        m_gameModeChk->setEnabled(!on && sys.hasGameMode);
        m_mangoHudChk->setEnabled(!on && sys.hasMangoHud);
        refreshEffectiveConfigPreview();
    });
    connect(m_gameModeChk, &QCheckBox::toggled, this, [this](bool) { refreshEffectiveConfigPreview(); });
    connect(m_mangoHudChk, &QCheckBox::toggled, this, [this](bool) { refreshEffectiveConfigPreview(); });
    connect(&m_state->versionService(), &MinecraftVersionService::versionJavaRequirementUpdated,
            this, [this](const QString&) { refreshEffectiveConfigPreview(); });
    connect(m_state, &AppState::javaRuntimesChanged, this, [this, repopulateJavaCombo]() {
        repopulateJavaCombo();
        refreshEffectiveConfigPreview();
    });

    return page;
}

QWidget* InstanceVersionEditorDialog::buildLaunchSettingsPage() {
    auto* page = new QWidget(this);
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(10);

    auto* f = new QFormLayout();
    f->setSpacing(9);

    m_useGlobalJvm = new QCheckBox("Use global JVM launch arguments", page);
    m_useGlobalJvm->setChecked(m_working.useGlobalJvmArgs);
    m_jvmArgsEdit = new QLineEdit(m_working.customJvmArgs, page);
    m_jvmArgsEdit->setPlaceholderText("e.g. -XX:+UseG1GC -Dsun.rmi.dgc.server.gcInterval=2147483646");
    m_jvmArgsEdit->setEnabled(!m_working.useGlobalJvmArgs);

    m_useGlobalWin = new QCheckBox("Use global default game window settings", page);
    m_useGlobalWin->setChecked(m_working.useGlobalWindow);

    auto* resRow = new QHBoxLayout();
    m_winWEdit = new QLineEdit(m_working.windowWidth, page);
    m_winHEdit = new QLineEdit(m_working.windowHeight, page);
    m_winWEdit->setEnabled(!m_working.useGlobalWindow);
    m_winHEdit->setEnabled(!m_working.useGlobalWindow);
    resRow->addWidget(m_winWEdit);
    resRow->addWidget(new QLabel("×", page));
    resRow->addWidget(m_winHEdit);

    auto* modeRow = new QHBoxLayout();
    m_startMaxChk = new QCheckBox("Start maximized", page);
    m_startMaxChk->setChecked(m_working.startMaximized);
    m_startMaxChk->setEnabled(!m_working.useGlobalWindow);
    m_fullscreenChk = new QCheckBox("Start fullscreen", page);
    m_fullscreenChk->setChecked(m_working.fullscreen);
    m_fullscreenChk->setEnabled(!m_working.useGlobalWindow);
    modeRow->addWidget(m_startMaxChk);
    modeRow->addWidget(m_fullscreenChk);
    modeRow->addStretch();

    m_accountOverrideCombo = new QComboBox(page);
    m_accountOverrideCombo->addItem("Use Global Active Account", "");
    for (const auto& a : m_state->accounts()) {
        m_accountOverrideCombo->addItem(QString("%1 (%2)").arg(a.username, accountTypeName(a.type)), a.id);
    }
    const int idx = m_accountOverrideCombo->findData(m_working.accountOverrideId);
    if (idx >= 0) m_accountOverrideCombo->setCurrentIndex(idx);

    f->addRow("JVM Arguments:", m_useGlobalJvm);
    f->addRow("Custom JVM Arguments:", m_jvmArgsEdit);
    f->addRow("Window Settings:", m_useGlobalWin);
    f->addRow("Game Window Size:", resRow);
    f->addRow("Window Mode:", modeRow);
    f->addRow("Account Override:", m_accountOverrideCombo);

    // Per-profile Custom Local Skin integration control (§19)
    auto* skinWrap = new QWidget(page);
    auto* skinLay = new QHBoxLayout(skinWrap);
    skinLay->setContentsMargins(0, 0, 0, 0);
    skinLay->setSpacing(6);
    m_customSkinModeCombo = new QComboBox(skinWrap);
    m_customSkinModeCombo->addItem("Automatic (Use CustomSkinLoader)", static_cast<int>(CustomSkinProfileMode::Auto));
    m_customSkinModeCombo->addItem("Enabled", static_cast<int>(CustomSkinProfileMode::Enabled));
    m_customSkinModeCombo->addItem("Disabled for This Profile", static_cast<int>(CustomSkinProfileMode::Disabled));
    const int smIdx = m_customSkinModeCombo->findData(static_cast<int>(m_working.customSkinMode));
    if (smIdx >= 0) m_customSkinModeCombo->setCurrentIndex(smIdx);
    m_installSkinModBtn = new QPushButton("Install CustomSkinLoader...", skinWrap);
    skinLay->addWidget(m_customSkinModeCombo, 1);
    skinLay->addWidget(m_installSkinModBtn);
    f->addRow("Custom Local Skins:", skinWrap);

    m_customSkinStatusLbl = new QLabel(page);
    m_customSkinStatusLbl->setObjectName("MutedText");
    m_customSkinStatusLbl->setWordWrap(true);
    f->addRow("", m_customSkinStatusLbl);

    connect(m_customSkinModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        m_working.customSkinMode = static_cast<CustomSkinProfileMode>(m_customSkinModeCombo->currentData().toInt());
        refreshEffectiveConfigPreview();
    });
    connect(m_installSkinModBtn, &QPushButton::clicked, this, [this]() {
        if (!m_state || m_working.loader == LoaderType::Vanilla) return;
        RemoteProjectSummary cslProj;
        cslProj.providerId = ProviderId::Modrinth;
        cslProj.projectId = LocalSkinService::customSkinLoaderModrinthProjectId();
        cslProj.slug = "customskinloader";
        cslProj.name = "CustomSkinLoader";
        cslProj.contentType = ContentType::Mod;
        DependencyDialog depDlg(cslProj, m_state, m_working.id,
                                LocalSkinService::recommendedCustomSkinLoaderVersionId(m_working), this);
        if (depDlg.exec() == QDialog::Accepted) {
            m_state->installedContentService().refreshProfileSync(m_working.id, false);
            refreshEffectiveConfigPreview();
        }
    });
    outer->addLayout(f);

    // Live Effective Launch Configuration Summary (§13)
    auto* effCard = new QFrame(page);
    effCard->setObjectName("SubPanel");
    auto* ecLay = new QVBoxLayout(effCard);
    ecLay->setContentsMargins(12, 10, 12, 10);
    ecLay->setSpacing(4);
    auto* ecHdr = new QLabel("Effective Launch Configuration", effCard);
    ecHdr->setStyleSheet("font-weight: 700;");
    m_effSummaryLbl = new QLabel(effCard);
    m_effSummaryLbl->setObjectName("SecondaryText");
    m_effSummaryLbl->setWordWrap(true);
    m_effSummaryLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ecLay->addWidget(ecHdr);
    ecLay->addWidget(m_effSummaryLbl);
    outer->addWidget(effCard);
    outer->addStretch();

    connect(m_useGlobalJvm, &QCheckBox::toggled, this, [this](bool on) {
        m_jvmArgsEdit->setEnabled(!on);
        refreshEffectiveConfigPreview();
    });
    connect(m_jvmArgsEdit, &QLineEdit::textChanged, this, [this](const QString&) { refreshEffectiveConfigPreview(); });
    connect(m_useGlobalWin, &QCheckBox::toggled, this, [this](bool on) {
        m_winWEdit->setEnabled(!on);
        m_winHEdit->setEnabled(!on);
        m_startMaxChk->setEnabled(!on);
        m_fullscreenChk->setEnabled(!on);
        refreshEffectiveConfigPreview();
    });
    connect(m_winWEdit, &QLineEdit::textChanged, this, [this](const QString&) { refreshEffectiveConfigPreview(); });
    connect(m_winHEdit, &QLineEdit::textChanged, this, [this](const QString&) { refreshEffectiveConfigPreview(); });
    connect(m_startMaxChk, &QCheckBox::toggled, this, [this](bool) { refreshEffectiveConfigPreview(); });
    connect(m_fullscreenChk, &QCheckBox::toggled, this, [this](bool) { refreshEffectiveConfigPreview(); });
    connect(m_accountOverrideCombo, &QComboBox::currentIndexChanged, this, [this](int) { refreshEffectiveConfigPreview(); });

    refreshEffectiveConfigPreview();
    return page;
}

void InstanceVersionEditorDialog::refreshEffectiveConfigPreview() {
    GameProfile preview = m_working;
    if (m_mcVerCombo && !m_mcVerCombo->currentText().trimmed().isEmpty()) {
        preview.mcVersion = m_mcVerCombo->currentText().trimmed();
    }
    if (m_loaderCombo) preview.loader = static_cast<LoaderType>(m_loaderCombo->currentIndex());
    if (m_javaModeCombo) {
        preview.javaOverrideMode = static_cast<JavaOverrideMode>(m_javaModeCombo->currentData().toInt());
        preview.useGlobalJava = (preview.javaOverrideMode == JavaOverrideMode::InheritGlobal);
    }
    if (m_javaManualEdit) preview.javaPath = m_javaManualEdit->text().trimmed();
    if (m_useGlobalMem) preview.useGlobalMemory = m_useGlobalMem->isChecked();
    if (m_minRamSpin) preview.minRamMb = m_minRamSpin->value();
    if (m_maxRamSpin) preview.maxRamMb = m_maxRamSpin->value();
    if (m_useGlobalPerf) preview.useGlobalPerf = m_useGlobalPerf->isChecked();
    if (m_gameModeChk) preview.enableGameMode = m_gameModeChk->isChecked();
    if (m_mangoHudChk) preview.enableMangoHud = m_mangoHudChk->isChecked();
    if (m_useGlobalJvm) preview.useGlobalJvmArgs = m_useGlobalJvm->isChecked();
    if (m_jvmArgsEdit) preview.customJvmArgs = m_jvmArgsEdit->text().trimmed();
    if (m_useGlobalWin) preview.useGlobalWindow = m_useGlobalWin->isChecked();
    if (m_winWEdit) preview.windowWidth = m_winWEdit->text().trimmed();
    if (m_winHEdit) preview.windowHeight = m_winHEdit->text().trimmed();
    if (m_startMaxChk) preview.startMaximized = m_startMaxChk->isChecked();
    if (m_fullscreenChk) preview.fullscreen = m_fullscreenChk->isChecked();
    if (m_accountOverrideCombo) preview.accountOverrideId = m_accountOverrideCombo->currentData().toString();
    if (m_customSkinModeCombo) {
        preview.customSkinMode = static_cast<CustomSkinProfileMode>(m_customSkinModeCombo->currentData().toInt());
    }
    if (m_customSkinStatusLbl && m_installSkinModBtn) {
        const Account* effAcc = !preview.accountOverrideId.isEmpty()
                                    ? m_state->accountRepository().findById(preview.accountOverrideId)
                                    : m_state->activeAccount();
        if (!effAcc) effAcc = m_state->activeAccount();
        const auto snap = m_state->installedContentService().snapshot(m_working.id);
        const auto rep = LocalSkinService::evaluateProfileSkinSupport(
            preview, effAcc, snap.mods, m_state->settings().enableCustomLocalSkins,
            m_state->settings().experimentalVanillaSkins);
        m_customSkinStatusLbl->setText(rep.summary + " — " + rep.explanation);
        m_installSkinModBtn->setVisible(preview.loader != LoaderType::Vanilla && !rep.customSkinLoaderInstalled);
        m_installSkinModBtn->setEnabled(!m_state->isOfflineMode() && preview.customSkinMode != CustomSkinProfileMode::Disabled);
    }

    const EffectiveLaunchConfig eff = m_state->resolveEffectiveLaunchConfig(preview);

    if (m_javaReqLbl) {
        m_javaReqLbl->setText(QString("Minecraft %1 — %2").arg(preview.mcVersion, eff.javaSelection.requirement.summary));
    }
    if (m_javaEffLbl) {
        const QString exeLine = eff.javaSelection.executablePath.isEmpty()
                                    ? "(None selected)"
                                    : eff.javaSelection.executablePath;
        m_javaEffLbl->setText(QString("[%1] %2\n%3")
                                  .arg(eff.javaSelection.modeLabel, exeLine, eff.javaSelection.statusMessage));
        if (eff.javaSelection.found && eff.javaSelection.compatible) {
            m_javaEffLbl->setStyleSheet("color: #72D6A0;");
        } else if (eff.javaSelection.found && !eff.javaSelection.compatible) {
            m_javaEffLbl->setStyleSheet("color: #E6B86A; font-weight: 600;");
        } else {
            m_javaEffLbl->setStyleSheet("color: #E57373; font-weight: 600;");
        }
    }
    if (m_memWarnLbl) {
        m_memWarnLbl->setText(eff.memoryValidation.message);
        if (!eff.memoryValidation.valid) {
            m_memWarnLbl->setStyleSheet("color: #E57373; font-weight: 600;");
        } else if (eff.memoryValidation.hasWarning) {
            m_memWarnLbl->setStyleSheet("color: #E6B86A; font-weight: 600;");
        } else {
            m_memWarnLbl->setStyleSheet("");
            m_memWarnLbl->setObjectName("MutedText");
        }
    }
    if (m_effSummaryLbl) {
        QStringList wrappers;
        if (eff.useGameMode) wrappers << "gamemoderun";
        if (eff.useMangoHud) wrappers << "mangohud";
        const QString winDesc = eff.fullscreen
                                    ? "Fullscreen"
                                    : (eff.startMaximized
                                           ? QString("%1×%2 (Maximized)").arg(eff.windowWidth).arg(eff.windowHeight)
                                           : QString("%1×%2").arg(eff.windowWidth).arg(eff.windowHeight));
        m_effSummaryLbl->setText(
            QString("Account: %1\n"
                    "Java: %2 (%3)\n"
                    "Heap: %4–%5 MB (%6)\n"
                    "Structured JVM Args: %7\n"
                    "Window: %8 (%9)\n"
                    "Linux Wrappers: %10")
                .arg(eff.accountSummary,
                     eff.javaSelection.executablePath.isEmpty() ? "(No compatible Java)" : eff.javaSelection.executablePath,
                     eff.javaSelection.compatible ? "Compatible" : "Action Needed")
                .arg(eff.minRamMb).arg(eff.maxRamMb)
                .arg(eff.memoryIsOverride ? "Profile Override" : (eff.memoryIsAuto ? "Global Auto" : "Global Manual"),
                     eff.jvmArguments.join(" "),
                     winDesc,
                     eff.windowIsOverride ? "Profile Override" : "Global Default",
                     wrappers.isEmpty() ? "None" : wrappers.join(" + ")));
    }
}

QWidget* InstanceVersionEditorDialog::buildBackupsPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    auto* btn = new QPushButton("+ Create Backup of This Profile", page);
    btn->setObjectName("PrimaryBtn");
    lay->addWidget(btn, 0, Qt::AlignLeft);

    auto* list = new QListWidget(page);
    auto refreshBackupsList = [this, list]() {
        list->clear();
        for (const auto& b : m_state->backupService().backups()) {
            if (b.targetId == m_working.id || b.targetId.startsWith(m_working.id + "::")) {
                list->addItem(QString("%1  •  %2  •  %3  •  %4")
                                  .arg(backupScopeDisplayName(b.scope),
                                       b.targetName,
                                       b.createdAt.left(19),
                                       TaskManager::formatBytes(b.sizeBytes)));
            }
        }
        if (list->count() == 0) {
            auto* empty = new QListWidgetItem("No backups created for this profile yet.");
            empty->setFlags(Qt::NoItemFlags);
            list->addItem(empty);
        }
    };
    refreshBackupsList();
    lay->addWidget(list, 1);

    connect(btn, &QPushButton::clicked, this, [this, refreshBackupsList]() {
        BackupCreateRequest req;
        req.scope = BackupScope::ClientProfile;
        req.targetId = m_working.id;
        req.triggerReason = "manual";
        const auto res = m_state->backupService().createBackupSync(req);
        if (res.ok) {
            refreshBackupsList();
            QMessageBox::information(
                this, "Backup Created",
                QString("Created verified backup for '%1'.\n\nArchive:\n%2\nSize: %3")
                    .arg(m_working.name, res.record.archivePath, TaskManager::formatBytes(res.record.sizeBytes)));
        } else {
            QMessageBox::warning(this, "Backup Failed", res.errorMessage);
        }
    });
    return page;
}

QWidget* InstanceVersionEditorDialog::buildLogsPage() {
    const QString logPath = m_state->launcherService().latestLogPathForProfile(m_working.id);
    m_logsWidget = new LogViewerWidget("Minecraft", logPath.isEmpty() ? (m_working.installPath + "/logs/latest.log") : logPath, this);
    const auto& profLogs = m_state->launcherService().gameLogsForProfile(m_working.id);
    if (!profLogs.isEmpty()) {
        m_logsWidget->setEntries(profLogs);
    } else {
        // If latest.log exists on disk from a previous run, load it cleanly
        QFile lf(logPath);
        if (lf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QStringList lines = QString::fromUtf8(lf.readAll()).split('\n', Qt::SkipEmptyParts);
            m_logsWidget->setRawLines(lines, "Minecraft");
        } else {
            m_logsWidget->setEntries(m_state->logs());
        }
    }
    connect(&m_state->launcherService(), &MinecraftLauncherService::gameLogAdded,
            this, [this](const QString& pid, const LogEntry& entry) {
        if (pid == m_working.id && m_logsWidget) {
            m_logsWidget->appendEntry(entry);
        }
    });
    return m_logsWidget;
}

void InstanceVersionEditorDialog::refreshEditorLoaderVersions(bool forceRefresh) {
    if (!m_loaderCombo || !m_loaderVerCombo || !m_mcVerCombo) return;
    const auto loader = static_cast<LoaderType>(m_loaderCombo->currentIndex());
    const QString mcVer = m_mcVerCombo->currentText().trimmed();
    m_loaderVerCombo->clear();

    if (loader == LoaderType::Vanilla) {
        m_loaderVerCombo->addItem("None (Pure Vanilla)", "");
        m_loaderVerCombo->setEnabled(false);
        if (m_refreshLoaderBtn) m_refreshLoaderBtn->setEnabled(false);
        if (m_loaderStatusLbl) {
            m_loaderStatusLbl->setText("Pure official Mojang Vanilla Minecraft.");
            m_loaderStatusLbl->setStyleSheet("");
        }
        return;
    }

    if (m_refreshLoaderBtn) m_refreshLoaderBtn->setEnabled(!m_state->isOfflineMode());
    const auto cached = m_state->loaderMetadataService().cachedVersions(loader, mcVer);
    if (cached.state != LoaderQueryState::Idle) {
        applyEditorLoaderQueryResult(loader, mcVer, cached);
    } else if (loader == m_working.loader && mcVer == m_working.mcVersion && !m_working.loaderVersion.isEmpty()) {
        m_loaderVerCombo->addItem(m_working.loaderVersion + "  (Configured)", m_working.loaderVersion);
        m_loaderVerCombo->setEnabled(true);
    }
    m_state->loaderMetadataService().fetchVersionsForMinecraft(loader, mcVer, m_state->isOfflineMode(), forceRefresh);
}

void InstanceVersionEditorDialog::applyEditorLoaderQueryResult(LoaderType loader,
                                                               const QString& mcVersion,
                                                               const LoaderVersionQueryResult& result) {
    if (!m_loaderCombo || !m_loaderVerCombo || !m_mcVerCombo) return;
    const auto curLoader = static_cast<LoaderType>(m_loaderCombo->currentIndex());
    const QString curMc = m_mcVerCombo->currentText().trimmed();
    if (loader != curLoader || mcVersion != curMc) return;

    const QString desiredVer = (loader == m_working.loader && mcVersion == m_working.mcVersion && !m_working.loaderVersion.isEmpty())
                                   ? m_working.loaderVersion
                                   : m_loaderVerCombo->currentData().toString();
    m_loaderVerCombo->clear();

    if (result.state == LoaderQueryState::Loading && result.versions.isEmpty()) {
        if (!desiredVer.isEmpty()) {
            m_loaderVerCombo->addItem(desiredVer + "  (Configured)", desiredVer);
        } else {
            m_loaderVerCombo->addItem(QString("Loading %1 versions...").arg(loaderName(loader)), "");
        }
        m_loaderVerCombo->setEnabled(!desiredVer.isEmpty());
        if (m_loaderStatusLbl) {
            m_loaderStatusLbl->setText(result.statusMessage);
            m_loaderStatusLbl->setStyleSheet("");
        }
        return;
    }

    if (result.versions.isEmpty()) {
        if (!desiredVer.isEmpty() && loader == m_origLoader && mcVersion == m_origMcVersion) {
            m_loaderVerCombo->addItem(desiredVer + "  (Configured)", desiredVer);
            m_loaderVerCombo->setEnabled(true);
        } else {
            m_loaderVerCombo->addItem(result.statusMessage.isEmpty() ? "No compatible loader versions" : result.statusMessage, "");
            m_loaderVerCombo->setEnabled(false);
        }
        if (m_loaderStatusLbl) {
            m_loaderStatusLbl->setText(result.statusMessage);
            m_loaderStatusLbl->setStyleSheet(result.state == LoaderQueryState::Error
                                                 ? "color: #E57373; font-weight: 600;"
                                                 : "color: #E6B86A; font-weight: 600;");
        }
        return;
    }

    int selIdx = 0;
    bool matchedDesired = false;
    bool matchedStable = false;
    for (int i = 0; i < result.versions.size(); ++i) {
        const auto& v = result.versions[i];
        const bool isCached = m_state->loaderMetadataService().isProfileOverlayCached(loader, mcVersion, v.version);
        const QString label = isCached ? (v.displayLabel() + "  [Cached]") : v.displayLabel();
        m_loaderVerCombo->addItem(label, v.version);
        if (!desiredVer.isEmpty() && v.version == desiredVer) {
            selIdx = i;
            matchedDesired = true;
        } else if (!matchedDesired && !matchedStable && (v.recommended || v.stable)) {
            selIdx = i;
            matchedStable = true;
        }
    }
    m_loaderVerCombo->setCurrentIndex(selIdx);
    m_loaderVerCombo->setEnabled(true);
    if (m_loaderStatusLbl) {
        m_loaderStatusLbl->setText(result.statusMessage);
        m_loaderStatusLbl->setStyleSheet(result.state == LoaderQueryState::Ready
                                             ? "color: #72D6A0;"
                                             : (result.state == LoaderQueryState::OfflineCached ? "color: #E6B86A;" : ""));
    }
}

bool InstanceVersionEditorDialog::commitTargetChanges() {
    const QString newMcVer = (m_mcVerCombo && !m_mcVerCombo->currentText().trimmed().isEmpty())
                                 ? m_mcVerCombo->currentText().trimmed()
                                 : m_working.mcVersion;
    const LoaderType newLoader = m_loaderCombo
                                     ? static_cast<LoaderType>(m_loaderCombo->currentIndex())
                                     : m_working.loader;
    const QString newLoaderVer = (newLoader == LoaderType::Vanilla)
                                     ? QString()
                                     : (m_loaderVerCombo ? m_loaderVerCombo->currentData().toString().trimmed() : m_working.loaderVersion);

    const bool coreVersionChanged = (newMcVer != m_origMcVersion) ||
                                    (newLoader != m_origLoader) ||
                                    (newLoaderVer != m_origLoaderVersion);

    if (coreVersionChanged) {
        if (newLoader != LoaderType::Vanilla && newLoaderVer.isEmpty()) {
            QMessageBox::warning(this, "Select Compatible Loader Version",
                                 QString("Please select a valid compatible %1 version for Minecraft %2 before saving.")
                                     .arg(loaderName(newLoader), newMcVer));
            return false;
        }
        const auto ans = QMessageBox::question(
            this, "Confirm Minecraft / Loader Change",
            QString("Change this profile from Minecraft %1 (%2%3) to Minecraft %4 (%5%6)?\n\n"
                    "The previous installation state will be reset to Not Installed so required loader and game files "
                    "are verified on next Play. All mutable files (worlds, mods, configs, packs) will be preserved untouched.")
                .arg(m_origMcVersion, loaderName(m_origLoader),
                     m_origLoaderVersion.isEmpty() ? "" : (" " + m_origLoaderVersion),
                     newMcVer, loaderName(newLoader),
                     newLoaderVer.isEmpty() ? "" : (" " + newLoaderVer)),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (ans != QMessageBox::Yes) return false;

        m_working.installState = ProfileInstallState::NotInstalled;
        m_working.installed = false;
        m_origMcVersion = newMcVer;
        m_origLoader = newLoader;
        m_origLoaderVersion = newLoaderVer;
    }

    if (m_nameEdit && !m_nameEdit->text().trimmed().isEmpty()) {
        m_working.name = m_nameEdit->text().trimmed();
    }
    if (m_iconCombo) m_working.iconKey = m_iconCombo->currentText();
    if (m_iconPathEdit) m_working.customIconPath = m_iconPathEdit->text().trimmed();
    if (m_coverCombo) m_working.coverKey = m_coverCombo->currentData().toString();
    if (m_coverPathEdit) m_working.coverImagePath = m_coverPathEdit->text().trimmed();
    m_working.mcVersion = newMcVer;
    m_working.loader = newLoader;
    m_working.loaderVersion = newLoaderVer;

    m_working.javaOverrideMode = static_cast<JavaOverrideMode>(m_javaModeCombo->currentData().toInt());
    m_working.useGlobalJava = (m_working.javaOverrideMode == JavaOverrideMode::InheritGlobal);
    m_working.javaPath = m_javaManualEdit->text().trimmed();
    m_working.useGlobalMemory = m_useGlobalMem->isChecked();
    m_working.minRamMb = m_minRamSpin->value();
    m_working.maxRamMb = m_maxRamSpin->value();
    m_working.useGlobalPerf = m_useGlobalPerf->isChecked();
    m_working.enableGameMode = m_gameModeChk->isChecked();
    m_working.enableMangoHud = m_mangoHudChk->isChecked();
    m_working.useGlobalJvmArgs = m_useGlobalJvm->isChecked();
    m_working.customJvmArgs = m_jvmArgsEdit->text().trimmed();
    m_working.useGlobalWindow = m_useGlobalWin->isChecked();
    m_working.windowWidth = m_winWEdit->text().trimmed();
    m_working.windowHeight = m_winHEdit->text().trimmed();
    m_working.startMaximized = m_startMaxChk->isChecked();
    m_working.fullscreen = m_fullscreenChk->isChecked();
    m_working.accountOverrideId = m_accountOverrideCombo->currentData().toString();
    if (m_customSkinModeCombo) {
        m_working.customSkinMode = static_cast<CustomSkinProfileMode>(m_customSkinModeCombo->currentData().toInt());
    }
    // Preserve latest live disk content counts managed by InstalledContentService
    if (const auto* live = m_state->findTarget(m_working.id)) {
        m_working.mods = live->mods;
        m_working.worlds = live->worlds;
        m_working.resourcePacks = live->resourcePacks;
        m_working.shaderPacks = live->shaderPacks;
        m_working.dataPacks = live->dataPacks;
        m_working.texturePacks = live->texturePacks;
    }
    m_state->updateTarget(m_working);
    return true;
}

} // namespace hiko
