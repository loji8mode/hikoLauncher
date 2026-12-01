#include "ContentBrowserPage.h"
#include "../dialogs/ContentDetailDialog.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/DependencyDialog.h"
#include "../dialogs/SecondaryManagerDialogs.h"
#include "../dialogs/TemplateEditorDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QScrollArea>
#include <QSplitter>
#include <QWidgetAction>
#include <algorithm>

namespace hiko {

ContentBrowserPage::ContentBrowserPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state), m_targetProfileId(state->selectedTargetId()) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(10);

    // ================= 1. Top Control Panel (§10: Destination Profile + Presets) =================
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

    m_profileCompatBadge = new Badge("1.21.4 • Fabric", BadgeTone::Green, topBar);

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
    m_applyPresetBtn->setToolTip("Preview and apply selected preset to target profile");

    auto* presetMenuBtn = new QPushButton("Presets ▾", topBar);
    presetMenuBtn->setToolTip("Create, edit, rename, duplicate, import, export, or delete presets");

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

    // ================= 2 & 3. Main Split: Available Browser (Left) + Installed Content (Right) =================
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(10);

    // -------- Left/Center Area: Categories + Search/Filters + Available Content --------
    auto* browsePane = new QWidget(splitter);
    auto* browseLay = new QVBoxLayout(browsePane);
    browseLay->setContentsMargins(0, 0, 0, 0);
    browseLay->setSpacing(8);

    // Prominent Top Category Buttons (§11): Mods, Shaders, Resource Packs, Modpacks + More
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

    // Search & Filters Row (§12)
    auto* searchRow = new QHBoxLayout();
    searchRow->setSpacing(6);
    m_search = new QLineEdit(browsePane);
    m_search->setPlaceholderText("Search mods, shaders, resource packs, modpacks...");
    m_search->setClearButtonEnabled(true);

    m_sourceCombo = new QComboBox(browsePane);
    m_sourceCombo->addItems({"All Sources", "Modrinth", "CurseForge", "GitHub", "GitLab", "Hangar", "Local Folders"});

    m_sortCombo = new QComboBox(browsePane);
    m_sortCombo->addItems({"Relevance", "Name (A–Z)", "Multi-Source"});

    m_compatToggleBtn = new QPushButton("Compatible", browsePane);
    m_compatToggleBtn->setObjectName("FilterChip");
    m_compatToggleBtn->setCheckable(true);
    m_compatToggleBtn->setChecked(true);
    m_compatToggleBtn->setToolTip("Show only content compatible with target profile's MC version & loader");

    m_filtersBtn = new QPushButton("Filters ▾", browsePane);
    m_filtersBtn->setToolTip("Minecraft version, loader, and category filters");

    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_sourceCombo);
    searchRow->addWidget(m_sortCombo);
    searchRow->addWidget(m_compatToggleBtn);
    searchRow->addWidget(m_filtersBtn);
    browseLay->addLayout(searchRow);

    // Available Content Scroll List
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

    // -------- Right Panel: Installed Content Manager (§14) --------
    auto* instPane = new QFrame(splitter);
    instPane->setObjectName("Card");
    instPane->setMinimumWidth(320);
    auto* instLay = new QVBoxLayout(instPane);
    instLay->setContentsMargins(12, 10, 12, 10);
    instLay->setSpacing(8);

    auto* instHdr = new QHBoxLayout();
    m_installedTitleLbl = new QLabel("Installed Content", instPane);
    m_installedTitleLbl->setObjectName("SectionTitle");
    instHdr->addWidget(m_installedTitleLbl, 1);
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

    // Bulk actions row (§14)
    auto* bulkRow = new QHBoxLayout();
    bulkRow->setSpacing(5);
    auto* checkUpdBtn = new QPushButton("Check Updates", instPane);
    m_updateAllBtn = new QPushButton("Update All", instPane);
    m_updateAllBtn->setObjectName("PrimaryBtn");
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
    instLay->addWidget(m_installedList, 1);

    m_installedLockLbl = new QLabel(instPane);
    m_installedLockLbl->setObjectName("MutedText");
    m_installedLockLbl->setWordWrap(true);
    instLay->addWidget(m_installedLockLbl);

    splitter->addWidget(instPane);
    splitter->setStretchFactor(0, 62);
    splitter->setStretchFactor(1, 38);
    splitter->setSizes({640, 380});

    root->addWidget(splitter, 1);

    // ================= Signal Connections =================
    connect(m_profileCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx < 0) return;
        m_targetProfileId = m_profileCombo->itemData(idx).toString();
        m_filterMcVer = "Profile Default";
        m_filterLoader = "Profile Default";
        if (const auto* prof = targetProfile()) {
            static_cast<Badge*>(m_profileCompatBadge)->setBadge(
                QString("%1 • %2").arg(prof->mcVersion, loaderName(prof->loader)), BadgeTone::Green);
        }
        rebuildAvailableList();
        rebuildInstalledPanel();
    });

    connect(newProfBtn, &QPushButton::clicked, this, [this]() {
        CreateInstanceDialog dlg(m_state, "", this);
        if (dlg.exec() == QDialog::Accepted && !dlg.createdInstanceId().isEmpty()) {
            m_targetProfileId = dlg.createdInstanceId();
            rebuildProfileSelector();
        }
    });

    // Preset Actions (§10, §15)
    connect(m_applyPresetBtn, &QPushButton::clicked, this, [this]() {
        const QString pid = m_presetCombo->currentData().toString();
        for (const auto& tpl : m_state->templates()) {
            if (tpl.id == pid) {
                ApplyTemplatePreviewDialog dlg(tpl, m_state, m_targetProfileId, this);
                if (dlg.exec() == QDialog::Accepted) {
                    const int added = m_state->applyPresetToProfileMock(tpl.id, dlg.selectedTargetId());
                    QMessageBox::information(this, "Preset Applied (Mock)",
                                             QString("Applied preset '%1' to %2 (+%3 new compatible item(s)).")
                                                 .arg(tpl.name, dlg.selectedTargetName()).arg(added));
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
        }
        menu.addSeparator();
        menu.addAction("Import Preset (.json / .zip)...", [this]() {
            const QString f = QFileDialog::getOpenFileName(this, "Import Preset (Mock)", "", "Presets (*.json *.zip)");
            if (!f.isEmpty()) {
                TemplateItem t;
                t.name = f.section('/', -1).section('.', 0, 0);
                t.targetMcVersion = targetProfile() ? targetProfile()->mcVersion : "1.21.4";
                t.loader = targetProfile() ? targetProfile()->loader : LoaderType::Fabric;
                t.includedMods = {"Sodium 0.6.9", "Lithium 0.14.8"};
                t.compatibilitySummary = "Imported preset (Mock)";
                m_state->addTemplate(t);
            }
        });
        menu.addAction("Export Selected Preset...", [this, curTpl]() {
            if (curTpl) {
                QMessageBox::information(this, "Export Preset (Mock)",
                                         QString("Would export preset '%1' as a portable JSON file.").arg(curTpl->name));
            }
        });
        if (curTpl) {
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

    // Category tabs
    connect(m_catGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_moreCatBtn->setChecked(false);
        m_moreCatBtn->setText("More ▾");
        setBrowseCategory(static_cast<ContentType>(id));
    });
    connect(m_moreCatBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        const QVector<QPair<ContentType, QString>> extras = {
            {ContentType::DataPack, "Data Packs"},
            {ContentType::WorldMap, "Worlds & Maps"},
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

    // Search & Filters
    connect(m_search, &QLineEdit::textChanged, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_sourceCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_compatToggleBtn, &QPushButton::toggled, this, &ContentBrowserPage::rebuildAvailableList);
    connect(m_filtersBtn, &QPushButton::clicked, this, &ContentBrowserPage::updateAdvancedFilterMenu);

    // Independent Installed Panel Categories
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

    // Bulk Installed Actions (§14)
    connect(checkUpdBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        int avail = 0;
        if (m_installedCategory == ContentType::Mod) {
            for (const auto& m : prof->mods) if (m.compat == CompatState::UpdateAvailable) ++avail;
        } else if (m_installedCategory == ContentType::ShaderPack) {
            for (const auto& s : prof->shaderPacks) if (s.compat == CompatState::UpdateAvailable) ++avail;
        } else if (m_installedCategory == ContentType::ResourcePack) {
            for (const auto& r : prof->resourcePacks) if (r.compat == CompatState::UpdateAvailable) ++avail;
        }
        QMessageBox::information(
            this, "Check Compatible Updates (Mock)",
            QString("Checked %1 in '%2' (locked to Minecraft %3 • %4).\n%5 compatible update(s) available.")
                .arg(contentTypeName(m_installedCategory), prof->name, prof->mcVersion, loaderName(prof->loader))
                .arg(avail));
    });

    connect(m_updateAllBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        const int updated = m_state->updateAllCompatibleContentMock(prof->id, m_installedCategory);
        QMessageBox::information(
            this, "Bulk Update Complete (Mock)",
            updated > 0
                ? QString("Updated %1 compatible item(s) for Minecraft %2 (%3).\nMinecraft version and loader were strictly preserved.")
                      .arg(updated).arg(prof->mcVersion, loaderName(prof->loader))
                : "All compatible items in this category are already up to date.");
    });

    connect(bulkMenuBtn, &QPushButton::clicked, this, [this, bulkMenuBtn]() {
        QMenu menu(this);
        auto selectedIds = [this]() {
            QStringList ids;
            for (auto* it : m_installedList->selectedItems()) ids << it->data(Qt::UserRole).toString();
            return ids;
        };
        menu.addAction("Enable Selected", [this, selectedIds]() {
            auto* prof = targetProfile();
            if (!prof) return;
            for (const QString& id : selectedIds()) {
                if (m_installedCategory == ContentType::Mod) {
                    for (auto& m : prof->mods) if (m.id == id) m.enabled = true;
                } else {
                    auto* list = (m_installedCategory == ContentType::ShaderPack) ? &prof->shaderPacks
                               : (m_installedCategory == ContentType::ResourcePack) ? &prof->resourcePacks
                               : (m_installedCategory == ContentType::DataPack) ? &prof->dataPacks
                               : &prof->texturePacks;
                    for (auto& x : *list) if (x.id == id) x.enabled = true;
                }
            }
            m_state->updateTarget(*prof);
        });
        menu.addAction("Disable Selected", [this, selectedIds]() {
            auto* prof = targetProfile();
            if (!prof) return;
            for (const QString& id : selectedIds()) {
                if (m_installedCategory == ContentType::Mod) {
                    for (auto& m : prof->mods) if (m.id == id) m.enabled = false;
                } else {
                    auto* list = (m_installedCategory == ContentType::ShaderPack) ? &prof->shaderPacks
                               : (m_installedCategory == ContentType::ResourcePack) ? &prof->resourcePacks
                               : (m_installedCategory == ContentType::DataPack) ? &prof->dataPacks
                               : &prof->texturePacks;
                    for (auto& x : *list) if (x.id == id) x.enabled = false;
                }
            }
            m_state->updateTarget(*prof);
        });
        menu.addAction("Remove Selected", [this, selectedIds]() {
            const auto ids = selectedIds();
            if (ids.isEmpty()) return;
            if (QMessageBox::question(this, "Remove Selected", QString("Remove %1 selected item(s)?").arg(ids.size())) == QMessageBox::Yes) {
                for (const QString& id : ids) m_state->removeInstalledContent(m_targetProfileId, m_installedCategory, id);
            }
        });
        menu.addSeparator();
        menu.addAction("Create Preset from Selected...", [this, selectedIds]() {
            const auto* prof = targetProfile();
            if (!prof) return;
            bool ok = false;
            const QString name = QInputDialog::getText(this, "Save Preset", "Preset name:", QLineEdit::Normal, prof->name + " Selection", &ok);
            if (ok && !name.trimmed().isEmpty()) {
                m_state->createPresetFromProfile(prof->id, name, selectedIds());
            }
        });
        menu.exec(bulkMenuBtn->mapToGlobal(QPoint(0, bulkMenuBtn->height() + 2)));
    });

    connect(m_installedList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (auto* it = m_installedList->itemAt(pos)) {
            showInstalledItemMenu(it->data(Qt::UserRole).toString(), m_installedList->viewport()->mapToGlobal(pos));
        }
    });

    connect(m_state, &AppState::targetsChanged, this, [this]() {
        rebuildProfileSelector();
        rebuildAvailableList();
        rebuildInstalledPanel();
    });
    connect(m_state, &AppState::templatesChanged, this, &ContentBrowserPage::rebuildPresetSelector);
    connect(m_state, &AppState::offlineModeChanged, this, &ContentBrowserPage::rebuildAvailableList);

    rebuildProfileSelector();
    rebuildPresetSelector();
    rebuildAvailableList();
    rebuildInstalledPanel();
}

LaunchTarget* ContentBrowserPage::targetProfile() const {
    if (auto* p = m_state->findTarget(m_targetProfileId)) return p;
    return m_state->selectedTarget();
}

void ContentBrowserPage::setBrowseCategory(ContentType type) {
    m_browseCategory = type;
    m_search->setPlaceholderText(QString("Search %1...").arg(contentTypeName(type)));
    rebuildAvailableList();
}

void ContentBrowserPage::setInstalledCategory(ContentType type) {
    m_installedCategory = type;
    rebuildInstalledPanel();
}

void ContentBrowserPage::rebuildProfileSelector() {
    m_profileCombo->blockSignals(true);
    m_profileCombo->clear();

    int matchIdx = 0;
    for (int i = 0; i < m_state->targets().size(); ++i) {
        const auto& t = m_state->targets()[i];
        m_profileCombo->addItem(
            QIcon(IconFactory::targetIcon(t, 20)),
            QString("%1  (%2 %3)").arg(t.name, t.mcVersion, loaderName(t.loader)),
            t.id);
        if (t.id == m_targetProfileId) matchIdx = i;
    }
    if (m_profileCombo->count() > 0) {
        m_profileCombo->setCurrentIndex(matchIdx);
        m_targetProfileId = m_profileCombo->currentData().toString();
        if (const auto* prof = targetProfile()) {
            static_cast<Badge*>(m_profileCompatBadge)->setBadge(
                QString("%1 • %2").arg(prof->mcVersion, loaderName(prof->loader)), BadgeTone::Green);
        }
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
        if (QWidget* w = it->widget()) w->deleteLater();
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

        const QString srcBadge = p.sources.size() > 1
                                     ? QString("%1 +%2").arg(p.primarySource).arg(p.sources.size() - 1)
                                     : p.primarySource;
        titleRow->addWidget(new Badge(srcBadge, BadgeTone::Info, card));
        if (p.hasUncertainDuplicate) {
            titleRow->addWidget(new Badge("Possible Duplicate", BadgeTone::Warning, card));
        }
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
        QString btnText = isModpackTab ? "Install Pack" : (installed ? "Update" : "Install");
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
        m_cardsLay->addWidget(new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            "No Matching Content",
            "Try clearing search terms or toggling off the Compatible filter to browse all versions.",
            "", this));
    }

    m_statusLabel->setText(QString("%1 result%2").arg(filtered.size()).arg(filtered.size() == 1 ? "" : "s"));
}

void ContentBrowserPage::installProject(const ContentProject& proj) {
    const auto* prof = targetProfile();
    DependencyDialog dlg(proj, prof, this);
    if (dlg.exec() == QDialog::Accepted) {
        const QString createdOrTargetId = m_state->installContentToProfile(
            m_targetProfileId, proj, proj.primarySource, dlg.selectedVersion());
        if (proj.type == ContentType::Modpack && !createdOrTargetId.isEmpty()) {
            QMessageBox::information(
                this, "Modpack Profile Created (Mock)",
                QString("'%1' was installed as a new independent profile and added to your Home / Play library.")
                    .arg(proj.name));
        }
    }
}

void ContentBrowserPage::openProjectDetails(const ContentProject& proj) {
    ContentDetailDialog dlg(proj, m_state, m_targetProfileId, this);
    dlg.exec();
}

void ContentBrowserPage::rebuildInstalledPanel() {
    m_installedList->clear();
    const auto* prof = targetProfile();
    if (!prof) return;

    int totalCount = 0;
    int updateCount = 0;

    auto addRow = [&](const QString& itemId,
                      const QString& name,
                      const QString& version,
                      const QString& latestVer,
                      bool enabled,
                      CompatState compat,
                      const QString& iconColor,
                      bool supportsToggle) {
        auto* item = new QListWidgetItem(m_installedList);
        item->setData(Qt::UserRole, itemId);

        auto* row = new QWidget(m_installedList);
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(6, 5, 6, 5);
        rl->setSpacing(7);

        auto* ic = new QLabel(row);
        ic->setPixmap(IconFactory::projectPixmap(name, iconColor, m_installedCategory, 28));
        ic->setFixedSize(28, 28);
        rl->addWidget(ic);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(1);
        auto* nLbl = new QLabel(enabled ? name : (name + " (Disabled)"), row);
        nLbl->setStyleSheet(enabled ? "font-weight: 600;" : "color: #777F88;");

        QString sub = version;
        if (compat == CompatState::UpdateAvailable && !latestVer.isEmpty() && latestVer != version) {
            sub += QString(" → %1").arg(latestVer);
        } else if (compat == CompatState::MissingDependency) {
            sub += " • Missing Dep";
        } else if (compat == CompatState::UnknownCompatibility) {
            sub += " • Unknown";
        } else if (compat == CompatState::PotentialIncompatibility) {
            sub += " • Conflict";
        }
        auto* sLbl = new QLabel(sub, row);
        sLbl->setObjectName("MutedText");
        if (compat == CompatState::UpdateAvailable) sLbl->setStyleSheet("color: #72D6A0; font-size: 11px;");
        else if (compat == CompatState::MissingDependency || compat == CompatState::PotentialIncompatibility) sLbl->setStyleSheet("color: #E6B86A; font-size: 11px;");
        mid->addWidget(nLbl);
        mid->addWidget(sLbl);
        rl->addLayout(mid, 1);

        if (compat == CompatState::UpdateAvailable) {
            auto* updBtn = new QPushButton("Update", row);
            updBtn->setObjectName("MiniPrimaryBtn");
            updBtn->setFixedSize(58, 24);
            connect(updBtn, &QPushButton::clicked, this, [this, itemId]() {
                m_state->updateInstalledContentMock(m_targetProfileId, m_installedCategory, itemId);
            });
            rl->addWidget(updBtn);
            ++updateCount;
        }
        if (supportsToggle) {
            auto* togBtn = new QPushButton(enabled ? "On" : "Off", row);
            togBtn->setObjectName("MiniBtn");
            togBtn->setFixedSize(38, 24);
            togBtn->setToolTip("Enable / Disable");
            connect(togBtn, &QPushButton::clicked, this, [this, itemId]() {
                m_state->toggleInstalledContent(m_targetProfileId, m_installedCategory, itemId);
            });
            rl->addWidget(togBtn);
        }
        auto* menuBtn = new QPushButton("⋯", row);
        menuBtn->setObjectName("MiniBtn");
        menuBtn->setFixedSize(28, 24);
        connect(menuBtn, &QPushButton::clicked, this, [this, itemId, menuBtn]() {
            showInstalledItemMenu(itemId, menuBtn->mapToGlobal(QPoint(0, menuBtn->height() + 2)));
        });
        rl->addWidget(menuBtn);

        item->setSizeHint(QSize(0, 48));
        m_installedList->addItem(item);
        m_installedList->setItemWidget(item, row);
        ++totalCount;
    };

    if (m_installedCategory == ContentType::Mod) {
        for (const auto& m : prof->mods) {
            addRow(m.id, m.name, m.version, m.latestVersion, m.enabled, m.compat, m.iconColor, true);
        }
    } else if (m_installedCategory == ContentType::ShaderPack) {
        for (const auto& p : prof->shaderPacks) {
            addRow(p.id, p.name, p.version, p.latestVersion, p.enabled, p.compat, "#E99ABB", true);
        }
    } else if (m_installedCategory == ContentType::ResourcePack) {
        for (const auto& p : prof->resourcePacks) {
            addRow(p.id, p.name, p.version, p.latestVersion, p.enabled, p.compat, "#7EB6E8", true);
        }
    } else if (m_installedCategory == ContentType::DataPack) {
        for (const auto& p : prof->dataPacks) {
            addRow(p.id, p.name, p.version, p.latestVersion, p.enabled, p.compat, "#72D6A0", true);
        }
    } else if (m_installedCategory == ContentType::TexturePack) {
        for (const auto& p : prof->texturePacks) {
            addRow(p.id, p.name, p.version, p.latestVersion, p.enabled, p.compat, "#A1A8B0", true);
        }
    } else if (m_installedCategory == ContentType::WorldMap) {
        for (const auto& w : prof->worlds) {
            addRow(w.id, w.name, w.mcVersion + " • " + w.sizeText, "", true, CompatState::Compatible, "#D8C69A", false);
        }
    }

    m_installedTitleLbl->setText(QString("Installed %1 (%2)").arg(contentTypeName(m_installedCategory)).arg(totalCount));
    m_updateAllBtn->setText(updateCount > 0 ? QString("Update All (%1)").arg(updateCount) : "Update All");
    m_updateAllBtn->setEnabled(updateCount > 0);
    m_installedLockLbl->setText(
        QString("Target: %1 • Updates strictly preserve Minecraft %2 (%3).")
            .arg(prof->name, prof->mcVersion, loaderName(prof->loader)));
}

void ContentBrowserPage::showInstalledItemMenu(const QString& itemId, const QPoint& globalPos) {
    const auto* prof = targetProfile();
    if (!prof) return;

    QString name, version, latest, details, deps;
    bool canToggle = (m_installedCategory != ContentType::WorldMap);
    bool hasUpdate = false;

    if (m_installedCategory == ContentType::Mod) {
        for (const auto& m : prof->mods) {
            if (m.id == itemId) {
                name = m.name; version = m.version; latest = m.latestVersion;
                hasUpdate = (m.compat == CompatState::UpdateAvailable);
                details = QString("Mod: %1\nFile: %2\nAuthor: %3\nSource: %4\nSide: %5\n\n%6")
                              .arg(m.name, m.fileName, m.author, m.source, modSideName(m.side), m.description);
                deps = m.dependencies.isEmpty() ? "No required dependencies listed."
                                                : ("Dependencies: " + m.dependencies.join(", ") +
                                                   (m.missingDepName.isEmpty() ? "" : ("\nMissing: " + m.missingDepName)));
                break;
            }
        }
    } else if (m_installedCategory == ContentType::WorldMap) {
        for (const auto& w : prof->worlds) {
            if (w.id == itemId) {
                name = w.name; version = w.mcVersion;
                details = QString("World: %1\nMC Version: %2\nMode: %3\nSize: %4\n%5")
                              .arg(w.name, w.mcVersion, w.gameMode, w.sizeText, w.compatibilityNote);
                deps = "Worlds have no mod dependencies.";
                break;
            }
        }
    } else {
        const auto& list = (m_installedCategory == ContentType::ShaderPack) ? prof->shaderPacks
                         : (m_installedCategory == ContentType::ResourcePack) ? prof->resourcePacks
                         : (m_installedCategory == ContentType::DataPack) ? prof->dataPacks
                         : prof->texturePacks;
        for (const auto& p : list) {
            if (p.id == itemId) {
                name = p.name; version = p.version; latest = p.latestVersion;
                hasUpdate = (p.compat == CompatState::UpdateAvailable);
                details = QString("%1\nVersion: %2\nAuthor: %3\nSource: %4\nSize: %5\n%6")
                              .arg(p.name, p.version, p.author, p.source, p.sizeText, p.compatNote);
                deps = (m_installedCategory == ContentType::ShaderPack) ? "Requires Iris Shaders or OptiFine." : "No required dependencies.";
                break;
            }
        }
    }
    if (name.isEmpty()) return;

    QMenu menu(this);
    if (hasUpdate) {
        menu.addAction(QString("Update to %1 (Preserve %2 %3)").arg(latest, prof->mcVersion, loaderName(prof->loader)), [this, itemId]() {
            m_state->updateInstalledContentMock(m_targetProfileId, m_installedCategory, itemId);
        });
    }
    if (canToggle) {
        menu.addAction("Select Compatible Version...", [this, itemId, name, version, latest, prof]() {
            SelectContentVersionDialog dlg(name, version, latest, prof->mcVersion, loaderName(prof->loader), this);
            if (dlg.exec() == QDialog::Accepted && !dlg.selectedVersion().isEmpty()) {
                m_state->changeInstalledContentVersionMock(m_targetProfileId, m_installedCategory, itemId, dlg.selectedVersion());
            }
        });
        menu.addAction("Enable / Disable", [this, itemId]() {
            m_state->toggleInstalledContent(m_targetProfileId, m_installedCategory, itemId);
        });
    }
    menu.addAction("View Details", [this, name, details]() {
        QMessageBox::information(this, "Details — " + name, details);
    });
    menu.addAction("View Dependencies", [this, name, deps]() {
        QMessageBox::information(this, "Dependencies — " + name, deps);
    });
    menu.addSeparator();
    menu.addAction("Remove", [this, itemId, name]() {
        if (QMessageBox::question(this, "Remove Content", QString("Remove '%1' from this profile?").arg(name)) == QMessageBox::Yes) {
            m_state->removeInstalledContent(m_targetProfileId, m_installedCategory, itemId);
        }
    });

    menu.exec(globalPos);
}

} // namespace hiko
