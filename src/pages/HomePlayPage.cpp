#include "HomePlayPage.h"
#include "../core/DirectoryOpener.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/CreateServerWizard.h"
#include "../dialogs/InstanceVersionEditorDialog.h"
#include "../dialogs/ModpackInstallDialog.h"
#include "../dialogs/ProfileExportDialog.h"
#include "../dialogs/SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"
#include "../widgets/ProfileMediaManager.h"

#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace hiko {

class ResponsiveProfileList : public QListWidget {
public:
    explicit ResponsiveProfileList(QWidget* parent = nullptr) : QListWidget(parent) {}
protected:
    void resizeEvent(QResizeEvent* e) override {
        QListWidget::resizeEvent(e);
        const int vw = viewport()->width();
        for (int i = 0; i < count(); ++i) {
            auto* it = item(i);
            it->setSizeHint(QSize(vw, 54));
            if (auto* w = itemWidget(it)) w->setFixedWidth(vw);
        }
    }
};

class ProfileCoverBanner : public QWidget {
public:
    explicit ProfileCoverBanner(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(210);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setProfile(const LaunchTarget& target) {
        m_target = target;
        m_hasTarget = true;
        m_cachedSize = QSize();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!m_hasTarget) return;
        if (m_cachedSize != size()) {
            m_cachedPixmap = IconFactory::profileCoverPixmap(m_target, size());
            m_cachedSize = size();
        }
        p.drawPixmap(0, 0, m_cachedPixmap);
    }

private:
    LaunchTarget m_target;
    bool m_hasTarget = false;
    QSize m_cachedSize;
    QPixmap m_cachedPixmap;
};

