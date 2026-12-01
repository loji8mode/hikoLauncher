#include "InstanceVersionEditorDialog.h"
#include "CreateServerWizard.h"
#include "SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"
#include "../widgets/ProfileMediaManager.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace hiko {

static QString compatStateText(CompatState c) {
    switch (c) {
        case CompatState::Compatible: return "Compatible";
        case CompatState::UpdateAvailable: return "Update Available";
        case CompatState::MissingDependency: return "Missing Dependency";
        case CompatState::PotentialIncompatibility: return "Potential Incompatibility";
        case CompatState::UnknownCompatibility: return "Unknown Compatibility";
    }
    return "Unknown";
}

InstanceVersionEditorDialog::InstanceVersionEditorDialog(AppState* state,
                                                         const QString& targetId,
                                                         int initialSection,
                                                         QWidget* parent)
    : QDialog(parent), m_state(state), m_targetId(targetId) {
    if (auto* t = m_state->findTarget(targetId)) {
        m_working = *t;
    }

    setWindowTitle(QString("%1 — Profile Editor").arg(m_working.name));
    resize(1040, 680);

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
        commitTargetChanges();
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
    m_stack->addWidget(buildPacksPage("Resource Packs", "Installed resource packs for this profile.", &m_working.resourcePacks, &m_rpTable));
    m_stack->addWidget(buildPacksPage("Shader Packs", "Shader packs used by Iris or OptiFine.", &m_working.shaderPacks, &m_spTable));
    m_stack->addWidget(buildPacksPage("Data Packs", "World data packs managed for this profile.", &m_working.dataPacks, &m_dpTable));
    m_stack->addWidget(buildWorldsPage());
    m_stack->addWidget(buildMpServersPage());
    m_stack->addWidget(buildJavaMemoryPage());
    m_stack->addWidget(buildLaunchSettingsPage());
    m_stack->addWidget(buildBackupsPage());
    m_stack->addWidget(buildLogsPage());
    m_stack->addWidget(buildPacksPage("Texture Packs (Legacy)", "Historical pre-1.6 texture packs where applicable.", &m_working.texturePacks, &m_tpTable));

    body->addWidget(m_sectionList);
    body->addWidget(m_stack, 1);
    root->addLayout(body, 1);

    connect(m_sectionList, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    m_sectionList->setCurrentRow(qBound(0, initialSection, m_sectionList->count() - 1));

    // Footer
    auto* footer = new QHBoxLayout();
    auto* note = new QLabel("Unified profile editor shared across standard versions, custom profiles, and modpacks.", this);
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
        commitTargetChanges();
        accept();
    });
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
    m_loaderVerEdit = new QLineEdit(m_working.loaderVersion, card);
    m_loaderVerEdit->setPlaceholderText("Loader version metadata pending (Milestone 2.1)");
    m_loaderVerEdit->setEnabled(false);
    loaderRow->addWidget(m_loaderCombo);
    loaderRow->addWidget(m_loaderVerEdit, 1);

    fl->addRow("Profile Name:", m_nameEdit);
    fl->addRow("Icon:", iconRow);
    fl->addRow("Cover Image:", coverRow);
    fl->addRow("Minecraft Version:", m_mcVerCombo);
    fl->addRow("Loader:", loaderRow);
    fl->addRow("Origin / Source:", new QLabel(m_working.sourceMetadata.isEmpty() ? profileOriginName(m_working.origin) : m_working.sourceMetadata, card));
    fl->addRow("Game Directory:", new QLabel(m_working.gameDir.isEmpty() ? m_working.installPath : m_working.gameDir, card));
    fl->addRow("Local Disk Content:", new QLabel(
        QString("%1 mods  •  %2 shaders  •  %3 resource packs  •  %4 worlds")
            .arg(m_working.mods.size()).arg(m_working.shaderPacks.size())
            .arg(m_working.resourcePacks.size()).arg(m_working.worlds.size()), card));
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
    auto* repairBtn = new QPushButton("Verify / Repair (Planned)", page);
    auto* createSrvBtn = new QPushButton("Create Local Server...", page);
    createSrvBtn->setObjectName("PinkBtn");
    actions->addWidget(openDir);
    actions->addWidget(repairBtn);
    actions->addWidget(createSrvBtn);
    actions->addStretch();
    lay->addLayout(actions);
    lay->addStretch();

    connect(openDir, &QPushButton::clicked, this, [this]() {
        const QString targetDir = m_working.gameDir.isEmpty() ? m_working.installPath : m_working.gameDir;
        QDir().mkpath(targetDir);
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(targetDir))) {
            QMessageBox::information(this, "Profile Game Directory", "Game directory:\n" + targetDir);
        }
    });
    connect(repairBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Verify / Repair (Planned)",
                                 "Minecraft file installation and verification will be implemented in Milestone 2.1.");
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

    // Search, Filter, Sort (§17)
    auto* top = new QHBoxLayout();
    m_modSearch = new QLineEdit(page);
    m_modSearch->setPlaceholderText("Search installed mods...");
    m_modSearch->setClearButtonEnabled(true);

    m_modFilter = new QComboBox(page);
    m_modFilter->addItems({"All States", "Enabled", "Disabled", "Updates Available", "Warnings / Missing Deps", "Client Side", "Server Side", "Both Sides"});

    m_modSort = new QComboBox(page);
    m_modSort->addItems({"Sort: Name (A-Z)", "Sort: Status", "Sort: Side"});

    top->addWidget(m_modSearch, 1);
    top->addWidget(m_modFilter);
    top->addWidget(m_modSort);
    lay->addLayout(top);

    // Action Bar
    auto* bar = new QHBoxLayout();
    auto* addLocalBtn = new QPushButton("+ Add Local JAR", page);
    auto* checkUpdBtn = new QPushButton("Check Updates", page);
    auto* updAllBtn = new QPushButton("Update All Compatible", page);
    updAllBtn->setObjectName("PrimaryBtn");
    auto* toggleBtn = new QPushButton("Toggle Selected", page);
    auto* detailsBtn = new QPushButton("Mod Details && Deps", page);
    auto* removeBtn = new QPushButton("Remove Selected", page);
    removeBtn->setObjectName("DangerBtn");
    auto* openModsDir = new QPushButton("Open Mods Folder", page);

    bar->addWidget(addLocalBtn);
    bar->addWidget(checkUpdBtn);
    bar->addWidget(updAllBtn);
    bar->addWidget(toggleBtn);
    bar->addWidget(detailsBtn);
    bar->addWidget(removeBtn);
    bar->addStretch();
    bar->addWidget(openModsDir);
    lay->addLayout(bar);

    m_modsTable = new QTableWidget(0, 7, page);
    m_modsTable->setHorizontalHeaderLabels({"Enabled", "Mod Name", "Version", "Side", "Compatibility / State", "Source", "Size"});
    m_modsTable->horizontalHeader()->setStretchLastSection(true);
    m_modsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_modsTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_modsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_modsTable->setAlternatingRowColors(true);
    lay->addWidget(m_modsTable, 1);

    auto* legend = new QLabel(
        "Note: 'Unknown Compatibility' (e.g., local JARs without external metadata) is shown distinctly and never treated as confirmed incompatibility (§17).",
        page);
    legend->setObjectName("MutedText");
    legend->setWordWrap(true);
    lay->addWidget(legend);

    connect(m_modSearch, &QLineEdit::textChanged, this, &InstanceVersionEditorDialog::rebuildModsTable);
    connect(m_modFilter, &QComboBox::currentIndexChanged, this, &InstanceVersionEditorDialog::rebuildModsTable);
    connect(m_modSort, &QComboBox::currentIndexChanged, this, &InstanceVersionEditorDialog::rebuildModsTable);

    connect(addLocalBtn, &QPushButton::clicked, this, [this]() {
        const QString f = QFileDialog::getOpenFileName(this, "Add Local Mod JAR (Mock)", "", "Java Archives (*.jar)");
        if (!f.isEmpty()) {
            const QString fname = f.section('/', -1);
            m_working.mods.push_back({"m-local-" + fname, fname.chopped(4), fname, "Local", "Local", "Local File",
                                      "Added locally via file picker (mock).", "Local JAR", true, ModSide::Unknown,
                                      CompatState::UnknownCompatibility, {}, "", "240 KB", "#A1A8B0"});
            rebuildModsTable();
        }
    });
    connect(checkUpdBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Check for Mod Updates (Mock)", "Mock check complete: 1 compatible update available (Sodium 0.6.5 -> 0.6.9).");
    });
    connect(updAllBtn, &QPushButton::clicked, this, [this]() {
        int updated = 0;
        for (auto& m : m_working.mods) {
            if (m.compat == CompatState::UpdateAvailable) {
                m.version = m.latestVersion;
                m.compat = CompatState::Compatible;
                ++updated;
            }
        }
        rebuildModsTable();
        QMessageBox::information(this, "Update All Compatible (Mock)",
                                 QString("Updated %1 compatible mod(s) in mock data.").arg(updated));
    });
    connect(toggleBtn, &QPushButton::clicked, this, [this]() {
        const auto rows = m_modsTable->selectionModel()->selectedRows();
        for (const auto& idx : rows) {
            const QString id = m_modsTable->item(idx.row(), 1)->data(Qt::UserRole).toString();
            for (auto& m : m_working.mods) if (m.id == id) m.enabled = !m.enabled;
        }
        rebuildModsTable();
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_modsTable->currentRow();
        if (r < 0) return;
        const QString id = m_modsTable->item(r, 1)->data(Qt::UserRole).toString();
        for (const auto& m : m_working.mods) {
            if (m.id == id) {
                QMessageBox::information(
                    this, "Mod Details — " + m.name,
                    QString("Name: %1\nFile: %2\nVersion: %3 (Latest: %4)\nAuthor: %5\nSource: %6\nSide: %7\nStatus: %8\nDependencies: %9\nMissing Dep: %10\n\n%11")
                        .arg(m.name, m.fileName, m.version, m.latestVersion, m.author, m.source,
                             modSideName(m.side), compatStateText(m.compat),
                             m.dependencies.isEmpty() ? "None" : m.dependencies.join(", "),
                             m.missingDepName.isEmpty() ? "None" : m.missingDepName,
                             m.description));
                break;
            }
        }
    });
    connect(removeBtn, &QPushButton::clicked, this, [this]() {
        const auto rows = m_modsTable->selectionModel()->selectedRows();
        if (rows.isEmpty()) return;
        QStringList ids;
        for (const auto& idx : rows) ids << m_modsTable->item(idx.row(), 1)->data(Qt::UserRole).toString();
        QVector<ModItem> kept;
        for (const auto& m : m_working.mods) if (!ids.contains(m.id)) kept.push_back(m);
        m_working.mods = kept;
        rebuildModsTable();
    });
    connect(openModsDir, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Mods Folder (Mock)", m_working.installPath + "/mods");
    });

    rebuildModsTable();
    return page;
}

