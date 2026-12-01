#include "ContentBrowserPage.h"
#include "../core/DirectoryOpener.h"
#include "../dialogs/ContentDetailDialog.h"
#include "../dialogs/CopyContentDialog.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/DependencyDialog.h"
#include "../dialogs/SecondaryManagerDialogs.h"
#include "../dialogs/TemplateEditorDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QScrollArea>
#include <QSplitter>
#include <QUrl>
#include <QWidgetAction>
#include <algorithm>

namespace hiko {

namespace {

QString compatBadgeShortText(LocalCompatStatus st) {
    switch (st) {
        case LocalCompatStatus::Compatible: return "Compatible";
        case LocalCompatStatus::Incompatible: return "Incompatible";
        case LocalCompatStatus::MissingDependency: return "Missing Dep";
        case LocalCompatStatus::DisabledDependency: return "Disabled Dep";
        case LocalCompatStatus::DuplicateModId: return "Duplicate ID";
        case LocalCompatStatus::UnknownCompatibility: return "Unknown";
    }
    return "Unknown";
}

QString compatSubColor(LocalCompatStatus st) {
    switch (st) {
        case LocalCompatStatus::Compatible: return "#72D6A0";
        case LocalCompatStatus::Incompatible:
        case LocalCompatStatus::DuplicateModId: return "#E57373";
        case LocalCompatStatus::MissingDependency:
        case LocalCompatStatus::DisabledDependency: return "#E6B86A";
        case LocalCompatStatus::UnknownCompatibility: return {};
    }
    return {};
}

} // namespace

ContentBrowserPage::ContentBrowserPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state), m_targetProfileId(state->browseTargetProfileId()) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(10);

    // ================= 1. Top Control Panel (Destination Profile + Presets) =================
    auto* topBar = new QFrame(this);
    topBar->setObjectName("Card");
    auto* topLay = new QHBoxLayout(topBar);
    topLay->setContentsMargins(12, 8, 12, 8);
    topLay->setSpacing(8);

    auto* dstLbl = new QLabel("Target Profile:", topBar);
    dstLbl->setStyleSheet("font-weight: 600;");
    m_profileCombo = new QComboBox(topBar);
    m_profileCombo->setMinimumWidth(210);
    m_profileCombo->setMaximumWidth(280);

    m_profileCompatBadge = new Badge("No Target", BadgeTone::Neutral, topBar);

    auto* newProfBtn = new QPushButton("+ New Profile", topBar);
    newProfBtn->setObjectName("PrimaryBtn");
    newProfBtn->setToolTip("Create a new Minecraft profile directly from Browse");

    auto* sep = new QFrame(topBar);
    sep->setFrameShape(QFrame::VLine);
    sep->setFixedHeight(22);

    auto* preLbl = new QLabel("Preset:", topBar);
    preLbl->setStyleSheet("font-weight: 600;");
    m_presetCombo = new QComboBox(topBar);
    m_presetCombo->setMinimumWidth(165);
    m_presetCombo->setMaximumWidth(230);

    m_applyPresetBtn = new QPushButton("Apply", topBar);
    m_applyPresetBtn->setObjectName("PinkBtn");
    m_applyPresetBtn->setToolTip("Preview preset (automatic online preset downloads planned for a future milestone)");

    auto* presetMenuBtn = new QPushButton("Presets ▾", topBar);
    presetMenuBtn->setToolTip("Create, edit, rename, duplicate, or delete presets");

    topLay->addWidget(dstLbl);
    topLay->addWidget(m_profileCombo);
    topLay->addWidget(m_profileCompatBadge);
    topLay->addWidget(newProfBtn);
    topLay->addStretch();
    topLay->addWidget(sep);
    topLay->addWidget(preLbl);
    topLay->addWidget(m_presetCombo);
    topLay->addWidget(m_applyPresetBtn);
    topLay->addWidget(presetMenuBtn);
    root->addWidget(topBar);

    // ================= 2 & 3. Main Split: Available Browser (Left) + Real Installed Content (Right) =================
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(10);

    // -------- Left/Center Area: Categories + Search/Filters + Preview Catalog --------
    auto* browsePane = new QWidget(splitter);
    auto* browseLay = new QVBoxLayout(browsePane);
    browseLay->setContentsMargins(0, 0, 0, 0);
    browseLay->setSpacing(8);

    auto* catRow = new QHBoxLayout();
    catRow->setSpacing(6);
    m_catGroup = new QButtonGroup(this);
    m_catGroup->setExclusive(true);

    struct CatDef { ContentType type; QString label; };
    const QVector<CatDef> primaryCats = {
        {ContentType::Mod, "Mods"},
        {ContentType::ShaderPack, "Shaders"},
        {ContentType::ResourcePack, "Resource Packs"},
        {ContentType::Modpack, "Modpacks"}
    };
    for (int i = 0; i < primaryCats.size(); ++i) {
        auto* btn = new QPushButton(primaryCats[i].label, browsePane);
        btn->setObjectName("CategoryTab");
        btn->setCheckable(true);
        btn->setChecked(i == 0);
        btn->setCursor(Qt::PointingHandCursor);
        m_catGroup->addButton(btn, static_cast<int>(primaryCats[i].type));
        catRow->addWidget(btn);
    }

    m_moreCatBtn = new QPushButton("More ▾", browsePane);
    m_moreCatBtn->setObjectName("CategoryTab");
    m_moreCatBtn->setCheckable(true);
    m_moreCatBtn->setCursor(Qt::PointingHandCursor);
    catRow->addWidget(m_moreCatBtn);
    catRow->addStretch();

    m_statusLabel = new QLabel(browsePane);
    m_statusLabel->setObjectName("MutedText");
    catRow->addWidget(m_statusLabel);
    browseLay->addLayout(catRow);

    auto* searchRow = new QHBoxLayout();
    searchRow->setSpacing(6);
    m_search = new QLineEdit(browsePane);
    m_search->setPlaceholderText("Search preview catalog...");
    m_search->setClearButtonEnabled(true);

    m_sourceCombo = new QComboBox(browsePane);
    m_sourceCombo->addItems({"All Sources", "Modrinth", "CurseForge", "GitHub", "GitLab", "Hangar", "Local Folders"});

    m_sortCombo = new QComboBox(browsePane);
    m_sortCombo->addItems({"Relevance", "Name (A–Z)", "Multi-Source"});

    m_compatToggleBtn = new QPushButton("Compatible", browsePane);
    m_compatToggleBtn->setObjectName("FilterChip");
    m_compatToggleBtn->setCheckable(true);
    m_compatToggleBtn->setChecked(true);
    m_compatToggleBtn->setToolTip("Show only catalog entries matching target profile's MC version & loader");

    m_filtersBtn = new QPushButton("Filters ▾", browsePane);
    m_filtersBtn->setToolTip("Minecraft version, loader, and category filters");

    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_sourceCombo);
    searchRow->addWidget(m_sortCombo);
    searchRow->addWidget(m_compatToggleBtn);
    searchRow->addWidget(m_filtersBtn);
    browseLay->addLayout(searchRow);

    // Honest preview notice for the left available-content catalog
    auto* demoNotice = new QFrame(browsePane);
    demoNotice->setObjectName("BannerInfo");
    auto* dnLay = new QHBoxLayout(demoNotice);
    dnLay->setContentsMargins(10, 6, 10, 6);
    auto* dnLbl = new QLabel(
        "<b>Preview Catalog:</b> Online Modrinth &amp; CurseForge browsing and automatic downloads are planned for a future milestone. "
        "The <b>Installed Content</b> panel on the right manages your real local profile files.",
        demoNotice);
    dnLbl->setWordWrap(true);
    dnLay->addWidget(dnLbl);
    browseLay->addWidget(demoNotice);

    auto* scroll = new QScrollArea(browsePane);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(7);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    browseLay->addWidget(scroll, 1);

    splitter->addWidget(browsePane);

    // -------- Right Panel: Real Installed Content Manager --------
    auto* instPane = new QFrame(splitter);
    instPane->setObjectName("Card");
    instPane->setMinimumWidth(340);
    auto* instLay = new QVBoxLayout(instPane);
    instLay->setContentsMargins(12, 10, 12, 10);
    instLay->setSpacing(7);

    auto* instHdr = new QHBoxLayout();
    m_installedTitleLbl = new QLabel("Installed Mods (0)", instPane);
    m_installedTitleLbl->setObjectName("SectionTitle");
    m_instAddBtn = new QPushButton("+ Add", instPane);
    m_instAddBtn->setObjectName("MiniPrimaryBtn");
    m_instAddBtn->setToolTip("Add local files into this profile's real content folder");
    m_instRefreshBtn = new QPushButton("↻", instPane);
    m_instRefreshBtn->setObjectName("MiniBtn");
    m_instRefreshBtn->setFixedSize(28, 24);
    m_instRefreshBtn->setToolTip("Refresh local files from disk");
    m_instOpenDirBtn = new QPushButton("Folder", instPane);
    m_instOpenDirBtn->setObjectName("MiniBtn");
    m_instOpenDirBtn->setToolTip("Open this content folder in file manager");
    instHdr->addWidget(m_installedTitleLbl, 1);
    instHdr->addWidget(m_instAddBtn);
    instHdr->addWidget(m_instRefreshBtn);
    instHdr->addWidget(m_instOpenDirBtn);
    instLay->addLayout(instHdr);

    // Independent installed content category switcher
    auto* instCatRow = new QHBoxLayout();
    instCatRow->setSpacing(4);
    m_instCatGroup = new QButtonGroup(this);
    m_instCatGroup->setExclusive(true);
    const QVector<CatDef> instCats = {
        {ContentType::Mod, "Mods"},
        {ContentType::ShaderPack, "Shaders"},
        {ContentType::ResourcePack, "Resources"}
    };
    for (int i = 0; i < instCats.size(); ++i) {
        auto* chip = new QPushButton(instCats[i].label, instPane);
        chip->setObjectName("FilterChip");
        chip->setCheckable(true);
        chip->setChecked(i == 0);
        chip->setCursor(Qt::PointingHandCursor);
        m_instCatGroup->addButton(chip, static_cast<int>(instCats[i].type));
        instCatRow->addWidget(chip);
    }
    m_instMoreBtn = new QPushButton("More ▾", instPane);
    m_instMoreBtn->setObjectName("FilterChip");
    m_instMoreBtn->setCheckable(true);
    m_instMoreBtn->setCursor(Qt::PointingHandCursor);
    instCatRow->addWidget(m_instMoreBtn);
    instCatRow->addStretch();
    instLay->addLayout(instCatRow);

    // World selector row (shown only when Installed category == Data Packs)
    m_instWorldRow = new QWidget(instPane);
    auto* wRowLay = new QHBoxLayout(m_instWorldRow);
    wRowLay->setContentsMargins(0, 0, 0, 0);
    wRowLay->setSpacing(6);
    auto* wLbl = new QLabel("World:", m_instWorldRow);
    wLbl->setStyleSheet("font-weight: 600;");
    m_instWorldCombo = new QComboBox(m_instWorldRow);
    wRowLay->addWidget(wLbl);
    wRowLay->addWidget(m_instWorldCombo, 1);
    m_instWorldRow->setVisible(false);
    instLay->addWidget(m_instWorldRow);

    // Search + Bulk actions row
    m_instSearch = new QLineEdit(instPane);
    m_instSearch->setPlaceholderText("Filter installed files (or drag & drop here)...");
    m_instSearch->setClearButtonEnabled(true);
    instLay->addWidget(m_instSearch);

    auto* bulkRow = new QHBoxLayout();
    bulkRow->setSpacing(5);
    auto* checkUpdBtn = new QPushButton("Check Updates", instPane);
    checkUpdBtn->setToolTip("Online update checks require live provider integration (planned)");
    m_updateAllBtn = new QPushButton("Update All", instPane);
    m_updateAllBtn->setEnabled(false);
    m_updateAllBtn->setToolTip("Online bulk updates require live provider integration (planned)");
    auto* bulkMenuBtn = new QPushButton("Bulk ▾", instPane);
    bulkRow->addWidget(checkUpdBtn);
    bulkRow->addWidget(m_updateAllBtn);
    bulkRow->addStretch();
    bulkRow->addWidget(bulkMenuBtn);
    instLay->addLayout(bulkRow);

    m_installedList = new QListWidget(instPane);
    m_installedList->setResizeMode(QListView::Adjust);
    m_installedList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_installedList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_installedList->setSpacing(2);
    m_installedList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_installedList->setAcceptDrops(true);
    m_installedList->viewport()->setAcceptDrops(true);
    m_installedList->installEventFilter(this);
    m_installedList->viewport()->installEventFilter(this);
    instLay->addWidget(m_installedList, 1);

    m_installedLockLbl = new QLabel(instPane);
    m_installedLockLbl->setObjectName("MutedText");
    m_installedLockLbl->setWordWrap(true);
    instLay->addWidget(m_installedLockLbl);

    splitter->addWidget(instPane);
    splitter->setStretchFactor(0, 60);
    splitter->setStretchFactor(1, 40);
    splitter->setSizes({610, 410});

    root->addWidget(splitter, 1);

    // ================= Signal Connections =================
    connect(m_profileCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx < 0) return;
        m_targetProfileId = m_profileCombo->itemData(idx).toString();
        m_state->setBrowseTargetProfileId(m_targetProfileId);
        m_filterMcVer = "Profile Default";
        m_filterLoader = "Profile Default";
        if (const auto* prof = targetProfile()) {
            static_cast<Badge*>(m_profileCompatBadge)->setBadge(
                QString("%1 • %2").arg(prof->mcVersion, loaderName(prof->loader)), BadgeTone::Green);
        } else {
            static_cast<Badge*>(m_profileCompatBadge)->setBadge("No Target", BadgeTone::Neutral);
        }
        rebuildAvailableList();
        rebuildInstalledWorldSelector();
        rebuildInstalledPanel();
    });

    connect(newProfBtn, &QPushButton::clicked, this, [this]() {
        CreateInstanceDialog dlg(m_state, "", false, this);
        if (dlg.exec() == QDialog::Accepted && !dlg.createdInstanceId().isEmpty()) {
            m_targetProfileId = dlg.createdInstanceId();
            m_state->setBrowseTargetProfileId(m_targetProfileId);
            rebuildProfileSelector();
            rebuildAvailableList();
            rebuildInstalledWorldSelector();
            rebuildInstalledPanel();
        }
    });

    connect(m_applyPresetBtn, &QPushButton::clicked, this, [this]() {
        const QString pid = m_presetCombo->currentData().toString();
        for (const auto& tpl : m_state->templates()) {
            if (tpl.id == pid) {
                ApplyTemplatePreviewDialog dlg(tpl, m_state, m_targetProfileId, this);
                if (dlg.exec() == QDialog::Accepted) {
                    QMessageBox::information(
                        this, "Preset Application (Planned)",
                        QString("Preset '%1' preview confirmed for %2.\nReal online content downloads and dependency resolution are planned for a future milestone.")
                            .arg(tpl.name, dlg.selectedTargetName()));
                }
                return;
            }
        }
    });

    connect(presetMenuBtn, &QPushButton::clicked, this, [this, presetMenuBtn]() {
        const QString pid = m_presetCombo->currentData().toString();
        const TemplateItem* curTpl = nullptr;
        for (const auto& t : m_state->templates()) if (t.id == pid) { curTpl = &t; break; }

        QMenu menu(this);
        menu.addAction("Create New Preset...", [this]() {
            TemplateEditorDialog dlg(nullptr, this);
            if (dlg.exec() == QDialog::Accepted) m_state->addTemplate(dlg.resultTemplate());
        });
        menu.addAction("Create Preset from Current Profile...", [this]() {
            const auto* prof = targetProfile();
            if (!prof) return;
            bool ok = false;
            const QString name = QInputDialog::getText(this, "Create Preset from Profile", "Preset name:",
                                                       QLineEdit::Normal, prof->name + " Preset", &ok);
            if (ok && !name.trimmed().isEmpty()) {
                m_state->createPresetFromProfile(prof->id, name);
            }
        });
        menu.addSeparator();
        if (curTpl) {
            TemplateItem copy = *curTpl;
            menu.addAction("Edit Selected Preset...", [this, copy]() {
                TemplateEditorDialog dlg(&copy, this);
                if (dlg.exec() == QDialog::Accepted) m_state->updateTemplate(dlg.resultTemplate());
            });
            menu.addAction("Rename Preset...", [this, copy]() mutable {
                bool ok = false;
                const QString n = QInputDialog::getText(this, "Rename Preset", "New preset name:",
                                                        QLineEdit::Normal, copy.name, &ok);
                if (ok && !n.trimmed().isEmpty()) { copy.name = n.trimmed(); m_state->updateTemplate(copy); }
            });
            menu.addAction("Duplicate Preset", [this, pid]() { m_state->duplicateTemplate(pid); });
            menu.addSeparator();
            const QString name = curTpl->name;
            menu.addAction("Delete Preset", [this, pid, name]() {
                if (QMessageBox::question(this, "Delete Preset", "Delete preset '" + name + "'?") == QMessageBox::Yes) {
                    m_state->removeTemplate(pid);
                }
            });
        }
        menu.exec(presetMenuBtn->mapToGlobal(QPoint(0, presetMenuBtn->height() + 2)));
    });

    // Left Browse categories
    connect(m_catGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_moreCatBtn->setChecked(false);
        m_moreCatBtn->setText("More ▾");
        setBrowseCategory(static_cast<ContentType>(id));
    });
    connect(m_moreCatBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        const QVector<QPair<ContentType, QString>> extras = {
            {ContentType::DataPack, "Data Packs"},
            {ContentType::WorldMap, "Worlds && Maps"},
            {ContentType::TexturePack, "Texture Packs"},
            {ContentType::ServerPlugin, "Server Plugins"}
        };
        for (const auto& ex : extras) {
            menu.addAction(ex.second, [this, ex]() {
                m_catGroup->setExclusive(false);
                for (auto* b : m_catGroup->buttons()) b->setChecked(false);
                m_catGroup->setExclusive(true);
                m_moreCatBtn->setChecked(true);
                m_moreCatBtn->setText(ex.second + " ▾");
                setBrowseCategory(ex.first);
            });
        }
        menu.exec(m_moreCatBtn->mapToGlobal(QPoint(0, m_moreCatBtn->height() + 2)));
    });

    connect(m_search, &QLineEdit::textChanged, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_sourceCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_compatToggleBtn, &QPushButton::toggled, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_filtersBtn, &QPushButton::clicked, this, &ContentBrowserPage::updateAdvancedFilterMenu);

    // Right Independent Installed Panel Categories
    connect(m_instCatGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_instMoreBtn->setChecked(false);
        m_instMoreBtn->setText("More ▾");
        setInstalledCategory(static_cast<ContentType>(id));
    });
    connect(m_instMoreBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        const QVector<QPair<ContentType, QString>> extras = {
            {ContentType::DataPack, "Data Packs"},
            {ContentType::WorldMap, "Worlds"},
            {ContentType::TexturePack, "Texture Packs"}
        };
        for (const auto& ex : extras) {
            menu.addAction(ex.second, [this, ex]() {
                m_instCatGroup->setExclusive(false);
                for (auto* b : m_instCatGroup->buttons()) b->setChecked(false);
                m_instCatGroup->setExclusive(true);
                m_instMoreBtn->setChecked(true);
                m_instMoreBtn->setText(ex.second + " ▾");
                setInstalledCategory(ex.first);
            });
        }
        menu.exec(m_instMoreBtn->mapToGlobal(QPoint(0, m_instMoreBtn->height() + 2)));
    });

    connect(m_instSearch, &QLineEdit::textChanged, this, &ContentBrowserPage::rebuildInstalledPanel);
    connect(m_instWorldCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildInstalledPanel);
    connect(m_instAddBtn, &QPushButton::clicked, this, &ContentBrowserPage::handleAddLocalContent);
    connect(m_instRefreshBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* prof = targetProfile()) {
            m_state->installedContentService().refreshProfileSync(prof->id, false);
        }
    });
    connect(m_instOpenDirBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        const QString wf = (m_installedCategory == ContentType::DataPack) ? m_instWorldCombo->currentData().toString() : QString();
        const QString dir = m_state->installedContentService().contentDirectoryPath(prof->id, installedLocalType(), wf);
        if (dir.isEmpty()) {
            QMessageBox::information(this, "No Target Folder",
                                     m_installedCategory == ContentType::DataPack
                                         ? "Create or import a world first to open its datapacks folder."
                                         : "Select a profile first.");
            return;
        }
        const auto res = DirectoryOpener::openDirectory(dir, true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
    });

    // Honest online update controls (pending provider integration)
    connect(checkUpdBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        QMessageBox::information(
            this, "Online Updates Pending Provider Integration",
            QString("Local %1 in '%2' (%3 • %4) are currently managed as local files.\n\n"
                    "Checking for online updates requires live Modrinth / CurseForge provider integration, "
                    "which is planned for a future milestone.")
                .arg(contentTypeName(m_installedCategory), prof->name, prof->mcVersion, loaderName(prof->loader)));
    });
    connect(m_updateAllBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(
            this, "Online Updates Pending Provider Integration",
            "Bulk online updates require live Modrinth / CurseForge provider integration in a future milestone.");
    });

    connect(bulkMenuBtn, &QPushButton::clicked, this, [this, bulkMenuBtn]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        QMenu menu(this);
        QStringList selRels;
        for (auto* it : m_installedList->selectedItems()) selRels << it->data(Qt::UserRole).toString();

        if (m_installedCategory == ContentType::Mod && !selRels.isEmpty()) {
            menu.addAction(QString("Enable Selected (%1)").arg(selRels.size()), [this, prof, selRels]() {
                QStringList errs;
                m_state->installedContentService().setModsEnabledBulk(prof->id, selRels, true, &errs);
                if (!errs.isEmpty()) QMessageBox::warning(this, "Enable Mods", errs.join("\n"));
            });
            menu.addAction(QString("Disable Selected (%1)").arg(selRels.size()), [this, prof, selRels]() {
                QStringList errs;
                m_state->installedContentService().setModsEnabledBulk(prof->id, selRels, false, &errs);
                if (!errs.isEmpty()) QMessageBox::warning(this, "Disable Mods", errs.join("\n"));
            });
            menu.addSeparator();
        }
        if (!selRels.isEmpty()) {
            menu.addAction(QString("Copy Selected to Another %1...")
                               .arg(m_installedCategory == ContentType::DataPack ? "World" : "Profile"),
                           this, &ContentBrowserPage::handleCopySelectedInstalled);
            menu.addAction(QString("Remove Selected (%1)...").arg(selRels.size()),
                           this, &ContentBrowserPage::handleRemoveSelectedInstalled);
            menu.addSeparator();
        }
        menu.addAction("Refresh Local Files", [this, prof]() {
            m_state->installedContentService().refreshProfileSync(prof->id, false);
        });
        menu.addAction("Open Content Folder", [this]() { m_instOpenDirBtn->click(); });
        menu.exec(bulkMenuBtn->mapToGlobal(QPoint(0, bulkMenuBtn->height() + 2)));
    });

    connect(m_installedList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (auto* it = m_installedList->itemAt(pos)) {
            showInstalledItemMenu(it->data(Qt::UserRole).toString(), m_installedList->viewport()->mapToGlobal(pos));
        }
    });

    connect(m_state, &AppState::targetsChanged, this, [this]() {
        m_targetProfileId = m_state->browseTargetProfileId();
        rebuildProfileSelector();
        rebuildAvailableList();
        rebuildInstalledWorldSelector();
        rebuildInstalledPanel();
    });
    connect(m_state, &AppState::browseTargetChanged, this, [this](const QString& pid) {
        m_targetProfileId = pid;
        rebuildProfileSelector();
        rebuildAvailableList();
        rebuildInstalledWorldSelector();
        rebuildInstalledPanel();
    });
    connect(m_state, &AppState::installedContentChanged, this, [this](const QString& pid) {
        if (pid == m_targetProfileId) {
            rebuildInstalledWorldSelector();
            rebuildInstalledPanel();
            rebuildAvailableList();
        }
    });
    connect(m_state, &AppState::templatesChanged, this, &ContentBrowserPage::rebuildPresetSelector);
    connect(m_state, &AppState::offlineModeChanged, this, &ContentBrowserPage::rebuildAvailableList);

    rebuildProfileSelector();
    rebuildPresetSelector();
    rebuildAvailableList();
    rebuildInstalledWorldSelector();
    rebuildInstalledPanel();
}