HomePlayPage::HomePlayPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(8);

    // Safe non-crashing DB error banner if SQLite initialization failed (§6)
    m_dbErrorBanner = new QFrame(this);
    m_dbErrorBanner->setObjectName("BannerError");
    auto* dbeLay = new QHBoxLayout(m_dbErrorBanner);
    dbeLay->setContentsMargins(12, 8, 12, 8);
    m_dbErrorLbl = new QLabel(m_dbErrorBanner);
    m_dbErrorLbl->setWordWrap(true);
    dbeLay->addWidget(m_dbErrorLbl, 1);
    if (!m_state->isDatabaseHealthy()) {
        m_dbErrorLbl->setText("<b>Database Error:</b> " + m_state->databaseError());
        m_dbErrorBanner->show();
    } else {
        m_dbErrorBanner->hide();
    }
    root->addWidget(m_dbErrorBanner);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(10);

    // ================= Left Region: Unified Profile Library =================
    auto* leftPanel = new QFrame(splitter);
    leftPanel->setObjectName("Card");
    leftPanel->setMinimumWidth(330);
    auto* leftLay = new QVBoxLayout(leftPanel);
    leftLay->setContentsMargins(12, 12, 12, 10);
    leftLay->setSpacing(8);

    // Top row: Search + Compact Create Profile action
    auto* searchRow = new QHBoxLayout();
    searchRow->setSpacing(6);
    m_searchEdit = new QLineEdit(leftPanel);
    m_searchEdit->setPlaceholderText("Search profiles, versions, loaders...");
    m_searchEdit->setClearButtonEnabled(true);

    auto* addBtn = new QPushButton("+ New", leftPanel);
    addBtn->setObjectName("PrimaryBtn");
    addBtn->setToolTip("Create a new persistent Minecraft profile");

    auto* importBtn = new QPushButton("Import", leftPanel);
    importBtn->setToolTip("Import a local .mrpack, CurseForge .zip, or .hikoprofile.zip archive as a new independent profile");

    m_sortCombo = new QComboBox(leftPanel);
    m_sortCombo->addItems({"Updated", "Name", "Version"});
    m_sortCombo->setToolTip("Sort profile library");
    m_sortCombo->setMinimumWidth(90);

    searchRow->addWidget(m_searchEdit, 1);
    searchRow->addWidget(m_sortCombo);
    searchRow->addWidget(importBtn);
    searchRow->addWidget(addBtn);
    leftLay->addLayout(searchRow);

    // Filter chips: All | Versions | Custom | Modpacks + Profile Count
    auto* filterRow = new QHBoxLayout();
    filterRow->setSpacing(4);
    m_filterGroup = new QButtonGroup(this);
    m_filterGroup->setExclusive(true);

    const QStringList filterNames = {"All", "Versions", "Custom", "Modpacks"};
    for (int i = 0; i < filterNames.size(); ++i) {
        auto* chip = new QPushButton(filterNames[i], leftPanel);
        chip->setObjectName("FilterChip");
        chip->setCheckable(true);
        chip->setChecked(i == 0);
        chip->setCursor(Qt::PointingHandCursor);
        m_filterGroup->addButton(chip, i);
        filterRow->addWidget(chip);
    }
    filterRow->addStretch();

    m_countLbl = new QLabel(leftPanel);
    m_countLbl->setObjectName("MutedText");
    filterRow->addWidget(m_countLbl);
    leftLay->addLayout(filterRow);

    // Unified Profile List
    m_profileList = new ResponsiveProfileList(leftPanel);
    m_profileList->setObjectName("ProfileList");
    m_profileList->setResizeMode(QListView::Adjust);
    m_profileList->setSpacing(2);
    m_profileList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_profileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftLay->addWidget(m_profileList, 1);

    splitter->addWidget(leftPanel);

    // ================= Right Region: Selected Profile Preview (or Empty State) =================
    auto* rightPanel = new QFrame(splitter);
    rightPanel->setObjectName("Card");
    rightPanel->setMinimumWidth(420);
    auto* rightOuter = new QVBoxLayout(rightPanel);
    rightOuter->setContentsMargins(0, 0, 0, 0);

    m_rightStack = new QStackedWidget(rightPanel);

    // Page 0: Selected Profile Preview
    auto* previewPage = new QWidget(m_rightStack);
    auto* rightLay = new QVBoxLayout(previewPage);
    rightLay->setContentsMargins(16, 16, 16, 16);
    rightLay->setSpacing(14);

    m_coverBanner = new ProfileCoverBanner(previewPage);
    rightLay->addWidget(m_coverBanner, 3);

    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);

    auto* nameBlock = new QVBoxLayout();
    nameBlock->setSpacing(4);
    auto* nameLine = new QHBoxLayout();
    nameLine->setSpacing(8);
    m_nameLbl = new QLabel(previewPage);
    m_nameLbl->setObjectName("HeroTitle");
    m_originBadge = new Badge("Version", BadgeTone::Info, previewPage);
    m_statusBadge = new Badge("Not Installed", BadgeTone::Warning, previewPage);
    nameLine->addWidget(m_nameLbl);
    nameLine->addWidget(m_originBadge);
    nameLine->addWidget(m_statusBadge);
    nameLine->addStretch();

    m_subMetaLbl = new QLabel(previewPage);
    m_subMetaLbl->setObjectName("SecondaryText");
    m_subMetaLbl->setWordWrap(true);
    nameBlock->addLayout(nameLine);
    nameBlock->addWidget(m_subMetaLbl);
    titleRow->addLayout(nameBlock, 1);

    m_editBtn = new QPushButton("Edit", previewPage);
    m_editBtn->setObjectName("PinkBtn");
    m_editBtn->setMinimumWidth(86);
    m_editBtn->setCursor(Qt::PointingHandCursor);

    m_moreBtn = new QPushButton("⋯", previewPage);
    m_moreBtn->setObjectName("MiniBtn");
    m_moreBtn->setFixedSize(36, 32);
    m_moreBtn->setToolTip("More profile actions (Rename, Icon, Cover, Duplicate, Open Folder, Local Server, Delete)");
    m_moreBtn->setCursor(Qt::PointingHandCursor);

    titleRow->addWidget(m_editBtn, 0, Qt::AlignTop);
    titleRow->addWidget(m_moreBtn, 0, Qt::AlignTop);
    rightLay->addLayout(titleRow);

    auto* specGrid = new QGridLayout();
    specGrid->setHorizontalSpacing(10);
    specGrid->setVerticalSpacing(6);

    auto makeSpecBox = [&](const QString& title, QLabel** valOut) {
        auto* box = new QFrame(previewPage);
        box->setObjectName("SubPanel");
        auto* bl = new QVBoxLayout(box);
        bl->setContentsMargins(11, 8, 11, 8);
        bl->setSpacing(2);
        auto* k = new QLabel(title, box);
        k->setObjectName("MutedText");
        auto* v = new QLabel("—", box);
        v->setStyleSheet("font-weight: 600;");
        bl->addWidget(k);
        bl->addWidget(v);
        *valOut = v;
        return box;
    };

    specGrid->addWidget(makeSpecBox("Minecraft Version", &m_verValLbl), 0, 0);
    specGrid->addWidget(makeSpecBox("Mod Loader", &m_loaderValLbl), 0, 1);
    specGrid->addWidget(makeSpecBox("Local Mods", &m_modsValLbl), 0, 2);
    specGrid->addWidget(makeSpecBox("Install State", &m_installValLbl), 0, 3);
    rightLay->addLayout(specGrid);

    m_rightStack->addWidget(previewPage);

    // Page 1: Empty Library State (clean first startup with empty DB!)
    auto* emptyPage = new StatePlaceholderWidget(
        StatePlaceholderWidget::Kind::Empty,
        "No Minecraft Profiles Yet",
        "Create your first profile using real official Minecraft Java Edition version metadata. "
        "Each profile gets its own isolated game folder and persists in SQLite.",
        "+ Create Profile",
        m_rightStack);
    connect(emptyPage, &StatePlaceholderWidget::actionTriggered, this, &HomePlayPage::openCreateProfileDialog);
    m_rightStack->addWidget(emptyPage);

    rightOuter->addWidget(m_rightStack);
    splitter->addWidget(rightPanel);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 6);
    splitter->setSizes({390, 610});

    root->addWidget(splitter, 1);

    // Connections
    connect(addBtn, &QPushButton::clicked, this, &HomePlayPage::openCreateProfileDialog);
    connect(importBtn, &QPushButton::clicked, this, [this]() {
        const QString arch = QFileDialog::getOpenFileName(
            this, "Import Modpack / Profile Archive", QString(),
            "Modpack & Profile Archives (*.mrpack *.hikoprofile.zip *.zip);;All Files (*)");
        if (arch.isEmpty()) return;
        ModpackInstallDialog dlg(arch, m_state, this);
        dlg.exec();
    });
    connect(m_searchEdit, &QLineEdit::textChanged, this, &HomePlayPage::rebuildLibrary);
    connect(m_filterGroup, &QButtonGroup::idClicked, this, [this](int) { rebuildLibrary(); });
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, &HomePlayPage::rebuildLibrary);

    connect(m_profileList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* cur, QListWidgetItem*) {
        if (!cur) return;
        const QString id = cur->data(Qt::UserRole).toString();
        if (!id.isEmpty() && id != m_state->selectedTargetId()) {
            m_state->setSelectedTarget(id);
        }
    });
    connect(m_profileList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString id = item->data(Qt::UserRole).toString();
        if (!id.isEmpty()) {
            // Defer modal editor launch so QListWidget::mouseDoubleClickEvent finishes cleanly first (§15)
            QTimer::singleShot(0, this, [this, id]() { openEditDialog(id, 0); });
        }
    });
    connect(m_profileList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (auto* item = m_profileList->itemAt(pos)) {
            const QString id = item->data(Qt::UserRole).toString();
            if (!id.isEmpty()) {
                m_state->setSelectedTarget(id);
                showProfileContextMenu(id, m_profileList->viewport()->mapToGlobal(pos));
            }
        }
    });

    connect(m_editBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* t = m_state->selectedTarget()) openEditDialog(t->id, 0);
    });
    connect(m_moreBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* t = m_state->selectedTarget()) {
            showProfileContextMenu(t->id, m_moreBtn->mapToGlobal(QPoint(0, m_moreBtn->height() + 2)));
        }
    });

    connect(m_state, &AppState::targetsChanged, this, &HomePlayPage::rebuildLibrary);
    connect(m_state, &AppState::selectionChanged, this, &HomePlayPage::refreshPreview);
    connect(m_state, &AppState::installedContentChanged, this, [this](const QString&) {
        rebuildLibrary();
        refreshPreview();
    });

    rebuildLibrary();
    refreshPreview();
}