void InstanceVersionEditorDialog::rebuildModsTable() {
    if (!m_modsTable) return;
    const QString q = m_modSearch->text().trimmed();
    const int fIdx = m_modFilter->currentIndex();

    QVector<ModItem> list;
    for (const auto& m : m_working.mods) {
        if (!q.isEmpty() && !m.name.contains(q, Qt::CaseInsensitive) && !m.fileName.contains(q, Qt::CaseInsensitive))
            continue;
        if (fIdx == 1 && !m.enabled) continue;
        if (fIdx == 2 && m.enabled) continue;
        if (fIdx == 3 && m.compat != CompatState::UpdateAvailable) continue;
        if (fIdx == 4 && m.compat != CompatState::MissingDependency && m.compat != CompatState::PotentialIncompatibility) continue;
        if (fIdx == 5 && m.side != ModSide::Client) continue;
        if (fIdx == 6 && m.side != ModSide::Server) continue;
        if (fIdx == 7 && m.side != ModSide::Both) continue;
        list.push_back(m);
    }

    const int sIdx = m_modSort->currentIndex();
    std::sort(list.begin(), list.end(), [sIdx](const ModItem& a, const ModItem& b) {
        if (sIdx == 1) return static_cast<int>(a.compat) > static_cast<int>(b.compat);
        if (sIdx == 2) return static_cast<int>(a.side) < static_cast<int>(b.side);
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    m_modsTable->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto& m = list[i];
        m_modsTable->setItem(i, 0, new QTableWidgetItem(m.enabled ? "Enabled" : "Disabled"));
        auto* nameIt = new QTableWidgetItem(m.name);
        nameIt->setData(Qt::UserRole, m.id);
        m_modsTable->setItem(i, 1, nameIt);
        m_modsTable->setItem(i, 2, new QTableWidgetItem(
            m.compat == CompatState::UpdateAvailable ? QString("%1 → %2").arg(m.version, m.latestVersion) : m.version));
        m_modsTable->setItem(i, 3, new QTableWidgetItem(modSideName(m.side)));
        QString stateStr = compatStateText(m.compat);
        if (!m.missingDepName.isEmpty()) stateStr += " (" + m.missingDepName + ")";
        m_modsTable->setItem(i, 4, new QTableWidgetItem(stateStr));
        m_modsTable->setItem(i, 5, new QTableWidgetItem(m.source));
        m_modsTable->setItem(i, 6, new QTableWidgetItem(m.sizeText));
    }
    m_modsTable->resizeColumnsToContents();
}

QWidget* InstanceVersionEditorDialog::buildWorldsPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(10);

    // Explicit §16 note
    auto* info = new QFrame(page);
    info->setObjectName("BannerInfo");
    auto* il = new QHBoxLayout(info);
    auto* lbl = new QLabel(
        "<b>Optional World Management:</b> Worlds always remain accessible normally inside Minecraft's Singleplayer menu. "
        "You never need to select a world before pressing Play. hikoLauncher never silently deletes, overwrites, or migrates save data.",
        info);
    lbl->setWordWrap(true);
    il->addWidget(lbl);
    lay->addWidget(info);

    auto* bar = new QHBoxLayout();
    auto* importBtn = new QPushButton("Import World", page);
    auto* exportBtn = new QPushButton("Export World", page);
    auto* backupBtn = new QPushButton("Create Backup", page);
    backupBtn->setObjectName("PrimaryBtn");
    auto* restoreBtn = new QPushButton("Restore Backup", page);
    auto* dupBtn = new QPushButton("Duplicate", page);
    auto* renBtn = new QPushButton("Rename", page);
    auto* delBtn = new QPushButton("Delete", page);
    delBtn->setObjectName("DangerBtn");
    auto* openBtn = new QPushButton("Open Folder", page);
    auto* srvFromWorldBtn = new QPushButton("Create Local Server (Safe Copy)", page);
    srvFromWorldBtn->setObjectName("PinkBtn");

    bar->addWidget(importBtn);
    bar->addWidget(exportBtn);
    bar->addWidget(backupBtn);
    bar->addWidget(restoreBtn);
    bar->addWidget(dupBtn);
    bar->addWidget(renBtn);
    bar->addWidget(delBtn);
    bar->addWidget(openBtn);
    bar->addStretch();
    bar->addWidget(srvFromWorldBtn);
    lay->addLayout(bar);

    m_worldsTable = new QTableWidget(0, 6, page);
    m_worldsTable->setHorizontalHeaderLabels({"World Name", "MC Version", "Mode", "Last Modified", "Size", "Compatibility Info"});
    m_worldsTable->horizontalHeader()->setStretchLastSection(true);
    m_worldsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_worldsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    lay->addWidget(m_worldsTable, 1);

    connect(importBtn, &QPushButton::clicked, this, [this]() {
        const QString f = QFileDialog::getOpenFileName(this, "Import World Archive (Mock)", "", "World Archives (*.zip)");
        if (!f.isEmpty()) {
            const QString n = f.section('/', -1).chopped(4);
            m_working.worlds.push_back({"w-imp-" + n, n, n, m_working.mcVersion, "Just imported", "64.0 MB", "Survival", "Imported mock world", "0"});
            rebuildWorldsTable();
        }
    });
    connect(exportBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_worldsTable->currentRow();
        if (r >= 0 && r < m_working.worlds.size())
            QMessageBox::information(this, "Export World (Mock)", "Would safely package world '" + m_working.worlds[r].name + "' as a ZIP archive.");
    });
    connect(backupBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_worldsTable->currentRow();
        const QString wn = (r >= 0 && r < m_working.worlds.size()) ? m_working.worlds[r].name : m_working.name;
        CreateBackupDialog dlg(m_state, wn, this);
        if (dlg.exec() == QDialog::Accepted) m_state->addBackup(dlg.createdBackup());
    });
    connect(restoreBtn, &QPushButton::clicked, this, [this]() {
        if (!m_state->backups().isEmpty()) {
            BackupRestoreDialog dlg(m_state->backups().first(), this);
            dlg.exec();
        }
    });
    connect(dupBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_worldsTable->currentRow();
        if (r >= 0 && r < m_working.worlds.size()) {
            auto copy = m_working.worlds[r];
            copy.id += "-copy";
            copy.name += " (Copy)";
            m_working.worlds.push_back(copy);
            rebuildWorldsTable();
        }
    });
    connect(renBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_worldsTable->currentRow();
        if (r >= 0 && r < m_working.worlds.size()) {
            bool ok = false;
            const QString n = QInputDialog::getText(this, "Rename World", "New world display name:", QLineEdit::Normal, m_working.worlds[r].name, &ok);
            if (ok && !n.trimmed().isEmpty()) { m_working.worlds[r].name = n.trimmed(); rebuildWorldsTable(); }
        }
    });
    connect(delBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_worldsTable->currentRow();
        if (r >= 0 && r < m_working.worlds.size()) {
            if (QMessageBox::warning(this, "Confirm World Deletion (Mock)",
                                     QString("Delete mock world '%1' from this prototype list?\n(Your real Minecraft saves are never touched.)").arg(m_working.worlds[r].name),
                                     QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
                m_working.worlds.removeAt(r);
                rebuildWorldsTable();
            }
        }
    });
    connect(openBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "World Folder (Mock)", m_working.installPath + "/saves/");
    });
    connect(srvFromWorldBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_worldsTable->currentRow();
        const QString wn = (r >= 0 && r < m_working.worlds.size()) ? m_working.worlds[r].name : "";
        CreateServerWizard wiz(m_state, 3, wn, this);
        wiz.exec();
    });

    rebuildWorldsTable();
    return page;
}