bool ContentBrowserPage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_installedList || watched == m_installedList->viewport()) {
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
                handleDroppedPaths(paths);
                drop->acceptProposedAction();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

LaunchTarget* ContentBrowserPage::targetProfile() const {
    if (auto* p = m_state->findTarget(m_targetProfileId)) return p;
    return m_state->browseTargetProfile();
}

LocalContentType ContentBrowserPage::installedLocalType() const {
    switch (m_installedCategory) {
        case ContentType::Mod: return LocalContentType::Mod;
        case ContentType::ResourcePack: return LocalContentType::ResourcePack;
        case ContentType::ShaderPack: return LocalContentType::ShaderPack;
        case ContentType::DataPack: return LocalContentType::DataPack;
        case ContentType::WorldMap: return LocalContentType::World;
        case ContentType::TexturePack: return LocalContentType::TexturePack;
        default: return LocalContentType::Mod;
    }
}

void ContentBrowserPage::setBrowseCategory(ContentType type) {
    m_browseCategory = type;
    m_search->setPlaceholderText(QString("Search %1 preview catalog...").arg(contentTypeName(type)));
    rebuildAvailableList();
}

void ContentBrowserPage::setInstalledCategory(ContentType type) {
    m_installedCategory = type;
    m_instWorldRow->setVisible(type == ContentType::DataPack);
    if (type == ContentType::DataPack) rebuildInstalledWorldSelector();
    rebuildInstalledPanel();
}

void ContentBrowserPage::rebuildProfileSelector() {
    m_profileCombo->blockSignals(true);
    m_profileCombo->clear();

    if (m_state->targets().isEmpty()) {
        m_profileCombo->addItem("No profiles yet — click + New Profile", "");
        m_targetProfileId.clear();
        static_cast<Badge*>(m_profileCompatBadge)->setBadge("No Target", BadgeTone::Neutral);
        m_profileCombo->blockSignals(false);
        return;
    }

    int matchIdx = 0;
    for (int i = 0; i < m_state->targets().size(); ++i) {
        const auto& t = m_state->targets()[i];
        m_profileCombo->addItem(
            QIcon(IconFactory::targetIcon(t, 20)),
            QString("%1  (%2 %3)").arg(t.name, t.mcVersion, loaderName(t.loader)),
            t.id);
        if (t.id == m_targetProfileId) matchIdx = i;
    }
    m_profileCombo->setCurrentIndex(matchIdx);
    m_targetProfileId = m_profileCombo->currentData().toString();
    m_state->setBrowseTargetProfileId(m_targetProfileId);
    if (const auto* prof = targetProfile()) {
        static_cast<Badge*>(m_profileCompatBadge)->setBadge(
            QString("%1 • %2").arg(prof->mcVersion, loaderName(prof->loader)), BadgeTone::Green);
    }
    m_profileCombo->blockSignals(false);
}

void ContentBrowserPage::rebuildPresetSelector() {
    const QString prev = m_presetCombo->currentData().toString();
    m_presetCombo->blockSignals(true);
    m_presetCombo->clear();
    int idx = 0;
    for (int i = 0; i < m_state->templates().size(); ++i) {
        const auto& tpl = m_state->templates()[i];
        m_presetCombo->addItem(tpl.name, tpl.id);
        if (tpl.id == prev) idx = i;
    }
    if (m_presetCombo->count() > 0) m_presetCombo->setCurrentIndex(idx);
    m_applyPresetBtn->setEnabled(m_presetCombo->count() > 0);
    m_presetCombo->blockSignals(false);
}

void ContentBrowserPage::updateAdvancedFilterMenu() {
    QMenu menu(this);
    auto* panel = new QWidget(&menu);
    auto* lay = new QVBoxLayout(panel);
    lay->setContentsMargins(10, 10, 10, 10);
    lay->setSpacing(8);

    auto* mcLbl = new QLabel("Minecraft Version:", panel);
    auto* mcCombo = new QComboBox(panel);
    mcCombo->addItems({"Profile Default", "Any Version", "1.21.4", "1.21.1", "1.20.4", "1.20.1", "b1.7.3"});
    mcCombo->setCurrentText(m_filterMcVer);

    auto* ldLbl = new QLabel("Loader:", panel);
    auto* ldCombo = new QComboBox(panel);
    ldCombo->addItems({"Profile Default", "Any Loader", "Fabric", "NeoForge", "Forge", "Vanilla"});
    ldCombo->setCurrentText(m_filterLoader);

    auto* catLbl = new QLabel("Tag / Category:", panel);
    auto* tagCombo = new QComboBox(panel);
    tagCombo->addItems({"All Categories", "Optimization", "Rendering", "Technology", "Shaders", "Vanilla-like", "Worldgen", "Utility", "Library"});
    tagCombo->setCurrentText(m_filterTag);

    auto* resetBtn = new QPushButton("Reset Filters", panel);

    lay->addWidget(mcLbl);
    lay->addWidget(mcCombo);
    lay->addWidget(ldLbl);
    lay->addWidget(ldCombo);
    lay->addWidget(catLbl);
    lay->addWidget(tagCombo);
    lay->addWidget(resetBtn);

    connect(mcCombo, &QComboBox::currentTextChanged, this, [this](const QString& v) { m_filterMcVer = v; rebuildAvailableList(); });
    connect(ldCombo, &QComboBox::currentTextChanged, this, [this](const QString& v) { m_filterLoader = v; rebuildAvailableList(); });
    connect(tagCombo, &QComboBox::currentTextChanged, this, [this](const QString& v) { m_filterTag = v; rebuildAvailableList(); });
    connect(resetBtn, &QPushButton::clicked, this, [this, mcCombo, ldCombo, tagCombo]() {
        m_filterMcVer = "Profile Default";
        m_filterLoader = "Profile Default";
        m_filterTag = "All Categories";
        mcCombo->setCurrentText(m_filterMcVer);
        ldCombo->setCurrentText(m_filterLoader);
        tagCombo->setCurrentText(m_filterTag);
        rebuildAvailableList();
    });

    auto* wa = new QWidgetAction(&menu);
    wa->setDefaultWidget(panel);
    menu.addAction(wa);
    menu.exec(m_filtersBtn->mapToGlobal(QPoint(0, m_filtersBtn->height() + 2)));
}

void ContentBrowserPage::rebuildAvailableList() {
    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete it;
    }

    const auto* prof = targetProfile();
    const QString q = m_search->text().trimmed();
    const QString src = m_sourceCombo->currentText();
    const bool compatOnly = m_compatToggleBtn->isChecked();
    const bool isModpackTab = (m_browseCategory == ContentType::Modpack);

    QVector<ContentProject> filtered;
    for (const auto& p : m_state->contentProjects()) {
        if (p.type != m_browseCategory) continue;
        if (src != "All Sources" && !p.sources.contains(src)) continue;
        if (m_filterTag != "All Categories" && !p.categories.contains(m_filterTag)) continue;

        if (m_filterMcVer != "Profile Default" && m_filterMcVer != "Any Version") {
            if (!p.supportedMcVersions.contains(m_filterMcVer)) continue;
        }
        if (m_filterLoader != "Profile Default" && m_filterLoader != "Any Loader") {
            if (!p.supportedLoaders.contains(m_filterLoader)) continue;
        }

        const bool compat = m_state->isProjectCompatibleWithProfile(prof, p);
        if (compatOnly && !isModpackTab && !compat) continue;

        if (!q.isEmpty()) {
            const QString hay = p.name + " " + p.author + " " + p.summary + " " + p.categories.join(" ");
            if (!hay.contains(q, Qt::CaseInsensitive)) continue;
        }
        filtered.push_back(p);
    }

    const int sortMode = m_sortCombo->currentIndex();
    if (sortMode == 1) {
        std::sort(filtered.begin(), filtered.end(), [](const ContentProject& a, const ContentProject& b) {
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });
    } else if (sortMode == 2) {
        std::sort(filtered.begin(), filtered.end(), [](const ContentProject& a, const ContentProject& b) {
            return a.sources.size() > b.sources.size();
        });
    }

    for (const auto& p : filtered) {
        const bool compat = m_state->isProjectCompatibleWithProfile(prof, p);
        QString installedVer;
        const bool installed = !isModpackTab && prof && m_state->isProjectInstalledInProfile(prof->id, p, &installedVer);

        auto* card = new QFrame(this);
        card->setObjectName("Card");
        auto* hl = new QHBoxLayout(card);
        hl->setContentsMargins(11, 9, 11, 9);
        hl->setSpacing(10);

        auto* icon = new QLabel(card);
        icon->setPixmap(IconFactory::projectPixmap(p.name, p.iconColor, p.type, 40));
        icon->setFixedSize(40, 40);
        hl->addWidget(icon, 0, Qt::AlignTop);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(3);

        auto* titleRow = new QHBoxLayout();
        titleRow->setSpacing(6);
        auto* nameBtn = new QPushButton(p.name, card);
        nameBtn->setObjectName("LinkTitleBtn");
        nameBtn->setCursor(Qt::PointingHandCursor);
        auto* authLbl = new QLabel("by " + p.author, card);
        authLbl->setObjectName("MutedText");
        titleRow->addWidget(nameBtn);
        titleRow->addWidget(authLbl);
        titleRow->addWidget(new Badge("Preview", BadgeTone::Neutral, card));

        const QString srcBadge = p.sources.size() > 1
                                     ? QString("%1 +%2").arg(p.primarySource).arg(p.sources.size() - 1)
                                     : p.primarySource;
        titleRow->addWidget(new Badge(srcBadge, BadgeTone::Info, card));
        titleRow->addStretch();
        mid->addLayout(titleRow);

        auto* descLbl = new QLabel(p.summary, card);
        descLbl->setObjectName("SecondaryText");
        descLbl->setWordWrap(true);
        mid->addWidget(descLbl);

        auto* metaRow = new QHBoxLayout();
        metaRow->setSpacing(6);
        if (isModpackTab) {
            metaRow->addWidget(new Badge("New Profile", BadgeTone::Pink, card));
        } else if (installed) {
            metaRow->addWidget(new Badge("Installed " + installedVer, BadgeTone::Green, card));
        } else {
            metaRow->addWidget(new Badge(compat ? "Compatible" : "Incompatible",
                                         compat ? BadgeTone::Green : BadgeTone::Warning, card));
        }
        auto* verLbl = new QLabel(QString("v%1  •  MC %2  •  %3")
                                      .arg(p.latestVersion, p.supportedMcVersions.join(", "), p.downloadsText), card);
        verLbl->setObjectName("MutedText");
        metaRow->addWidget(verLbl);
        metaRow->addStretch();
        mid->addLayout(metaRow);
        hl->addLayout(mid, 1);

        auto* actCol = new QVBoxLayout();
        actCol->setSpacing(5);
        QString btnText = isModpackTab ? "Install Pack" : (installed ? "Installed" : "Install");
        auto* instBtn = new QPushButton(btnText, card);
        instBtn->setObjectName(isModpackTab ? "PinkBtn" : (installed ? "" : "PrimaryBtn"));
        instBtn->setMinimumWidth(88);
        auto* detBtn = new QPushButton("Details", card);
        detBtn->setObjectName("GhostBtn");

        ContentProject projCopy = p;
        connect(nameBtn, &QPushButton::clicked, this, [this, projCopy]() { openProjectDetails(projCopy); });
        connect(detBtn, &QPushButton::clicked, this, [this, projCopy]() { openProjectDetails(projCopy); });
        connect(instBtn, &QPushButton::clicked, this, [this, projCopy]() { installProject(projCopy); });

        actCol->addWidget(instBtn);
        actCol->addWidget(detBtn);
        actCol->addStretch();
        hl->addLayout(actCol);

        m_cardsLay->addWidget(card);
    }

    if (filtered.isEmpty()) {
        auto* emptyBox = new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            "No Matching Preview Items",
            "Try clearing search terms or toggling off the Compatible filter.",
            "", this);
        emptyBox->setMinimumHeight(140);
        m_cardsLay->addWidget(emptyBox);
        m_cardsLay->addStretch();
    }

    m_statusLabel->setText(QString("%1 preview item%2").arg(filtered.size()).arg(filtered.size() == 1 ? "" : "s"));
}

