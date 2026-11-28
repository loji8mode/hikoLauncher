#include "BackupsPage.h"
#include "../dialogs/SystemDialogs.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace hiko {

BackupsPage::BackupsPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(12);

    auto* top = new QHBoxLayout();
    top->setSpacing(8);

    auto* createBtn = new QPushButton("+ Create Backup", this);
    createBtn->setObjectName("PrimaryBtn");
    auto* restoreBtn = new QPushButton("Restore Preview...", this);
    restoreBtn->setObjectName("PinkBtn");
    auto* detailsBtn = new QPushButton("Details", this);
    auto* exportBtn = new QPushButton("Export", this);
    auto* openDirBtn = new QPushButton("Open Backup Folder", this);
    auto* delBtn = new QPushButton("Delete", this);
    delBtn->setObjectName("DangerBtn");

    m_typeFilter = new QComboBox(this);
    m_typeFilter->addItems({"All Categories", "Instance", "World", "Local Server", "Launcher Config"});

    top->addWidget(createBtn);
    top->addWidget(restoreBtn);
    top->addWidget(detailsBtn);
    top->addWidget(exportBtn);
    top->addWidget(openDirBtn);
    top->addWidget(delBtn);
    top->addStretch();
    top->addWidget(m_typeFilter);
    lay->addLayout(top);

    auto* policyBanner = new QFrame(this);
    policyBanner->setObjectName("Card");
    auto* pl = new QHBoxLayout(policyBanner);
    pl->setContentsMargins(12, 8, 12, 8);
    m_policySummary = new QLabel(policyBanner);
    m_policySummary->setObjectName("SecondaryText");
    pl->addWidget(m_policySummary, 1);
    lay->addWidget(policyBanner);

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({"Backup Name", "Category", "Target", "Created", "Size", "Mode"});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    lay->addWidget(m_table, 1);

    connect(m_typeFilter, &QComboBox::currentIndexChanged, this, &BackupsPage::rebuildTable);
    connect(createBtn, &QPushButton::clicked, this, [this]() {
        CreateBackupDialog dlg(m_state, "", this);
        if (dlg.exec() == QDialog::Accepted) m_state->addBackup(dlg.createdBackup());
    });
    connect(restoreBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* b = selectedBackup()) {
            BackupRestoreDialog dlg(*b, this);
            if (dlg.exec() == QDialog::Accepted) {
                m_state->addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Confirmed simulated restore of '%1'.").arg(b->name));
                QMessageBox::information(this, "Restore Completed (Mock)", "Simulated restoration finished. No real files were overwritten.");
            }
        }
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* b = selectedBackup()) {
            QMessageBox::information(
                this, "Backup Details — " + b->name,
                QString("Category: %1\nTarget: %2\nCreated: %3\nSize: %4\nTrigger: %5\nPath: %6\n\nNotes:\n%7")
                    .arg(b->targetType, b->targetName, b->createdAt, b->sizeText,
                         b->automatic ? "Automatic" : "Manual", b->filePath, b->notes));
        }
    });
    connect(exportBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* b = selectedBackup()) {
            QMessageBox::information(this, "Export Backup (Mock)", "Would copy backup archive '" + b->name + "' to a user-selected directory.");
        }
    });
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Backup Folder (Mock)", m_state->settings().backupDir);
    });
    connect(delBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* b = selectedBackup()) {
            if (QMessageBox::question(this, "Delete Backup (Mock)", "Delete mock backup '" + b->name + "'?") == QMessageBox::Yes) {
                m_state->removeBackup(b->id);
            }
        }
    });

    connect(m_state, &AppState::backupsChanged, this, &BackupsPage::rebuildTable);
    connect(m_state, &AppState::settingsChanged, this, &BackupsPage::rebuildTable);
    rebuildTable();
}

const BackupItem* BackupsPage::selectedBackup() const {
    const int r = m_table->currentRow();
    if (r < 0) return nullptr;
    const QString id = m_table->item(r, 0)->data(Qt::UserRole).toString();
    for (const auto& b : m_state->backups()) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

void BackupsPage::rebuildTable() {
    const auto& s = m_state->settings();
    m_policySummary->setText(
        QString("Backup Directory: %1  •  Retention Policy: Keep last %2 backups  •  Auto-backup before updates: %3")
            .arg(s.backupDir).arg(s.backupRetentionCount)
            .arg(s.autoBackupBeforeUpdate ? "Enabled" : "Disabled"));

    const QString filter = m_typeFilter->currentText();
    QVector<BackupItem> list;
    for (const auto& b : m_state->backups()) {
        if (filter != "All Categories" && b.targetType != filter) continue;
        list.push_back(b);
    }

    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto& b = list[i];
        auto* it = new QTableWidgetItem(b.name);
        it->setData(Qt::UserRole, b.id);
        m_table->setItem(i, 0, it);
        m_table->setItem(i, 1, new QTableWidgetItem(b.targetType));
        m_table->setItem(i, 2, new QTableWidgetItem(b.targetName));
        m_table->setItem(i, 3, new QTableWidgetItem(b.createdAt));
        m_table->setItem(i, 4, new QTableWidgetItem(b.sizeText));
        m_table->setItem(i, 5, new QTableWidgetItem(b.automatic ? "Automatic" : "Manual"));
    }
    m_table->resizeColumnsToContents();
    if (!list.isEmpty() && m_table->currentRow() < 0) m_table->selectRow(0);
}

} // namespace hiko