void HomePlayPage::openCreateProfileDialog() {
    CreateInstanceDialog dlg(m_state, "", true, this);
    dlg.exec();
}

void HomePlayPage::rebuildLibrary() {
    m_profileList->blockSignals(true);
    m_profileList->clear();

    const QString query = m_searchEdit->text().trimmed();
    const int filterId = m_filterGroup->checkedId(); // 0=All, 1=Versions, 2=Custom, 3=Modpacks
    const int sortMode = m_sortCombo->currentIndex(); // 0=Updated, 1=Name, 2=Version
    const QString selectedId = m_state->selectedTargetId();

    QVector<GameProfile> filtered;
    for (const auto& t : m_state->targets()) {
        if (filterId == 1 && t.origin != ProfileOrigin::StandardVersion) continue;
        if (filterId == 2 && t.origin != ProfileOrigin::CustomProfile) continue;
        if (filterId == 3 && t.origin != ProfileOrigin::Modpack) continue;

        if (!query.isEmpty()) {
            const QString hay = t.name + " " + t.mcVersion + " " + loaderName(t.loader) + " " + profileOriginName(t.origin);
            if (!hay.contains(query, Qt::CaseInsensitive)) continue;
        }
        filtered.push_back(t);
    }

    if (sortMode == 1) {
        std::sort(filtered.begin(), filtered.end(), [](const GameProfile& a, const GameProfile& b) {
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });
    } else if (sortMode == 2) {
        std::sort(filtered.begin(), filtered.end(), [](const GameProfile& a, const GameProfile& b) {
            return a.mcVersion.compare(b.mcVersion, Qt::CaseInsensitive) > 0;
        });
    } else {
        std::sort(filtered.begin(), filtered.end(), [](const GameProfile& a, const GameProfile& b) {
            return a.updatedAt > b.updatedAt;
        });
    }

    QListWidgetItem* selectedRow = nullptr;
    const int vw = qMax(240, m_profileList->viewport()->width());

    for (const auto& t : filtered) {
        auto* item = new QListWidgetItem(m_profileList);
        item->setData(Qt::UserRole, t.id);

        auto* row = new QWidget(m_profileList);
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(8, 5, 14, 5);
        rl->setSpacing(9);

        auto* iconLbl = new QLabel(row);
        iconLbl->setPixmap(IconFactory::targetIcon(t, 32));
        iconLbl->setFixedSize(32, 32);
        rl->addWidget(iconLbl);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(2);
        auto* nameLbl = new QLabel(t.name, row);
        nameLbl->setStyleSheet("font-weight: 600;");

        QString metaStr = QString("%1 • %2").arg(t.mcVersion, loaderName(t.loader));
        if (!t.mods.isEmpty()) {
            metaStr += QString(" • %1 mod%2").arg(t.mods.size()).arg(t.mods.size() == 1 ? "" : "s");
        }
        auto* subLbl = new QLabel(metaStr, row);
        subLbl->setObjectName("MutedText");
        mid->addWidget(nameLbl);
        mid->addWidget(subLbl);
        rl->addLayout(mid, 1);

        if (t.installed) {
            rl->addWidget(new Badge("Installed", BadgeTone::Green, row));
        } else if (t.origin == ProfileOrigin::Modpack) {
            rl->addWidget(new Badge("Modpack", BadgeTone::Pink, row));
        } else if (t.origin == ProfileOrigin::CustomProfile) {
            rl->addWidget(new Badge("Custom", BadgeTone::Info, row));
        } else {
            rl->addWidget(new Badge("Configured", BadgeTone::Neutral, row));
        }

        row->setFixedWidth(vw);
        item->setSizeHint(QSize(vw, 54));
        m_profileList->addItem(item);
        m_profileList->setItemWidget(item, row);
        if (t.id == selectedId) selectedRow = item;
    }

    if (selectedRow) {
        m_profileList->setCurrentItem(selectedRow);
    }
    m_countLbl->setText(QString("%1").arg(filtered.size()));
    m_profileList->blockSignals(false);
    refreshPreview();
}