void ContentBrowserPage::installProject(const ContentProject& proj) {
    const auto* prof = targetProfile();
    DependencyDialog dlg(proj, prof, this);
    if (dlg.exec() == QDialog::Accepted) {
        QMessageBox::information(
            this, "Online Provider Downloads Planned",
            QString("Online downloads for '%1' require Modrinth / CurseForge provider integration in a future milestone.\n\n"
                    "You can add local files right now using '+ Add' or drag-and-drop in the Installed Content panel.")
                .arg(proj.name));
    }
}

void ContentBrowserPage::openProjectDetails(const ContentProject& proj) {
    ContentDetailDialog dlg(proj, m_state, m_targetProfileId, this);
    dlg.exec();
}

void ContentBrowserPage::rebuildInstalledWorldSelector() {
    const QString prevFolder = m_instWorldCombo->currentData().toString();
    m_instWorldCombo->blockSignals(true);
    m_instWorldCombo->clear();

    const auto* prof = targetProfile();
    if (prof) {
        const auto snap = m_state->installedContentService().snapshot(prof->id);
        int matchIdx = 0;
        for (int i = 0; i < snap.worlds.size(); ++i) {
            const auto& w = snap.worlds[i];
            m_instWorldCombo->addItem(
                QString("%1  (%2 data pack%3)").arg(w.displayName).arg(w.dataPacks.size()).arg(w.dataPacks.size() == 1 ? "" : "s"),
                w.folderName);
            if (w.folderName == prevFolder) matchIdx = i;
        }
        if (m_instWorldCombo->count() > 0) {
            m_instWorldCombo->setCurrentIndex(matchIdx);
        } else {
            m_instWorldCombo->addItem("No worlds in this profile", "");
        }
    } else {
        m_instWorldCombo->addItem("No profile selected", "");
    }
    m_instWorldCombo->blockSignals(false);
}

