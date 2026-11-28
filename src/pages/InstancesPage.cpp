#include "InstancesPage.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/CreateServerWizard.h"
#include "../dialogs/InstanceVersionEditorDialog.h"
#include "../dialogs/SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>

namespace hiko {

InstancesPage::InstancesPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(12);

    // Top Actions & Filters
    auto* top = new QHBoxLayout();
    top->setSpacing(8);

    auto* createBtn = new QPushButton("+ Create Instance", this);
    createBtn->setObjectName("PrimaryBtn");
    auto* importBtn = new QPushButton("Import Instance", this);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("Search instances...");
    m_search->setClearButtonEnabled(true);

    m_groupFilter = new QComboBox(this);
    m_groupFilter->addItems({"All Groups", "Survival", "Modpacks", "Testing", "Creative", "General"});

    m_loaderFilter = new QComboBox(this);
    m_loaderFilter->addItems({"All Loaders", "Vanilla", "Fabric", "Forge", "NeoForge"});

    m_sortCombo = new QComboBox(this);
    m_sortCombo->addItems({"Sort: Name", "Sort: MC Version", "Sort: Mods Count", "Sort: Group"});

    m_gridBtn = new QPushButton("Grid", this);
    m_gridBtn->setObjectName("FilterChip");
    m_gridBtn->setCheckable(true);
    m_gridBtn->setChecked(true);
    m_listBtn = new QPushButton("List", this);
    m_listBtn->setObjectName("FilterChip");
    m_listBtn->setCheckable(true);

    top->addWidget(createBtn);
    top->addWidget(importBtn);
    top->addWidget(m_search, 1);
    top->addWidget(m_groupFilter);
    top->addWidget(m_loaderFilter);
    top->addWidget(m_sortCombo);
    top->addWidget(m_gridBtn);
    top->addWidget(m_listBtn);
    lay->addLayout(top);

    m_viewStack = new QStackedWidget(this);

    // Grid View
    auto* scroll = new QScrollArea(m_viewStack);
    scroll->setWidgetResizable(true);
    m_gridContainer = new QWidget(scroll);
    m_gridLay = new QGridLayout(m_gridContainer);
    m_gridLay->setContentsMargins(0, 0, 4, 0);
    m_gridLay->setSpacing(12);
    m_gridLay->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    scroll->setWidget(m_gridContainer);
    m_viewStack->addWidget(scroll);

    // List View
    m_listTable = new QTableWidget(0, 7, m_viewStack);
    m_listTable->setHorizontalHeaderLabels({"Instance", "Group", "MC Version", "Loader", "Mods", "Last Played", "Status / Size"});
    m_listTable->horizontalHeader()->setStretchLastSection(true);
    m_listTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_listTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_listTable->setAlternatingRowColors(true);
    m_listTable->setContextMenuPolicy(Qt::CustomContextMenu);
    m_viewStack->addWidget(m_listTable);

    lay->addWidget(m_viewStack, 1);

    connect(createBtn, &QPushButton::clicked, this, [this]() {
        CreateInstanceDialog dlg(m_state, "", this);
        dlg.exec();
    });
    connect(importBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Import Instance Archive (Mock)", "", "Modpacks & Instances (*.mrpack *.zip)");
        if (!p.isEmpty()) {
            LaunchTarget inst;
            inst.name = p.section('/', -1).section('.', 0, 0);
            inst.isInstance = true;
            inst.mcVersion = "1.21.4";
            inst.loader = LoaderType::Fabric;
            inst.loaderVersion = "0.16.10";
            inst.installed = true;
            inst.groupName = "Modpacks";
            inst.iconKey = "emerald";
            inst.sizeText = "280 MB (Imported Mock)";
            inst.lastPlayed = "Never";
            m_state->addInstance(inst);
        }
    });

    connect(m_gridBtn, &QPushButton::clicked, this, [this]() {
        m_gridBtn->setChecked(true);
        m_listBtn->setChecked(false);
        m_viewStack->setCurrentIndex(0);
    });
    connect(m_listBtn, &QPushButton::clicked, this, [this]() {
        m_listBtn->setChecked(true);
        m_gridBtn->setChecked(false);
        m_viewStack->setCurrentIndex(1);
    });

    connect(m_search, &QLineEdit::textChanged, this, &InstancesPage::rebuildView);
    connect(m_groupFilter, &QComboBox::currentIndexChanged, this, &InstancesPage::rebuildView);
    connect(m_loaderFilter, &QComboBox::currentIndexChanged, this, &InstancesPage::rebuildView);
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, &InstancesPage::rebuildView);

    connect(m_listTable, &QTableWidget::cellDoubleClicked, this, [this](int r, int) {
        if (auto* it = m_listTable->item(r, 0)) {
            InstanceVersionEditorDialog dlg(m_state, it->data(Qt::UserRole).toString(), 0, this);
            dlg.exec();
        }
    });
    connect(m_listTable, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const int r = m_listTable->currentRow();
        if (r >= 0) {
            if (auto* it = m_listTable->item(r, 0)) {
                showInstanceMenu(it->data(Qt::UserRole).toString(), m_listTable->viewport()->mapToGlobal(pos));
            }
        }
    });

    connect(m_state, &AppState::targetsChanged, this, &InstancesPage::rebuildView);
    connect(m_state, &AppState::selectionChanged, this, &InstancesPage::rebuildView);

    rebuildView();
}