void InstanceVersionEditorDialog::rebuildWorldsTable() {
    if (!m_worldsTable) return;
    m_worldsTable->setRowCount(m_working.worlds.size());
    for (int i = 0; i < m_working.worlds.size(); ++i) {
        const auto& w = m_working.worlds[i];
        m_worldsTable->setItem(i, 0, new QTableWidgetItem(w.name));
        m_worldsTable->setItem(i, 1, new QTableWidgetItem(w.mcVersion));
        m_worldsTable->setItem(i, 2, new QTableWidgetItem(w.gameMode));
        m_worldsTable->setItem(i, 3, new QTableWidgetItem(w.lastModified));
        m_worldsTable->setItem(i, 4, new QTableWidgetItem(w.sizeText));
        m_worldsTable->setItem(i, 5, new QTableWidgetItem(w.compatibilityNote));
    }
    m_worldsTable->resizeColumnsToContents();
}

QWidget* InstanceVersionEditorDialog::buildPacksPage(const QString& title,
                                                     const QString& note,
                                                     QVector<PackItem>* listPtr,
                                                     QTableWidget** tableOut) {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    lay->setSpacing(8);

    auto* hdr = new QHBoxLayout();
    auto* lbl = new QLabel(note, page);
    lbl->setObjectName("SecondaryText");
    auto* addBtn = new QPushButton("+ Add Local Archive", page);
    auto* toggleBtn = new QPushButton("Enable / Disable", page);
    auto* openBtn = new QPushButton("Open Folder", page);
    hdr->addWidget(lbl, 1);
    hdr->addWidget(addBtn);
    hdr->addWidget(toggleBtn);
    hdr->addWidget(openBtn);
    lay->addLayout(hdr);

    auto* table = new QTableWidget(0, 5, page);
    table->setHorizontalHeaderLabels({"Status", "Name", "Version", "Author", "Compatibility / Size"});
    table->horizontalHeader()->setStretchLastSection(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    lay->addWidget(table, 1);
    *tableOut = table;

    connect(addBtn, &QPushButton::clicked, this, [this, title, listPtr, table]() {
        const QString f = QFileDialog::getOpenFileName(this, "Add " + title + " (Mock)", "", "Archives (*.zip)");
        if (!f.isEmpty()) {
            listPtr->push_back({"p-local", f.section('/', -1), "Local", "Local", "Local", title, "Local", true, CompatState::Compatible, "1.2 MB", "Local archive"});
            rebuildPackTable(table, *listPtr);
        }
    });
    connect(toggleBtn, &QPushButton::clicked, this, [this, listPtr, table]() {
        const int r = table->currentRow();
        if (r >= 0 && r < listPtr->size()) {
            (*listPtr)[r].enabled = !(*listPtr)[r].enabled;
            rebuildPackTable(table, *listPtr);
        }
    });
    connect(openBtn, &QPushButton::clicked, this, [this, title]() {
        QMessageBox::information(this, title + " Folder (Mock)", m_working.installPath + "/" + title.toLower().replace(' ', '_'));
    });

    rebuildPackTable(table, *listPtr);
    return page;
}

void InstanceVersionEditorDialog::rebuildPackTable(QTableWidget* table, const QVector<PackItem>& packs) {
    if (!table) return;
    table->setRowCount(packs.size());
    for (int i = 0; i < packs.size(); ++i) {
        const auto& p = packs[i];
        table->setItem(i, 0, new QTableWidgetItem(p.enabled ? "Enabled" : "Disabled"));
        table->setItem(i, 1, new QTableWidgetItem(p.name));
        table->setItem(i, 2, new QTableWidgetItem(p.version));
        table->setItem(i, 3, new QTableWidgetItem(p.author));
        table->setItem(i, 4, new QTableWidgetItem(p.compatNote + " • " + p.sizeText));
    }
    table->resizeColumnsToContents();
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
    auto* f = new QFormLayout(page);
    f->setSpacing(10);

    m_useGlobalJava = new QCheckBox("Use global default Java runtime", page);
    m_useGlobalJava->setChecked(m_working.useGlobalJava);
    m_javaCombo = new QComboBox(page);
    for (const auto& j : m_state->javaRuntimes()) m_javaCombo->addItem(j.version + " — " + j.path, j.path);
    m_javaCombo->setEnabled(!m_working.useGlobalJava);
    connect(m_useGlobalJava, &QCheckBox::toggled, this, [this](bool on) { m_javaCombo->setEnabled(!on); });

    m_useGlobalMem = new QCheckBox("Use global memory allocation settings", page);
    m_useGlobalMem->setChecked(m_working.useGlobalMemory);
    m_minRamSpin = new QSpinBox(page); m_minRamSpin->setRange(512, 16384); m_minRamSpin->setSingleStep(512); m_minRamSpin->setValue(m_working.minRamMb); m_minRamSpin->setSuffix(" MB"); m_minRamSpin->setEnabled(!m_working.useGlobalMemory);
    m_maxRamSpin = new QSpinBox(page); m_maxRamSpin->setRange(1024, 16384); m_maxRamSpin->setSingleStep(512); m_maxRamSpin->setValue(m_working.maxRamMb); m_maxRamSpin->setSuffix(" MB"); m_maxRamSpin->setEnabled(!m_working.useGlobalMemory);
    connect(m_useGlobalMem, &QCheckBox::toggled, this, [this](bool on) {
        m_minRamSpin->setEnabled(!on);
        m_maxRamSpin->setEnabled(!on);
    });

    m_gameModeChk = new QCheckBox(
        QString("Run with Feral GameMode (%1)").arg(m_state->systemInfo().hasGameMode ? "gamemoderun detected" : "not installed"), page);
    m_gameModeChk->setChecked(m_working.enableGameMode);
    m_mangoHudChk = new QCheckBox(
        QString("Enable MangoHud overlay (%1)").arg(m_state->systemInfo().hasMangoHud ? "mangohud detected" : "not installed"), page);
    m_mangoHudChk->setChecked(m_working.enableMangoHud);

    f->addRow(m_useGlobalJava);
    f->addRow("Per-Instance Java:", m_javaCombo);
    f->addRow(m_useGlobalMem);
    f->addRow("Minimum RAM:", m_minRamSpin);
    f->addRow("Maximum RAM:", m_maxRamSpin);
    f->addRow("System Memory:", new QLabel(QString("%1 MB total / %2 MB available (Recommended max: 4096–6144 MB)")
                                               .arg(m_state->systemInfo().totalRamMb).arg(m_state->systemInfo().availableRamMb), page));
    f->addRow("Linux Integrations:", m_gameModeChk);
    f->addRow("", m_mangoHudChk);
    return page;
}

QWidget* InstanceVersionEditorDialog::buildLaunchSettingsPage() {
    auto* page = new QWidget(this);
    auto* f = new QFormLayout(page);
    f->setSpacing(10);

    m_jvmArgsEdit = new QLineEdit(m_working.customJvmArgs, page);
    m_jvmArgsEdit->setPlaceholderText("Leave empty to inherit global JVM arguments...");

    auto* resRow = new QHBoxLayout();
    m_winWEdit = new QLineEdit(m_working.windowWidth, page);
    m_winHEdit = new QLineEdit(m_working.windowHeight, page);
    resRow->addWidget(m_winWEdit);
    resRow->addWidget(new QLabel("×", page));
    resRow->addWidget(m_winHEdit);

    m_startMaxChk = new QCheckBox("Start Minecraft window maximized", page);
    m_startMaxChk->setChecked(m_working.startMaximized);

    m_accountOverrideCombo = new QComboBox(page);
    m_accountOverrideCombo->addItem("Use Global Active Account", "");
    for (const auto& a : m_state->accounts()) {
        m_accountOverrideCombo->addItem(QString("%1 (%2)").arg(a.username, a.type == AccountType::Local ? "Local" : "Microsoft Mock"), a.id);
    }
    const int idx = m_accountOverrideCombo->findData(m_working.accountOverrideId);
    if (idx >= 0) m_accountOverrideCombo->setCurrentIndex(idx);

    f->addRow("Custom JVM Arguments:", m_jvmArgsEdit);
    f->addRow("Game Window Size:", resRow);
    f->addRow("", m_startMaxChk);
    f->addRow("Account Override (§25):", m_accountOverrideCombo);
    return page;
}

QWidget* InstanceVersionEditorDialog::buildBackupsPage() {
    auto* page = new QWidget(this);
    auto* lay = new QVBoxLayout(page);
    auto* btn = new QPushButton("+ Create Backup of This Configuration (Mock)", page);
    btn->setObjectName("PrimaryBtn");
    lay->addWidget(btn, 0, Qt::AlignLeft);

    auto* list = new QListWidget(page);
    for (const auto& b : m_state->backups()) {
        if (b.targetName.contains(m_working.name, Qt::CaseInsensitive) || b.targetType == "Instance") {
            list->addItem(QString("%1  •  %2  •  %3").arg(b.name, b.createdAt, b.sizeText));
        }
    }
    lay->addWidget(list, 1);

    connect(btn, &QPushButton::clicked, this, [this, list]() {
        CreateBackupDialog dlg(m_state, m_working.name, this);
        if (dlg.exec() == QDialog::Accepted) {
            const auto b = dlg.createdBackup();
            m_state->addBackup(b);
            list->addItem(QString("%1  •  %2  •  %3").arg(b.name, b.createdAt, b.sizeText));
        }
    });
    return page;
}

QWidget* InstanceVersionEditorDialog::buildLogsPage() {
    m_logsWidget = new LogViewerWidget("Minecraft", m_working.installPath + "/logs/latest.log", this);
    m_logsWidget->setEntries(m_state->logs());
    return m_logsWidget;
}

void InstanceVersionEditorDialog::commitTargetChanges() {
    if (m_nameEdit && !m_nameEdit->text().trimmed().isEmpty()) {
        m_working.name = m_nameEdit->text().trimmed();
    }
    if (m_iconCombo) m_working.iconKey = m_iconCombo->currentText();
    if (m_iconPathEdit) m_working.customIconPath = m_iconPathEdit->text().trimmed();
    if (m_coverCombo) m_working.coverKey = m_coverCombo->currentData().toString();
    if (m_coverPathEdit) m_working.coverImagePath = m_coverPathEdit->text().trimmed();
    if (m_mcVerCombo && !m_mcVerCombo->currentText().trimmed().isEmpty()) {
        m_working.mcVersion = m_mcVerCombo->currentText().trimmed();
    }
    if (m_loaderCombo) m_working.loader = static_cast<LoaderType>(m_loaderCombo->currentIndex());
    if (m_loaderVerEdit) m_working.loaderVersion = m_loaderVerEdit->text().trimmed();

    m_working.useGlobalJava = m_useGlobalJava->isChecked();
    m_working.javaPath = m_javaCombo->currentData().toString();
    m_working.useGlobalMemory = m_useGlobalMem->isChecked();
    m_working.minRamMb = m_minRamSpin->value();
    m_working.maxRamMb = m_maxRamSpin->value();
    m_working.enableGameMode = m_gameModeChk->isChecked();
    m_working.enableMangoHud = m_mangoHudChk->isChecked();
    m_working.customJvmArgs = m_jvmArgsEdit->text().trimmed();
    m_working.windowWidth = m_winWEdit->text().trimmed();
    m_working.windowHeight = m_winHEdit->text().trimmed();
    m_working.startMaximized = m_startMaxChk->isChecked();
    m_working.accountOverrideId = m_accountOverrideCombo->currentData().toString();
    m_state->updateTarget(m_working);
}

} // namespace hiko