void ContentBrowserPage::rebuildInstalledPanel() {
    m_installedList->clear();
    const auto* prof = targetProfile();
    if (!prof) {
        m_installedTitleLbl->setText(QString("Installed %1 (0)").arg(contentTypeName(m_installedCategory)));
        m_installedLockLbl->setText("Create or select a target profile above to manage its real local content.");
        return;
    }

    auto& svc = m_state->installedContentService();
    if (!svc.hasSnapshot(prof->id)) {
        svc.refreshProfileAsync(prof->id);
    }
    const auto snap = svc.snapshot(prof->id);
    const QString filterQ = m_instSearch->text().trimmed();
    int totalCount = 0;
    int enabledCount = 0;

    auto addContentRow = [&](const InstalledContentItem& itemData) {
        if (!filterQ.isEmpty()) {
            const QString hay = itemData.displayName + " " + itemData.fileName + " " +
                                itemData.modId + " " + itemData.version + " " + itemData.compatSummary;
            if (!hay.contains(filterQ, Qt::CaseInsensitive)) return;
        }

        auto* item = new QListWidgetItem(m_installedList);
        item->setData(Qt::UserRole, itemData.relativePath);
        item->setToolTip(QString("%1\nFile: %2\n%3")
                             .arg(itemData.displayName, itemData.fileName, itemData.compatSummary));

        auto* row = new QWidget(m_installedList);
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(6, 5, 6, 5);
        rl->setSpacing(7);

        auto* ic = new QLabel(row);
        ic->setPixmap(IconFactory::installedContentPixmap(itemData, 28));
        ic->setFixedSize(28, 28);
        rl->addWidget(ic);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(1);
        const QString titleStr = itemData.enabled ? itemData.displayName : (itemData.displayName + " (Disabled)");
        auto* nLbl = new QLabel(titleStr, row);
        nLbl->setStyleSheet(itemData.enabled ? "font-weight: 600;" : "color: #777F88;");

        QStringList subParts;
        if (!itemData.version.isEmpty()) subParts << itemData.version;
        else subParts << itemData.fileName;
        if (itemData.type == LocalContentType::Mod) {
            subParts << compatBadgeShortText(itemData.compatStatus);
        } else {
            subParts << itemData.sizeText;
        }
        auto* sLbl = new QLabel(subParts.join(" • "), row);
        sLbl->setObjectName("MutedText");
        const QString col = compatSubColor(itemData.compatStatus);
        if (!col.isEmpty() && itemData.type == LocalContentType::Mod) {
            sLbl->setStyleSheet(QString("color: %1; font-size: 11px;").arg(col));
        }
        mid->addWidget(nLbl);
        mid->addWidget(sLbl);
        rl->addLayout(mid, 1);

        if (itemData.supportsEnableToggle) {
            auto* togBtn = new QPushButton(itemData.enabled ? "On" : "Off", row);
            togBtn->setObjectName(itemData.enabled ? "MiniPrimaryBtn" : "MiniBtn");
            togBtn->setFixedSize(38, 24);
            togBtn->setToolTip(itemData.enabled
                ? "Disable mod (renames to .jar.disabled)"
                : "Enable mod (restores .jar filename)");
            const QString profId = prof->id;
            const QString relPath = itemData.relativePath;
            const bool nextEnabled = !itemData.enabled;
            connect(togBtn, &QPushButton::clicked, this, [this, profId, relPath, nextEnabled]() {
                QString err;
                if (!m_state->installedContentService().setModEnabled(profId, relPath, nextEnabled, nullptr, &err)) {
                    QMessageBox::warning(this, "Unable to Toggle Mod", err);
                }
            });
            rl->addWidget(togBtn);
        }

        auto* menuBtn = new QPushButton("⋯", row);
        menuBtn->setObjectName("MiniBtn");
        menuBtn->setFixedSize(28, 24);
        const QString relPath = itemData.relativePath;
        connect(menuBtn, &QPushButton::clicked, this, [this, relPath, menuBtn]() {
            showInstalledItemMenu(relPath, menuBtn->mapToGlobal(QPoint(0, menuBtn->height() + 2)));
        });
        rl->addWidget(menuBtn);

        item->setSizeHint(QSize(0, 48));
        m_installedList->addItem(item);
        m_installedList->setItemWidget(item, row);
        ++totalCount;
        if (itemData.enabled) ++enabledCount;
    };

    if (m_installedCategory == ContentType::Mod) {
        for (const auto& m : snap.mods) addContentRow(m);
    } else if (m_installedCategory == ContentType::ShaderPack) {
        for (const auto& s : snap.shaderPacks) addContentRow(s);
    } else if (m_installedCategory == ContentType::ResourcePack) {
        for (const auto& r : snap.resourcePacks) addContentRow(r);
    } else if (m_installedCategory == ContentType::TexturePack) {
        for (const auto& t : snap.texturePacks) addContentRow(t);
    } else if (m_installedCategory == ContentType::DataPack) {
        const QString wf = m_instWorldCombo->currentData().toString();
        if (const auto* w = snap.findWorld(wf)) {
            for (const auto& dp : w->dataPacks) addContentRow(dp);
        }
    } else if (m_installedCategory == ContentType::WorldMap) {
        for (const auto& w : snap.worlds) {
            if (!filterQ.isEmpty() &&
                !w.displayName.contains(filterQ, Qt::CaseInsensitive) &&
                !w.folderName.contains(filterQ, Qt::CaseInsensitive)) {
                continue;
            }
            auto* item = new QListWidgetItem(m_installedList);
            item->setData(Qt::UserRole, w.relativePath);
            item->setToolTip(QString("World: %1\nFolder: %2\n%3").arg(w.displayName, w.folderName, w.compatibilityNote));

            auto* row = new QWidget(m_installedList);
            auto* rl = new QHBoxLayout(row);
            rl->setContentsMargins(6, 5, 6, 5);
            rl->setSpacing(7);

            auto* ic = new QLabel(row);
            ic->setPixmap(IconFactory::worldIconPixmap(w, 28));
            ic->setFixedSize(28, 28);
            rl->addWidget(ic);

            auto* mid = new QVBoxLayout();
            mid->setSpacing(1);
            auto* nLbl = new QLabel(w.displayName, row);
            nLbl->setStyleSheet("font-weight: 600;");
            auto* sLbl = new QLabel(QString("%1 • %2 • %3").arg(w.mcVersionName.isEmpty() ? "Unknown MC" : w.mcVersionName, w.gameMode, w.sizeText), row);
            sLbl->setObjectName("MutedText");
            if (w.versionMismatchWarning) sLbl->setStyleSheet("color: #E6B86A; font-size: 11px;");
            mid->addWidget(nLbl);
            mid->addWidget(sLbl);
            rl->addLayout(mid, 1);

            auto* menuBtn = new QPushButton("⋯", row);
            menuBtn->setObjectName("MiniBtn");
            menuBtn->setFixedSize(28, 24);
            const QString relPath = w.relativePath;
            connect(menuBtn, &QPushButton::clicked, this, [this, relPath, menuBtn]() {
                showInstalledItemMenu(relPath, menuBtn->mapToGlobal(QPoint(0, menuBtn->height() + 2)));
            });
            rl->addWidget(menuBtn);

            item->setSizeHint(QSize(0, 48));
            m_installedList->addItem(item);
            m_installedList->setItemWidget(item, row);
            ++totalCount;
        }
    }

    if (m_installedCategory == ContentType::Mod && snap.mods.size() > 0 && enabledCount != snap.mods.size()) {
        m_installedTitleLbl->setText(QString("Installed Mods (%1/%2)").arg(enabledCount).arg(totalCount));
    } else {
        m_installedTitleLbl->setText(QString("Installed %1 (%2)").arg(contentTypeName(m_installedCategory)).arg(totalCount));
    }

    QString foot = QString("Target: %1 (%2 • %3)").arg(prof->name, prof->mcVersion, loaderName(prof->loader));
    if (m_installedCategory == ContentType::ResourcePack) {
        foot += " — Installed packs must be activated inside Minecraft's Resource Packs menu.";
    } else if (m_installedCategory == ContentType::ShaderPack) {
        foot += " — Shaders require Iris/Oculus and in-game selection.";
    } else if (m_installedCategory == ContentType::DataPack) {
        foot += " — Scoped to selected world's datapacks/ folder; level.dat is never rewritten.";
    } else if (m_installedCategory == ContentType::Mod) {
        foot += " — Drag & drop .jar files here or use + Add.";
    }
    m_installedLockLbl->setText(foot);
}

