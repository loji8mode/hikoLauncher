#include "HomePlayPage.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/CreateServerWizard.h"
#include "../dialogs/InstanceVersionEditorDialog.h"
#include "../dialogs/SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QSplitter>
#include <QVBoxLayout>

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

// Responsive cover banner widget that smoothly repaints the selected profile cover on resize.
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
    root->setSpacing(0);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(10);

    // ================= Left Region: Unified Profile Library =================
    auto* leftPanel = new QFrame(splitter);
    leftPanel->setObjectName("Card");
    leftPanel->setMinimumWidth(310);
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
    addBtn->setToolTip("Create custom profile, install Minecraft version, duplicate, or import modpack");
    searchRow->addWidget(m_searchEdit, 1);
    searchRow->addWidget(addBtn);
    leftLay->addLayout(searchRow);

    // Filter chips: All | Versions | Custom | Modpacks
    auto* filterRow = new QHBoxLayout();
    filterRow->setSpacing(5);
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

    // ================= Right Region: Selected Profile Cover Preview =================
    auto* rightPanel = new QFrame(splitter);
    rightPanel->setObjectName("Card");
    rightPanel->setMinimumWidth(420);
    auto* rightLay = new QVBoxLayout(rightPanel);
    rightLay->setContentsMargins(16, 16, 16, 16);
    rightLay->setSpacing(14);

    // Large Cover Image Banner
    m_coverBanner = new ProfileCoverBanner(rightPanel);
    rightLay->addWidget(m_coverBanner, 3);

    // Profile Identity + Edit Action Row
    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);

    auto* nameBlock = new QVBoxLayout();
    nameBlock->setSpacing(4);
    auto* nameLine = new QHBoxLayout();
    nameLine->setSpacing(8);
    m_nameLbl = new QLabel(rightPanel);
    m_nameLbl->setObjectName("HeroTitle");
    m_originBadge = new Badge("Custom", BadgeTone::Pink, rightPanel);
    m_statusBadge = new Badge("Installed", BadgeTone::Green, rightPanel);
    nameLine->addWidget(m_nameLbl);
    nameLine->addWidget(m_originBadge);
    nameLine->addWidget(m_statusBadge);
    nameLine->addStretch();

    m_subMetaLbl = new QLabel(rightPanel);
    m_subMetaLbl->setObjectName("SecondaryText");
    m_subMetaLbl->setWordWrap(true);
    nameBlock->addLayout(nameLine);
    nameBlock->addWidget(m_subMetaLbl);
    titleRow->addLayout(nameBlock, 1);

    m_editBtn = new QPushButton("Edit", rightPanel);
    m_editBtn->setObjectName("PinkBtn");
    m_editBtn->setMinimumWidth(86);
    m_editBtn->setCursor(Qt::PointingHandCursor);

    m_moreBtn = new QPushButton("⋯", rightPanel);
    m_moreBtn->setObjectName("MiniBtn");
    m_moreBtn->setFixedSize(36, 32);
    m_moreBtn->setToolTip("More profile actions (Rename, Cover, Duplicate, Export, Backup, Local Server, Delete)");
    m_moreBtn->setCursor(Qt::PointingHandCursor);

    titleRow->addWidget(m_editBtn, 0, Qt::AlignTop);
    titleRow->addWidget(m_moreBtn, 0, Qt::AlignTop);
    rightLay->addLayout(titleRow);

    // Compact 4-column Metadata Grid (MC Version, Loader, Mods, Installation Status)
    auto* specGrid = new QGridLayout();
    specGrid->setHorizontalSpacing(10);
    specGrid->setVerticalSpacing(6);

    auto makeSpecBox = [&](const QString& title, QLabel** valOut) {
        auto* box = new QFrame(rightPanel);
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
    specGrid->addWidget(makeSpecBox("Installed Mods", &m_modsValLbl), 0, 2);
    specGrid->addWidget(makeSpecBox("Status", &m_installValLbl), 0, 3);
    rightLay->addLayout(specGrid);

    splitter->addWidget(rightPanel);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 6);
    splitter->setSizes({380, 620});

    root->addWidget(splitter, 1);

    // Connections
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        CreateInstanceDialog dlg(m_state, "", this);
        dlg.exec();
    });
    connect(m_searchEdit, &QLineEdit::textChanged, this, &HomePlayPage::rebuildLibrary);
    connect(m_filterGroup, &QButtonGroup::idClicked, this, [this](int) { rebuildLibrary(); });

    connect(m_profileList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* cur, QListWidgetItem*) {
        if (!cur) return;
        const QString id = cur->data(Qt::UserRole).toString();
        if (!id.isEmpty() && id != m_state->selectedTargetId()) {
            m_state->setSelectedTarget(id);
        }
    });
    connect(m_profileList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (item) openEditDialog(item->data(Qt::UserRole).toString(), 0);
    });
    connect(m_profileList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (auto* item = m_profileList->itemAt(pos)) {
            const QString id = item->data(Qt::UserRole).toString();
            m_state->setSelectedTarget(id);
            showProfileContextMenu(id, m_profileList->viewport()->mapToGlobal(pos));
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
    connect(m_state, &AppState::launchStateChanged, this, &HomePlayPage::refreshPreview);

    rebuildLibrary();
    refreshPreview();
}

void HomePlayPage::rebuildLibrary() {
    m_profileList->blockSignals(true);
    m_profileList->clear();

    const QString query = m_searchEdit->text().trimmed();
    const int filterId = m_filterGroup->checkedId(); // 0=All, 1=Versions, 2=Custom, 3=Modpacks
    const QString selectedId = m_state->selectedTargetId();

    int count = 0;
    QListWidgetItem* selectedRow = nullptr;

    for (const auto& t : m_state->targets()) {
        if (filterId == 1 && t.origin != ProfileOrigin::StandardVersion) continue;
        if (filterId == 2 && t.origin != ProfileOrigin::CustomProfile) continue;
        if (filterId == 3 && t.origin != ProfileOrigin::Modpack) continue;

        if (!query.isEmpty()) {
            const QString hay = t.name + " " + t.mcVersion + " " + loaderName(t.loader) + " " + profileOriginName(t.origin);
            if (!hay.contains(query, Qt::CaseInsensitive)) continue;
        }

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

        if (t.running) {
            rl->addWidget(new Badge("Running", BadgeTone::Pink, row));
        } else if (!t.installed) {
            rl->addWidget(new Badge("Install", BadgeTone::Warning, row));
        } else if (t.origin == ProfileOrigin::Modpack) {
            rl->addWidget(new Badge("Modpack", BadgeTone::Pink, row));
        } else if (t.origin == ProfileOrigin::CustomProfile) {
            rl->addWidget(new Badge("Custom", BadgeTone::Green, row));
        }

        const int vw = qMax(240, m_profileList->viewport()->width());
        row->setFixedWidth(vw);
        item->setSizeHint(QSize(vw, 54));
        m_profileList->addItem(item);
        m_profileList->setItemWidget(item, row);
        if (t.id == selectedId) selectedRow = item;
        ++count;
    }

    if (selectedRow) {
        m_profileList->setCurrentItem(selectedRow);
    }
    m_countLbl->setText(QString("%1").arg(count));
    m_profileList->blockSignals(false);
    refreshPreview();
}

void HomePlayPage::refreshPreview() {
    const auto* t = m_state->selectedTarget();
    if (!t) return;

    m_coverBanner->setProfile(*t);
    m_nameLbl->setText(t->name);

    const BadgeTone originTone = (t->origin == ProfileOrigin::Modpack)
                                     ? BadgeTone::Pink
                                     : (t->origin == ProfileOrigin::CustomProfile ? BadgeTone::Info : BadgeTone::Neutral);
    static_cast<Badge*>(m_originBadge)->setBadge(profileOriginName(t->origin), originTone);

    if (t->running) {
        static_cast<Badge*>(m_statusBadge)->setBadge("Running (Mock)", BadgeTone::Pink);
    } else if (t->installed) {
        static_cast<Badge*>(m_statusBadge)->setBadge("Installed", BadgeTone::Green);
    } else {
        static_cast<Badge*>(m_statusBadge)->setBadge("Not Installed", BadgeTone::Warning);
    }

    m_verValLbl->setText(t->mcVersion);
    const QString loaderStr = t->loaderVersion.isEmpty()
                                  ? loaderName(t->loader)
                                  : QString("%1 %2").arg(loaderName(t->loader), t->loaderVersion);
    m_loaderValLbl->setText(loaderStr);
    m_modsValLbl->setText(t->mods.isEmpty() ? "None" : QString("%1 mod%2").arg(t->mods.size()).arg(t->mods.size() == 1 ? "" : "s"));
    m_installValLbl->setText(t->installed ? QString("Installed (%1)").arg(t->sizeText) : "Ready to Install");

    QStringList subParts;
    if (!t->sourceMetadata.isEmpty()) subParts << t->sourceMetadata;
    if (!t->lastPlayed.isEmpty()) subParts << ("Last played: " + t->lastPlayed);
    if (!t->shaderPacks.isEmpty()) subParts << QString("%1 shader%2").arg(t->shaderPacks.size()).arg(t->shaderPacks.size() == 1 ? "" : "s");
    if (!t->worlds.isEmpty()) subParts << QString("%1 world%2").arg(t->worlds.size()).arg(t->worlds.size() == 1 ? "" : "s");
    m_subMetaLbl->setText(subParts.join("  •  "));

    // Keep list highlight synced if selected target changed from outside (e.g., new modpack from Browse)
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
    menu.addAction("Change Icon...", [this, profileId]() { openIconPickerDialog(profileId); });

    auto* coverMenu = menu.addMenu("Change Cover Image");
    coverMenu->addAction("Choose Local Image File...", [this, profileId]() { chooseCustomCoverImage(profileId); });
    coverMenu->addSeparator();
    for (const QString& key : IconFactory::availableCoverKeys()) {
        coverMenu->addAction(IconFactory::coverDisplayName(key), [this, profileId, key]() {
            m_state->setTargetCover(profileId, key, "");
        });
    }

    menu.addSeparator();
    menu.addAction("Duplicate", [this, profileId]() { m_state->duplicateInstance(profileId); });
    menu.addAction("Export...", [this, copy]() {
        QMessageBox::information(this, "Export Profile (Mock)",
                                 QString("Would export '%1' as a portable .mrpack / .zip archive.").arg(copy.name));
    });
    menu.addAction("Backup...", [this, copy]() {
        CreateBackupDialog dlg(m_state, copy.name, this);
        if (dlg.exec() == QDialog::Accepted) m_state->addBackup(dlg.createdBackup());
    });
    menu.addAction("Open Folder", [this, copy]() {
        QMessageBox::information(this, "Profile Folder (Mock)", "Isolated profile path:\n" + copy.installPath);
    });
    menu.addAction("Create Local Server...", [this, copy]() {
        CreateServerWizard wiz(m_state, 2, copy.name, this);
        wiz.exec();
    });

    menu.addSeparator();
    const QString delLabel = (copy.origin == ProfileOrigin::StandardVersion) ? "Uninstall Version" : "Delete Profile";
    menu.addAction(delLabel, [this, profileId, copy, delLabel]() {
        if (QMessageBox::warning(this, delLabel + " (Mock)",
                                 QString("Proceed to %1 '%2'?").arg(delLabel.toLower(), copy.name),
                                 QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
            m_state->removeTarget(profileId);
        }
    });

    menu.exec(globalPos);
}

void HomePlayPage::openEditDialog(const QString& profileId, int section) {
    InstanceVersionEditorDialog dlg(m_state, profileId, section, this);
    dlg.exec();
}

void HomePlayPage::openRenameDialog(const QString& profileId) {
    const auto* t = m_state->findTarget(profileId);
    if (!t) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, "Rename Profile", "Profile name:", QLineEdit::Normal, t->name, &ok);
    if (ok && !name.trimmed().isEmpty()) {
        m_state->renameTarget(profileId, name);
    }
}

void HomePlayPage::openIconPickerDialog(const QString& profileId) {
    const auto* t = m_state->findTarget(profileId);
    if (!t) return;
    const QStringList icons = {"sakura", "emerald", "cube", "fabric", "forge", "neoforge", "vanilla"};
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, "Change Profile Icon", "Select icon:",
                                                 icons, qMax(0, icons.indexOf(t->iconKey)), false, &ok);
    if (ok && !chosen.isEmpty()) {
        m_state->setTargetIcon(profileId, chosen);
    }
}

void HomePlayPage::chooseCustomCoverImage(const QString& profileId) {
    const QString path = QFileDialog::getOpenFileName(this, "Choose Cover Image", "", "Images (*.png *.jpg *.jpeg *.webp)");
    if (!path.isEmpty()) {
        m_state->setTargetCover(profileId, "", path);
    }
}

} // namespace hiko