void HomePlayPage::refreshPreview() {
    const auto* t = m_state->selectedTarget();
    if (!t) {
        m_rightStack->setCurrentIndex(1);
        return;
    }
    m_rightStack->setCurrentIndex(0);

    m_coverBanner->setProfile(*t);
    m_nameLbl->setText(t->name);

    const BadgeTone originTone = (t->origin == ProfileOrigin::Modpack)
                                     ? BadgeTone::Pink
                                     : (t->origin == ProfileOrigin::CustomProfile ? BadgeTone::Info : BadgeTone::Neutral);
    static_cast<Badge*>(m_originBadge)->setBadge(profileOriginName(t->origin), originTone);

    const BadgeTone stTone = (t->installState == ProfileInstallState::Installed)
                                 ? BadgeTone::Green
                                 : (t->installState == ProfileInstallState::Corrupted ? BadgeTone::Error : BadgeTone::Warning);
    static_cast<Badge*>(m_statusBadge)->setBadge(profileInstallStateName(t->installState), stTone);

    m_verValLbl->setText(t->mcVersion);
    const QString loaderStr = t->loaderVersion.isEmpty()
                                  ? loaderName(t->loader)
                                  : QString("%1 %2").arg(loaderName(t->loader), t->loaderVersion);
    m_loaderValLbl->setText(loaderStr);
    int enabledMods = 0;
    for (const auto& m : t->mods) if (m.enabled) ++enabledMods;
    if (t->mods.isEmpty()) {
        m_modsValLbl->setText("0 mods");
    } else if (enabledMods == t->mods.size()) {
        m_modsValLbl->setText(QString("%1 mod%2").arg(t->mods.size()).arg(t->mods.size() == 1 ? "" : "s"));
    } else {
        m_modsValLbl->setText(QString("%1/%2 enabled").arg(enabledMods).arg(t->mods.size()));
    }
    m_installValLbl->setText(profileInstallStateName(t->installState));

    QStringList subParts;
    if (!t->sourceMetadata.isEmpty()) subParts << t->sourceMetadata;
    subParts << (t->lastPlayed.isEmpty() ? "Never played" : ("Last played: " + t->lastPlayed));
    if (!t->createdAt.isEmpty()) subParts << ("Created: " + t->createdAt.left(10));
    if (!t->worlds.isEmpty()) subParts << QString("%1 world%2").arg(t->worlds.size()).arg(t->worlds.size() == 1 ? "" : "s");
    if (!t->resourcePacks.isEmpty()) subParts << QString("%1 resource pack%2").arg(t->resourcePacks.size()).arg(t->resourcePacks.size() == 1 ? "" : "s");
    if (!t->shaderPacks.isEmpty()) subParts << QString("%1 shader%2").arg(t->shaderPacks.size()).arg(t->shaderPacks.size() == 1 ? "" : "s");
    m_subMetaLbl->setText(subParts.join("  •  "));

    m_profileList->blockSignals(true);
    for (int i = 0; i < m_profileList->count(); ++i) {
        if (m_profileList->item(i)->data(Qt::UserRole).toString() == t->id) {
            m_profileList->setCurrentRow(i);
            break;
        }
    }
    m_profileList->blockSignals(false);
}

