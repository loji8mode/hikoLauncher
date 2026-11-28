#include "VersionsPage.h"
#include "../dialogs/InstanceVersionEditorDialog.h"
#include "../widgets/IconFactory.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QVBoxLayout>

namespace hiko {

VersionsPage::VersionsPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(12);

    // Filter Row
    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("Search Minecraft versions (1.21.4, Fabric, Forge, NeoForge, Snapshot, Beta)...");
    m_search->setClearButtonEnabled(true);

    m_categoryFilter = new QComboBox(this);
    m_categoryFilter->addItems({"All Categories", "Releases", "Modded", "Snapshots", "Historical"});

    m_loaderFilter = new QComboBox(this);
    m_loaderFilter->addItems({"All Loaders", "Vanilla", "Fabric", "Forge", "NeoForge"});

    m_installedOnly = new QCheckBox("Installed only", this);

    top->addWidget(m_search, 1);
    top->addWidget(m_categoryFilter);
    top->addWidget(m_loaderFilter);
    top->addWidget(m_installedOnly);
    lay->addLayout(top);

    // Action Bar (§12 — clean primary actions + More Actions menu so toolbar never crowds)
    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);
    auto* selectBtn = new QPushButton("Select for Launch", this);
    auto* installBtn = new QPushButton("Install (Mock)", this);
    installBtn->setObjectName("PrimaryBtn");
    auto* launchBtn = new QPushButton("Launch (Mock)", this);
    auto* editBtn = new QPushButton("Edit Version", this);
    editBtn->setObjectName("PinkBtn");
    auto* javaMemBtn = new QPushButton("Java && Memory", this);
    auto* logsBtn = new QPushButton("Logs", this);
    auto* moreBtn = new QPushButton("More Actions ▾", this);
    auto* delBtn = new QPushButton("Uninstall", this);
    delBtn->setObjectName("DangerBtn");

    auto* moreMenu = new QMenu(moreBtn);
    auto* argsAct = moreMenu->addAction("Configure Launch Arguments...");
    auto* repairAct = moreMenu->addAction("Reinstall / Repair (Mock)");
    auto* infoAct = moreMenu->addAction("View Version Information");
    auto* folderAct = moreMenu->addAction("Open Version Folder (Mock)");
    moreBtn->setMenu(moreMenu);

    bar->addWidget(selectBtn);
    bar->addWidget(installBtn);
    bar->addWidget(launchBtn);
    bar->addWidget(editBtn);
    bar->addWidget(javaMemBtn);
    bar->addWidget(logsBtn);
    bar->addWidget(moreBtn);
    bar->addStretch();
    bar->addWidget(delBtn);
    lay->addLayout(bar);

    m_table = new QTableWidget(0, 7, this);
    m_table->setHorizontalHeaderLabels({"Version", "MC Version", "Loader", "Category", "Status", "Released", "Size / Last Played"});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    lay->addWidget(m_table, 1);

    auto* note = new QLabel(
        "Tip: Ordinary installed Minecraft versions have their own Edit dialog (Worlds, Resource Packs, Java, Memory, Launch Arguments, Logs) — right-click any row for quick actions.",
        this);
    note->setObjectName("MutedText");
    lay->addWidget(note);

    // Connections
    connect(m_search, &QLineEdit::textChanged, this, &VersionsPage::rebuildTable);
    connect(m_categoryFilter, &QComboBox::currentIndexChanged, this, &VersionsPage::rebuildTable);
    connect(m_loaderFilter, &QComboBox::currentIndexChanged, this, &VersionsPage::rebuildTable);
    connect(m_installedOnly, &QCheckBox::toggled, this, &VersionsPage::rebuildTable);

    connect(selectBtn, &QPushButton::clicked, this, [this]() {
        const QString id = currentTargetId();
        if (!id.isEmpty()) m_state->setSelectedTarget(id);
    });
    connect(installBtn, &QPushButton::clicked, this, [this]() {
        const QString id = currentTargetId();
        if (!id.isEmpty()) m_state->installTargetMock(id);
    });
    connect(launchBtn, &QPushButton::clicked, this, [this]() {
        const QString id = currentTargetId();
        if (!id.isEmpty()) {
            m_state->setSelectedTarget(id);
            m_state->startMockLaunch();
        }
    });
    connect(editBtn, &QPushButton::clicked, this, [this]() { openEditorForSelected(0); });
    connect(javaMemBtn, &QPushButton::clicked, this, [this]() { openEditorForSelected(8); });
    connect(argsAct, &QAction::triggered, this, [this]() { openEditorForSelected(9); });
    connect(logsBtn, &QPushButton::clicked, this, [this]() { openEditorForSelected(11); });
    connect(repairAct, &QAction::triggered, this, [this]() {
        if (auto* t = m_state->findTarget(currentTargetId())) {
            QMessageBox::information(this, "Repair / Reinstall (Mock)",
                                     QString("Simulated integrity check & repair for '%1' succeeded.").arg(t->name));
        }
    });
    connect(infoAct, &QAction::triggered, this, [this]() {
        if (auto* t = m_state->findTarget(currentTargetId())) {
            QMessageBox::information(
                this, "Version Information — " + t->name,
                QString("Name: %1\nMinecraft Version: %2\nLoader: %3 %4\nCategory: %5\nRelease Date: %6\nInstalled: %7\nDirectory: %8")
                    .arg(t->name, t->mcVersion, loaderName(t->loader), t->loaderVersion,
                         versionCategoryName(t->category), t->releaseDate,
                         t->installed ? "Yes" : "No", t->installPath));
        }
    });
    connect(folderAct, &QAction::triggered, this, [this]() {
        if (auto* t = m_state->findTarget(currentTargetId())) {
            QMessageBox::information(this, "Version Folder (Mock)", t->installPath);
        }
    });
    connect(delBtn, &QPushButton::clicked, this, [this]() {
        const QString id = currentTargetId();
        if (auto* t = m_state->findTarget(id)) {
            if (!t->installed) return;
            if (QMessageBox::question(this, "Uninstall Version (Mock)",
                                      QString("Remove installed mock files for '%1'?").arg(t->name)) == QMessageBox::Yes) {
                m_state->removeTarget(id);
            }
        }
    });

    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) { openEditorForSelected(0); });
    connect(m_table, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (currentTargetId().isEmpty()) return;
        QMenu menu(this);
        menu.addAction("Select for Launch", [this]() { m_state->setSelectedTarget(currentTargetId()); });
        menu.addAction("Install (Mock)", [this]() { m_state->installTargetMock(currentTargetId()); });
        menu.addAction("Launch (Mock)", [this]() { m_state->setSelectedTarget(currentTargetId()); m_state->startMockLaunch(); });
        menu.addSeparator();
        menu.addAction("Edit Version (Worlds, Packs, Settings)...", [this]() { openEditorForSelected(0); });
        menu.addAction("Configure Java & Memory...", [this]() { openEditorForSelected(8); });
        menu.addAction("Configure Launch Arguments...", [this]() { openEditorForSelected(9); });
        menu.addAction("View Logs...", [this]() { openEditorForSelected(11); });
        menu.addSeparator();
        menu.addAction("Reinstall / Repair (Mock)", [this]() {
            QMessageBox::information(this, "Repair (Mock)", "Simulated repair completed.");
        });
        menu.addAction("Open Version Folder (Mock)", [this]() {
            if (auto* t = m_state->findTarget(currentTargetId()))
                QMessageBox::information(this, "Version Folder", t->installPath);
        });
        menu.addAction("Uninstall Installed Version", [this]() { m_state->removeTarget(currentTargetId()); });
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    });

    connect(m_state, &AppState::targetsChanged, this, &VersionsPage::rebuildTable);
    rebuildTable();
}