void ContentBrowserPage::handleAddLocalContent() {
    const auto* prof = targetProfile();
    if (!prof) return;

    if (m_installedCategory == ContentType::WorldMap) {
        QMenu menu(this);
        menu.addAction("Import World from ZIP Archive...", [this, prof]() {
            const QString zip = QFileDialog::getOpenFileName(this, "Import World ZIP", "", "ZIP Archives (*.zip)");
            if (zip.isEmpty()) return;
            QString folder, err;
            if (!m_state->installedContentService().importWorldFromZip(prof->id, zip, &folder, &err)) {
                QMessageBox::warning(this, "Import World Failed", err);
            }
        });
        menu.addAction("Import World from Folder...", [this, prof]() {
            const QString dir = QFileDialog::getExistingDirectory(this, "Select World Folder");
            if (dir.isEmpty()) return;
            QString folder, err;
            if (!m_state->installedContentService().importWorldFromFolder(prof->id, dir, &folder, &err)) {
                QMessageBox::warning(this, "Import World Failed", err);
            }
        });
        menu.exec(m_instAddBtn->mapToGlobal(QPoint(0, m_instAddBtn->height() + 2)));
        return;
    }

    QStringList files;
    if (m_installedCategory == ContentType::Mod) {
        files = QFileDialog::getOpenFileNames(this, "Add Local Mod JAR(s)", "", "Java Archives (*.jar)");
    } else {
        files = QFileDialog::getOpenFileNames(this, "Add Local Pack Archive(s)", "", "ZIP Archives (*.zip)");
    }
    if (!files.isEmpty()) handleDroppedPaths(files);
}