void HomePlayPage::showProfileContextMenu(const QString& profileId, const QPoint& globalPos) {
    const auto* t = m_state->findTarget(profileId);
    if (!t) return;
    const LaunchTarget copy = *t;

    QMenu menu(this);
    menu.addAction("Edit...", [this, profileId]() { openEditDialog(profileId, 0); });
    menu.addAction("Rename...", [this, profileId]() { openRenameDialog(profileId); });

    auto* iconMenu = menu.addMenu("Change Icon");
    iconMenu->addAction("Choose Local Image File...", [this, profileId]() { chooseCustomIconImage(profileId); });
    iconMenu->addAction("Restore Default Icon", [this, profileId, copy]() {
        m_state->setTargetIcon(profileId, loaderName(copy.loader).toLower(), "");
    });
    iconMenu->addSeparator();
    for (const QString& key : QStringList{"sakura", "emerald", "cube", "vanilla", "fabric", "forge", "neoforge"}) {
        iconMenu->addAction(key, [this, profileId, key]() {
            m_state->setTargetIcon(profileId, key, "");
        });
    }

    auto* coverMenu = menu.addMenu("Change Cover Image");
    coverMenu->addAction("Choose Local Image File...", [this, profileId]() { chooseCustomCoverImage(profileId); });
    coverMenu->addAction("Restore Default Cover", [this, profileId]() {
        m_state->setTargetCover(profileId, "vanilla_plains", "");
    });
    coverMenu->addSeparator();
    for (const QString& key : IconFactory::availableCoverKeys()) {
        coverMenu->addAction(IconFactory::coverDisplayName(key), [this, profileId, key]() {
            m_state->setTargetCover(profileId, key, "");
        });
    }

    menu.addSeparator();
    menu.addAction("Duplicate", [this, profileId]() {
        QString err;
        if (m_state->duplicateInstance(profileId, "", &err).isEmpty()) {
            QMessageBox::warning(this, "Duplicate Failed", err);
        }
    });
    menu.addAction("Open Profile Folder", [this, profileId]() { openProfileFolder(profileId); });
    menu.addAction("Verify / Repair Minecraft Files", [this, profileId]() {
        QString err;
        if (!m_state->startVerifyOrRepair(profileId, &err)) {
            QMessageBox::warning(this, "Verify / Repair", err);
        }
    });
    menu.addAction("View Game Logs...", [this, profileId]() { openEditDialog(profileId, 10); });
    menu.addAction("Create Local Server...", [this, copy]() {
        CreateServerWizard wiz(m_state, 2, copy.name, this);
        wiz.exec();
    });
    menu.addAction("Export Profile...", [this, profileId]() {
        ProfileExportDialog dlg(m_state, profileId, this);
        dlg.exec();
    });
    menu.addAction("Create Backup...", [this, copy]() {
        BackupCreateRequest req;
        req.scope = BackupScope::ClientProfile;
        req.targetId = copy.id;
        req.triggerReason = "manual";
        const auto res = m_state->backupService().createBackupSync(req);
        if (res.ok) {
            QMessageBox::information(
                this, "Backup Created",
                QString("Created verified backup for '%1'.\n\nArchive:\n%2\nSize: %3")
                    .arg(copy.name, res.record.archivePath, TaskManager::formatBytes(res.record.sizeBytes)));
        } else {
            QMessageBox::warning(this, "Backup Failed", res.errorMessage);
        }
    });

    menu.addSeparator();
    menu.addAction("Delete Profile...", [this, profileId]() { confirmAndDeleteProfile(profileId); });

    menu.exec(globalPos);
}