QString VersionsPage::currentTargetId() const {
    const int r = m_table->currentRow();
    if (r < 0) return {};
    if (auto* it = m_table->item(r, 0)) return it->data(Qt::UserRole).toString();
    return {};
}

void VersionsPage::openEditorForSelected(int section) {
    const QString id = currentTargetId();
    if (id.isEmpty()) return;
    auto* t = m_state->findTarget(id);
    if (!t) return;
    if (!t->installed) {
        if (QMessageBox::question(this, "Version Not Installed",
                                  QString("'%1' is not installed yet. Mark it installed (mock) to open the editor?").arg(t->name)) == QMessageBox::Yes) {
            m_state->installTargetMock(id);
        } else {
            return;
        }
    }
    InstanceVersionEditorDialog dlg(m_state, id, section, this);
    dlg.exec();
}

void VersionsPage::rebuildTable() {
    const QString q = m_search->text().trimmed();
    const int catIdx = m_categoryFilter->currentIndex();
    const QString loaderStr = m_loaderFilter->currentText();
    const bool instOnly = m_installedOnly->isChecked();

    QVector<LaunchTarget> rows;
    for (const auto& t : m_state->targets()) {
        if (t.isInstance) continue; // Ordinary versions catalog
        if (instOnly && !t.installed) continue;
        if (loaderStr != "All Loaders" && loaderName(t.loader) != loaderStr) continue;
        if (catIdx == 1 && t.category != VersionCategory::Release) continue;
        if (catIdx == 2 && t.category != VersionCategory::Modded) continue;
        if (catIdx == 3 && t.category != VersionCategory::Snapshot) continue;
        if (catIdx == 4 && t.category != VersionCategory::Historical) continue;
        if (!q.isEmpty()) {
            const QString hay = t.name + " " + t.mcVersion + " " + loaderName(t.loader);
            if (!hay.contains(q, Qt::CaseInsensitive)) continue;
        }
        rows.push_back(t);
    }

    m_table->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const auto& t = rows[i];
        auto* nameIt = new QTableWidgetItem(QIcon(IconFactory::targetIcon(t, 24)), t.name);
        nameIt->setData(Qt::UserRole, t.id);
        m_table->setItem(i, 0, nameIt);
        m_table->setItem(i, 1, new QTableWidgetItem(t.mcVersion));
        m_table->setItem(i, 2, new QTableWidgetItem(loaderName(t.loader) + (t.loaderVersion.isEmpty() ? "" : (" " + t.loaderVersion))));
        m_table->setItem(i, 3, new QTableWidgetItem(versionCategoryName(t.category)));
        m_table->setItem(i, 4, new QTableWidgetItem(t.installed ? "Installed" : "Available"));
        m_table->setItem(i, 5, new QTableWidgetItem(t.releaseDate));
        m_table->setItem(i, 6, new QTableWidgetItem(t.installed ? (t.sizeText + " • " + t.lastPlayed) : "Ready to install"));
    }
    m_table->resizeColumnsToContents();
    if (rows.size() > 0 && m_table->currentRow() < 0) m_table->selectRow(0);
}

} // namespace hiko