void ContentBrowserPage::handleDroppedPaths(const QStringList& localPaths) {
    const auto* prof = targetProfile();
    if (!prof || localPaths.isEmpty()) return;

    auto& svc = m_state->installedContentService();
    if (m_installedCategory == ContentType::WorldMap) {
        for (const QString& p : localPaths) {
            QString folder, err;
            const QFileInfo fi(p);
            const bool ok = fi.isDir()
                ? svc.importWorldFromFolder(prof->id, p, &folder, &err)
                : svc.importWorldFromZip(prof->id, p, &folder, &err);
            if (!ok) QMessageBox::warning(this, "Import World Failed", err);
        }
        return;
    }

    QStringList conflicts;
    QString err;
    if (m_installedCategory == ContentType::DataPack) {
        const QString wf = m_instWorldCombo->currentData().toString();
        if (wf.isEmpty()) {
            QMessageBox::information(this, "Select a World", "Create or select a world before adding data packs.");
            return;
        }
        svc.importDataPacks(prof->id, wf, localPaths, false, &conflicts, &err);
        if (!conflicts.isEmpty()) {
            const auto ans = QMessageBox::question(
                this, "Replace Existing Data Packs?",
                QString("%1 file(s) already exist in '%2/datapacks/':\n%3\n\nReplace them?")
                    .arg(conflicts.size()).arg(wf, conflicts.join(", ")));
            if (ans == QMessageBox::Yes) {
                svc.importDataPacks(prof->id, wf, localPaths, true, nullptr, &err);
            }
        }
        if (!err.isEmpty()) QMessageBox::warning(this, "Add Data Packs", err);
        return;
    }

    svc.importFiles(prof->id, installedLocalType(), localPaths, false, &conflicts, &err);
    if (!conflicts.isEmpty()) {
        const auto ans = QMessageBox::question(
            this, "Replace Existing Files?",
            QString("%1 file(s) already exist in this profile:\n%2\n\nReplace them?")
                .arg(conflicts.size()).arg(conflicts.join(", ")));
        if (ans == QMessageBox::Yes) {
            svc.importFiles(prof->id, installedLocalType(), localPaths, true, nullptr, &err);
        }
    }
    if (!err.isEmpty()) QMessageBox::warning(this, "Add Local Content", err);
}