void HomePlayPage::openEditDialog(const QString& profileId, int section) {
    m_state->profileRepository().refreshDiskContent(profileId);
    InstanceVersionEditorDialog dlg(m_state, profileId, section, this);
    dlg.exec();
}

void HomePlayPage::openRenameDialog(const QString& profileId) {
    const auto* t = m_state->findTarget(profileId);
    if (!t) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, "Rename Profile", "Profile name:", QLineEdit::Normal, t->name, &ok);
    if (ok && !name.trimmed().isEmpty()) {
        QString err;
        if (!m_state->renameTarget(profileId, name, &err)) {
            QMessageBox::warning(this, "Rename Failed", err);
        }
    }
}

void HomePlayPage::chooseCustomIconImage(const QString& profileId) {
    const QString path = QFileDialog::getOpenFileName(this, "Choose Profile Icon", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
    if (path.isEmpty()) return;
    QString err;
    const QString managed = ProfileMediaManager::importIconImage(m_state->dataPaths(), profileId, path, &err);
    if (managed.isEmpty()) {
        QMessageBox::warning(this, "Invalid Icon Image", err);
        return;
    }
    if (!m_state->setTargetIcon(profileId, "", managed, &err)) {
        QMessageBox::warning(this, "Could Not Save Icon", err);
    }
}

void HomePlayPage::chooseCustomCoverImage(const QString& profileId) {
    const QString path = QFileDialog::getOpenFileName(this, "Choose Profile Cover Image", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
    if (path.isEmpty()) return;
    QString err;
    const QString managed = ProfileMediaManager::importCoverImage(m_state->dataPaths(), profileId, path, &err);
    if (managed.isEmpty()) {
        QMessageBox::warning(this, "Invalid Cover Image", err);
        return;
    }
    if (!m_state->setTargetCover(profileId, "", managed, &err)) {
        QMessageBox::warning(this, "Could Not Save Cover", err);
    }
}

void HomePlayPage::openProfileFolder(const QString& profileId) {
    const auto* t = m_state->findTarget(profileId);
    if (!t || t->gameDir.isEmpty()) return;
    if (!DataPaths::isPathStrictlyInside(m_state->dataPaths().profilesDir(), t->installPath)) {
        QMessageBox::warning(this, "Unsafe Path", "Refused to open path outside managed profiles directory.");
        return;
    }
    const auto res = DirectoryOpener::openDirectory(t->gameDir, true);
    if (!res.ok) {
        QMessageBox::warning(this, "Unable to Open Profile Folder", res.errorMessage);
    } else {
        m_state->addLog(LogSeverity::Info, "Launcher",
                        QString("Opened profile folder '%1' via %2.").arg(t->gameDir, res.methodUsed));
    }
}

void HomePlayPage::confirmAndDeleteProfile(const QString& profileId) {
    const auto* t = m_state->findTarget(profileId);
    if (!t) return;

    QDialog dlg(this);
    dlg.setWindowTitle("Delete Profile — Confirmation");
    dlg.resize(480, 220);

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(10);

    auto* title = new QLabel(QString("<b>Delete profile '%1'?</b>").arg(t->name), &dlg);
    auto* desc = new QLabel(
        QString("This removes '%1' (%2 • %3) from hikoLauncher's database.\n"
                "By default, local game files on disk are kept unless you check the box below.")
            .arg(t->name, t->mcVersion, loaderName(t->loader)),
        &dlg);
    desc->setWordWrap(true);
    desc->setObjectName("SecondaryText");

    auto* deleteFilesChk = new QCheckBox("Also permanently delete isolated local profile files on disk", &dlg);
    deleteFilesChk->setChecked(false);

    auto* pathLbl = new QLabel("Managed directory: " + t->installPath, &dlg);
    pathLbl->setObjectName("MutedText");
    pathLbl->setWordWrap(true);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", &dlg);
    auto* delBtn = new QPushButton("Delete Profile", &dlg);
    delBtn->setObjectName("DangerBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(delBtn);

    lay->addWidget(title);
    lay->addWidget(desc);
    lay->addWidget(deleteFilesChk);
    lay->addWidget(pathLbl);
    lay->addStretch();
    lay->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(delBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    if (dlg.exec() == QDialog::Accepted) {
        QString err;
        if (!m_state->removeTarget(profileId, deleteFilesChk->isChecked(), &err)) {
            QMessageBox::warning(this, "Delete Failed", err);
        }
    }
}

} // namespace hiko