void InstancesPage::showInstanceMenu(const QString& targetId, const QPoint& globalPos) {
    auto* t = m_state->findTarget(targetId);
    if (!t) return;

    QMenu menu(this);
    menu.addAction("Launch (Mock)", [this, targetId]() {
        m_state->setSelectedTarget(targetId);
        m_state->startMockLaunch();
    });
    menu.addAction("Select as Active Target", [this, targetId]() { m_state->setSelectedTarget(targetId); });
    menu.addAction("Edit Instance...", [this, targetId]() {
        InstanceVersionEditorDialog dlg(m_state, targetId, 0, this);
        dlg.exec();
    });
    menu.addSeparator();
    menu.addAction("Rename...", [this, targetId]() {
        if (auto* x = m_state->findTarget(targetId)) {
            bool ok = false;
            const QString n = QInputDialog::getText(this, "Rename Instance", "New name:", QLineEdit::Normal, x->name, &ok);
            if (ok && !n.trimmed().isEmpty()) { x->name = n.trimmed(); m_state->updateTarget(*x); }
        }
    });
    menu.addAction("Change Icon...", [this, targetId]() {
        if (auto* x = m_state->findTarget(targetId)) {
            bool ok = false;
            const QStringList icons = {"sakura", "emerald", "cube", "fabric", "forge", "neoforge", "vanilla"};
            const QString chosen = QInputDialog::getItem(this, "Change Instance Icon", "Select icon:", icons, 0, false, &ok);
            if (ok) { x->iconKey = chosen; m_state->updateTarget(*x); }
        }
    });
    menu.addAction("Duplicate Instance", [this, targetId]() { m_state->duplicateInstance(targetId); });
    menu.addAction("Export Instance (Mock)...", [this, t]() {
        QMessageBox::information(this, "Export Instance (Mock)", QString("Would export '%1' as a portable .mrpack / .zip archive.").arg(t->name));
    });
    menu.addAction("Repair / Verify (Mock)", [this, t]() {
        QMessageBox::information(this, "Repair Instance (Mock)", QString("Simulated verification for '%1' completed cleanly.").arg(t->name));
    });
    menu.addAction("Create Backup...", [this, t]() {
        CreateBackupDialog dlg(m_state, t->name, this);
        if (dlg.exec() == QDialog::Accepted) m_state->addBackup(dlg.createdBackup());
    });
    menu.addAction("Open Instance Folder (Mock)", [this, t]() {
        QMessageBox::information(this, "Instance Folder", t->installPath);
    });
    menu.addSeparator();
    menu.addAction("Create Local Server From Instance...", [this, t]() {
        CreateServerWizard wiz(m_state, 2, t->name, this);
        wiz.exec();
    });
    menu.addSeparator();
    menu.addAction("Delete Instance", [this, targetId, t]() {
        if (QMessageBox::warning(this, "Delete Instance (Mock)",
                                 QString("Remove mock instance '%1' from hikoLauncher?").arg(t->name),
                                 QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
            m_state->removeTarget(targetId);
        }
    });
    menu.exec(globalPos);
}

void InstancesPage::rebuildView() {
    const QString q = m_search->text().trimmed();
    const QString grp = m_groupFilter->currentText();
    const QString ldr = m_loaderFilter->currentText();

    QVector<LaunchTarget> list;
    for (const auto& t : m_state->targets()) {
        if (!t.isInstance) continue;
        if (grp != "All Groups" && t.groupName != grp) continue;
        if (ldr != "All Loaders" && loaderName(t.loader) != ldr) continue;
        if (!q.isEmpty()) {
            const QString hay = t.name + " " + t.mcVersion + " " + loaderName(t.loader) + " " + t.groupName;
            if (!hay.contains(q, Qt::CaseInsensitive)) continue;
        }
        list.push_back(t);
    }

    const int sIdx = m_sortCombo->currentIndex();
    std::sort(list.begin(), list.end(), [sIdx](const LaunchTarget& a, const LaunchTarget& b) {
        if (sIdx == 1) return a.mcVersion > b.mcVersion;
        if (sIdx == 2) return a.mods.size() > b.mods.size();
        if (sIdx == 3) return a.groupName < b.groupName;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    // Clear Grid
    while (QLayoutItem* item = m_gridLay->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    const int cols = 2;
    for (int i = 0; i < list.size(); ++i) {
        const auto& t = list[i];
        auto* card = new QFrame(m_gridContainer);
        card->setObjectName(t.id == m_state->selectedTargetId() ? "SelectedCard" : "Card");
        card->setContextMenuPolicy(Qt::CustomContextMenu);
        const QString tid = t.id;
        connect(card, &QFrame::customContextMenuRequested, this, [this, card, tid](const QPoint& p) {
            showInstanceMenu(tid, card->mapToGlobal(p));
        });

        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(14, 12, 14, 12);
        cl->setSpacing(9);

        auto* top = new QHBoxLayout();
        top->setSpacing(10);
        auto* icon = new QLabel(card);
        icon->setPixmap(IconFactory::targetIcon(t, 44));
        top->addWidget(icon);

        auto* titleCol = new QVBoxLayout();
        titleCol->setSpacing(2);
        auto* nameLbl = new QLabel(t.name, card);
        nameLbl->setObjectName("SectionTitle");
        auto* verLbl = new QLabel(
            QString("MC %1  •  %2%3")
                .arg(t.mcVersion, loaderName(t.loader),
                     t.loaderVersion.isEmpty() ? "" : (" " + t.loaderVersion)),
            card);
        verLbl->setObjectName("SecondaryText");
        titleCol->addWidget(nameLbl);
        titleCol->addWidget(verLbl);
        top->addLayout(titleCol, 1);

        top->addWidget(new Badge(t.groupName.isEmpty() ? "General" : t.groupName, BadgeTone::Pink, card), 0, Qt::AlignTop);
        cl->addLayout(top);

        auto* meta = new QLabel(
            QString("Mods: %1  •  Last played: %2  •  Size: %3  •  %4")
                .arg(t.mods.size()).arg(t.lastPlayed, t.sizeText,
                     t.running ? "Running (Mock)" : (t.installed ? "Installed" : "Not Installed")),
            card);
        meta->setObjectName("MutedText");
        meta->setWordWrap(true);
        cl->addWidget(meta);

        // Compact primary buttons + '...' menu for secondary actions (§13)
        auto* btns = new QHBoxLayout();
        btns->setSpacing(6);
        auto* playBtn = new QPushButton(t.installed ? "Launch" : "Install", card);
        playBtn->setObjectName("PrimaryBtn");
        auto* editBtn = new QPushButton("Edit", card);
        auto* moreBtn = new QPushButton("More ▾", card);

        connect(playBtn, &QPushButton::clicked, this, [this, tid]() {
            m_state->setSelectedTarget(tid);
            m_state->startMockLaunch();
        });
        connect(editBtn, &QPushButton::clicked, this, [this, tid]() {
            InstanceVersionEditorDialog dlg(m_state, tid, 0, this);
            dlg.exec();
        });
        connect(moreBtn, &QPushButton::clicked, this, [this, moreBtn, tid]() {
            showInstanceMenu(tid, moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
        });

        btns->addWidget(playBtn);
        btns->addWidget(editBtn);
        btns->addStretch();
        btns->addWidget(moreBtn);
        cl->addLayout(btns);

        m_gridLay->addWidget(card, i / cols, i % cols);
    }

    // Populate List Table
    m_listTable->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto& t = list[i];
        auto* nameIt = new QTableWidgetItem(QIcon(IconFactory::targetIcon(t, 24)), t.name);
        nameIt->setData(Qt::UserRole, t.id);
        m_listTable->setItem(i, 0, nameIt);
        m_listTable->setItem(i, 1, new QTableWidgetItem(t.groupName));
        m_listTable->setItem(i, 2, new QTableWidgetItem(t.mcVersion));
        m_listTable->setItem(i, 3, new QTableWidgetItem(loaderName(t.loader) + " " + t.loaderVersion));
        m_listTable->setItem(i, 4, new QTableWidgetItem(QString::number(t.mods.size())));
        m_listTable->setItem(i, 5, new QTableWidgetItem(t.lastPlayed));
        m_listTable->setItem(i, 6, new QTableWidgetItem((t.installed ? "Installed" : "Not Installed") + QString(" • ") + t.sizeText));
    }
    m_listTable->resizeColumnsToContents();
}

} // namespace hiko