void ContentBrowserPage::handleRemoveSelectedInstalled() {
    const auto* prof = targetProfile();
    if (!prof) return;
    QStringList rels;
    for (auto* it : m_installedList->selectedItems()) rels << it->data(Qt::UserRole).toString();
    if (rels.isEmpty()) return;

    const auto ans = QMessageBox::warning(
        this, "Confirm Permanent Removal",
        QString("Permanently remove %1 selected %2 item%3 from '%4'?")
            .arg(rels.size()).arg(contentTypeName(m_installedCategory), rels.size() == 1 ? "" : "s", prof->name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (ans != QMessageBox::Yes) return;

    QString err;
    auto& svc = m_state->installedContentService();
    if (m_installedCategory == ContentType::WorldMap) {
        for (const QString& rel : rels) {
            const QString wf = rel.section('/', -1);
            if (!svc.deleteWorld(prof->id, wf, &err)) {
                QMessageBox::warning(this, "Delete World Failed", err);
                break;
            }
        }
    } else if (m_installedCategory == ContentType::DataPack) {
        const QString wf = m_instWorldCombo->currentData().toString();
        svc.removeDataPacks(prof->id, wf, rels, &err);
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Data Packs", err);
    } else {
        svc.removeItems(prof->id, installedLocalType(), rels, &err);
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Content", err);
    }
}

void ContentBrowserPage::handleCopySelectedInstalled() {
    const auto* prof = targetProfile();
    if (!prof) return;
    QStringList rels;
    for (auto* it : m_installedList->selectedItems()) rels << it->data(Qt::UserRole).toString();
    if (rels.isEmpty()) return;

    const QString wf = (m_installedCategory == ContentType::DataPack) ? m_instWorldCombo->currentData().toString() : QString();
    CopyContentDialog dlg(m_state, prof->id, installedLocalType(), rels, wf, this);
    dlg.exec();
}

void ContentBrowserPage::showInstalledItemDetails(const InstalledContentItem& item) {
    QString sha1 = item.sha1;
    QString sha512 = item.sha512;
    if (!item.isDirectory && sha1.isEmpty()) {
        m_state->installedContentService().ensureItemHashes(item.profileId, item.type, item.relativePath, &sha1, &sha512);
    }

    QStringList lines;
    lines << QString("Name: %1").arg(item.displayName);
    lines << QString("File: %1").arg(item.fileName);
    lines << QString("Path: %1").arg(item.absolutePath);
    if (!item.modId.isEmpty()) lines << QString("Mod ID: %1").arg(item.modId);
    if (!item.additionalModIds.isEmpty()) lines << QString("Additional IDs: %1").arg(item.additionalModIds.join(", "));
    if (!item.detectedLoader.isEmpty()) lines << QString("Detected Loader: %1").arg(item.detectedLoader);
    if (!item.version.isEmpty()) lines << QString("Version / Format: %1").arg(item.version);
    if (!item.authors.isEmpty()) lines << QString("Author(s): %1").arg(item.authors.join(", "));
    if (item.type == LocalContentType::Mod) {
        lines << QString("State: %1").arg(item.enabled ? "Enabled" : "Disabled (.jar.disabled)");
        lines << QString("Side: %1").arg(modSideName(item.side));
        if (!item.declaredMcVersionRange.isEmpty()) {
            lines << QString("Declared Minecraft Range: %1").arg(item.declaredMcVersionRange);
        }
    }
    lines << QString("Metadata Source: %1").arg(item.metadataSource);
    lines << QString("Compatibility: %1").arg(item.compatSummary);
    if (!item.compatDetails.isEmpty()) lines << "Notes: " + item.compatDetails.join(" ");
    lines << QString("Size: %1  •  Modified: %2").arg(item.sizeText, item.lastModifiedText);
    if (!sha1.isEmpty()) lines << QString("SHA-1: %1").arg(sha1);
    if (!item.dependencies.isEmpty()) {
        QStringList depLines;
        for (const auto& d : item.dependencies) {
            depLines << QString("  • %1 %2 (%3)")
                            .arg(d.modId, d.versionRange.isEmpty() ? "*" : d.versionRange,
                                 d.required ? "required" : "optional");
        }
        lines << "" << "Declared Dependencies:" << depLines.join("\n");
    }
    if (!item.description.isEmpty()) {
        lines << "" << item.description;
    }

    QMessageBox::information(this, "Details — " + item.displayName, lines.join("\n"));
}

void ContentBrowserPage::showInstalledWorldDetails(const InstalledWorldItem& world) {
    QStringList lines;
    lines << QString("World Name (level.dat): %1").arg(world.displayName);
    lines << QString("Save Folder: %1").arg(world.folderName);
    lines << QString("Path: %1").arg(world.absolutePath);
    lines << QString("Minecraft Version: %1 (DataVersion: %2)")
                 .arg(world.mcVersionName.isEmpty() ? "Unknown" : world.mcVersionName)
                 .arg(world.dataVersion);
    lines << QString("Game Mode: %1").arg(world.gameMode);
    if (!world.seedText.isEmpty()) lines << QString("Seed: %1").arg(world.seedText);
    lines << QString("Last Played: %1").arg(world.lastPlayedText);
    lines << QString("Folder Size: %1").arg(world.sizeText);
    lines << QString("Compatibility: %1").arg(world.compatibilityNote);
    lines << QString("World Data Packs (datapacks/): %1").arg(world.dataPacks.size());
    if (!world.nbtEnabledDataPacks.isEmpty()) {
        lines << QString("level.dat Enabled Packs (read-only): %1").arg(world.nbtEnabledDataPacks.join(", "));
    }
    QMessageBox::information(this, "World Details — " + world.displayName, lines.join("\n"));
}

void ContentBrowserPage::showInstalledItemMenu(const QString& itemId, const QPoint& globalPos) {
    const auto* prof = targetProfile();
    if (!prof) return;
    const auto snap = m_state->installedContentService().snapshot(prof->id);

    if (m_installedCategory == ContentType::WorldMap) {
        const QString wf = itemId.section('/', -1);
        const auto* w = snap.findWorld(wf);
        if (!w) return;
        InstalledWorldItem wCopy = *w;
        QMenu menu(this);
        menu.addAction("View World Details", [this, wCopy]() { showInstalledWorldDetails(wCopy); });
        menu.addAction("Open World Folder", [this, wCopy]() {
            const auto res = DirectoryOpener::openDirectory(wCopy.absolutePath, false);
            if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
        });
        menu.addSeparator();
        menu.addAction("Export World to ZIP...", [this, prof, wCopy]() {
            const QString dst = QFileDialog::getSaveFileName(this, "Export World to ZIP", wCopy.folderName + ".zip", "ZIP Archives (*.zip)");
            if (dst.isEmpty()) return;
            QString err;
            if (!m_state->installedContentService().exportWorldToZip(prof->id, wCopy.folderName, dst, &err)) {
                QMessageBox::warning(this, "Export Failed", err);
            } else {
                QMessageBox::information(this, "World Exported", "Exported world archive to:\n" + dst);
            }
        });
        menu.addAction("Duplicate World", [this, prof, wCopy]() {
            QString created, err;
            if (!m_state->installedContentService().duplicateWorld(prof->id, wCopy.folderName, "", &created, &err)) {
                QMessageBox::warning(this, "Duplicate Failed", err);
            }
        });
        menu.addAction("Rename World Folder...", [this, prof, wCopy]() {
            bool ok = false;
            const QString nn = QInputDialog::getText(
                this, "Rename World Folder",
                "New save folder name (renames directory only; preserves level.dat NBT display name):",
                QLineEdit::Normal, wCopy.folderName, &ok);
            if (!ok || nn.trimmed().isEmpty()) return;
            QString err;
            if (!m_state->installedContentService().renameWorldFolder(prof->id, wCopy.folderName, nn.trimmed(), &err)) {
                QMessageBox::warning(this, "Rename Failed", err);
            }
        });
        menu.addAction("Copy World to Another Profile...", [this, prof, wCopy]() {
            CopyContentDialog dlg(m_state, prof->id, LocalContentType::World, {wCopy.relativePath}, QString(), this);
            dlg.exec();
        });
        menu.addSeparator();
        menu.addAction("Delete World...", [this, prof, wCopy]() {
            const auto ans = QMessageBox::warning(
                this, "Confirm Permanent World Deletion",
                QString("Permanently delete world '%1' (folder '%2', %3)?\nThis cannot be undone.")
                    .arg(wCopy.displayName, wCopy.folderName, wCopy.sizeText),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
            QString err;
            if (!m_state->installedContentService().deleteWorld(prof->id, wCopy.folderName, &err)) {
                QMessageBox::warning(this, "Delete World Failed", err);
            }
        });
        menu.exec(globalPos);
        return;
    }

    const InstalledContentItem* found = nullptr;
    auto searchIn = [&](const QVector<InstalledContentItem>& vec) {
        for (const auto& it : vec) if (it.relativePath == itemId) { found = &it; return; }
    };
    if (m_installedCategory == ContentType::Mod) searchIn(snap.mods);
    else if (m_installedCategory == ContentType::ShaderPack) searchIn(snap.shaderPacks);
    else if (m_installedCategory == ContentType::ResourcePack) searchIn(snap.resourcePacks);
    else if (m_installedCategory == ContentType::TexturePack) searchIn(snap.texturePacks);
    else if (m_installedCategory == ContentType::DataPack) {
        if (const auto* w = snap.findWorld(m_instWorldCombo->currentData().toString())) {
            searchIn(w->dataPacks);
        }
    }
    if (!found) return;
    InstalledContentItem itemCopy = *found;

    QMenu menu(this);
    if (itemCopy.supportsEnableToggle) {
        menu.addAction(itemCopy.enabled ? "Disable Mod (.jar.disabled)" : "Enable Mod (.jar)", [this, prof, itemCopy]() {
            QString err;
            if (!m_state->installedContentService().setModEnabled(prof->id, itemCopy.relativePath, !itemCopy.enabled, nullptr, &err)) {
                QMessageBox::warning(this, "Unable to Toggle Mod", err);
            }
        });
        menu.addSeparator();
    }
    menu.addAction("View Details && Dependencies", [this, itemCopy]() { showInstalledItemDetails(itemCopy); });
    menu.addAction(itemCopy.type == LocalContentType::DataPack ? "Copy to Another World..." : "Copy to Another Profile...",
                   [this, prof, itemCopy]() {
        CopyContentDialog dlg(m_state, prof->id, itemCopy.type, {itemCopy.relativePath}, itemCopy.worldFolder, this);
        dlg.exec();
    });
    menu.addSeparator();
    menu.addAction("Remove File...", [this, prof, itemCopy]() {
        const auto ans = QMessageBox::warning(
            this, "Confirm Permanent Removal",
            QString("Permanently remove '%1' (%2) from '%3'?")
                .arg(itemCopy.displayName, itemCopy.fileName, prof->name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        QString err;
        if (itemCopy.type == LocalContentType::DataPack) {
            m_state->installedContentService().removeDataPacks(prof->id, itemCopy.worldFolder, {itemCopy.relativePath}, &err);
        } else {
            m_state->installedContentService().removeItems(prof->id, itemCopy.type, {itemCopy.relativePath}, &err);
        }
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Failed", err);
    });
    menu.exec(globalPos);
}

} // namespace hiko
