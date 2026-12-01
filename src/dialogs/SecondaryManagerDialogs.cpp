#include "SecondaryManagerDialogs.h"
#include "../core/DirectoryOpener.h"
#include "SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>

namespace hiko {

// ================= DownloadsManagerDialog =================
DownloadsManagerDialog::DownloadsManagerDialog(AppState* state, QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Downloads & Tasks — hikoLauncher");
    resize(740, 500);

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(10);

    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    m_stateFilter = new QComboBox(this);
    m_stateFilter->addItems({"All Tasks", "Active & Pending", "Paused", "Completed", "Failed"});

    auto* addDemoBtn = new QPushButton("+ Queue Mock Download", this);
    auto* clearBtn = new QPushButton("Clear Completed", this);

    top->addWidget(m_stateFilter);
    top->addStretch();
    top->addWidget(addDemoBtn);
    top->addWidget(clearBtn);
    lay->addLayout(top);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(8);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    lay->addWidget(scroll, 1);

    auto* footer = new QHBoxLayout();
    auto* note = new QLabel("Simulated download queue (real concurrent downloader planned for backend milestone).", this);
    note->setObjectName("MutedText");
    auto* closeBtn = new QPushButton("Close", this);
    footer->addWidget(note, 1);
    footer->addWidget(closeBtn);
    lay->addLayout(footer);

    connect(m_stateFilter, &QComboBox::currentIndexChanged, this, &DownloadsManagerDialog::rebuildTasks);
    connect(clearBtn, &QPushButton::clicked, m_state, &AppState::clearCompletedTasks);
    connect(addDemoBtn, &QPushButton::clicked, this, [this]() {
        m_state->addTask({QString("t-sim-%1").arg(m_state->tasks().size() + 1),
                          "Download Fabric Loader 0.16.10 Assets (Mock)",
                          m_state->selectedTarget() ? m_state->selectedTarget()->name : "Profile",
                          "Download", TaskState::Active, 42, "11.3 MB/s", "8.4 MB", "20.0 MB", "00:02", ""});
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_state, &AppState::tasksChanged, this, &DownloadsManagerDialog::rebuildTasks);
    rebuildTasks();
}

void DownloadsManagerDialog::rebuildTasks() {
    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }

    const int f = m_stateFilter->currentIndex();
    int shown = 0;
    for (const auto& t : m_state->tasks()) {
        if (f == 1 && t.state != TaskState::Active && t.state != TaskState::Pending) continue;
        if (f == 2 && t.state != TaskState::Paused) continue;
        if (f == 3 && t.state != TaskState::Completed) continue;
        if (f == 4 && t.state != TaskState::Failed) continue;

        auto* card = new QFrame(this);
        card->setObjectName("Card");
        auto* vl = new QVBoxLayout(card);
        vl->setContentsMargins(12, 9, 12, 9);
        vl->setSpacing(6);

        auto* row1 = new QHBoxLayout();
        auto* title = new QLabel(t.title, card);
        title->setStyleSheet("font-weight: 600;");
        BadgeTone tone = BadgeTone::Neutral;
        if (t.state == TaskState::Active || t.state == TaskState::Completed) tone = BadgeTone::Green;
        else if (t.state == TaskState::Failed) tone = BadgeTone::Error;
        else if (t.state == TaskState::Paused) tone = BadgeTone::Warning;
        else if (t.state == TaskState::Pending) tone = BadgeTone::Info;

        row1->addWidget(title);
        row1->addWidget(new Badge(t.category, BadgeTone::Pink, card));
        row1->addWidget(new Badge(taskStateName(t.state), tone, card));
        row1->addStretch();

        const QString tid = t.id;
        if (t.state == TaskState::Active || t.state == TaskState::Paused || t.state == TaskState::Pending) {
            auto* prBtn = new QPushButton(t.state == TaskState::Active ? "Pause" : "Resume", card);
            auto* cBtn = new QPushButton("Cancel", card);
            connect(prBtn, &QPushButton::clicked, this, [this, tid]() { m_state->pauseOrResumeTask(tid); });
            connect(cBtn, &QPushButton::clicked, this, [this, tid]() { m_state->cancelTask(tid); });
            row1->addWidget(prBtn);
            row1->addWidget(cBtn);
        } else if (t.state == TaskState::Failed) {
            auto* retryBtn = new QPushButton("Retry", card);
            retryBtn->setObjectName("PrimaryBtn");
            auto* errBtn = new QPushButton("Error", card);
            errBtn->setObjectName("DangerBtn");
            const QString errTxt = t.errorDetails;
            connect(retryBtn, &QPushButton::clicked, this, [this, tid]() { m_state->retryTask(tid); });
            connect(errBtn, &QPushButton::clicked, this, [this, t, errTxt]() {
                QMessageBox::warning(this, "Task Error — " + t.title, errTxt);
            });
            row1->addWidget(retryBtn);
            row1->addWidget(errBtn);
        }
        vl->addLayout(row1);

        auto* bar = new QProgressBar(card);
        bar->setRange(0, 100);
        bar->setValue(t.progress);
        vl->addWidget(bar);

        auto* meta = new QLabel(
            QString("Target: %1  •  %2 / %3  •  Speed: %4  •  ETA: %5")
                .arg(t.targetName, t.downloadedText, t.totalText, t.speedText, t.etaText),
            card);
        meta->setObjectName("MutedText");
        vl->addWidget(meta);

        m_cardsLay->addWidget(card);
        ++shown;
    }

    if (shown == 0) {
        m_cardsLay->addWidget(new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            "No Tasks Matching Filter",
            "Active downloads, mod installations, and verification tasks appear here.",
            "", this));
    }
}

// ================= BackupManagerDialog =================
BackupManagerDialog::BackupManagerDialog(AppState* state, QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Backup Manager — hikoLauncher");
    resize(820, 520);

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(10);

    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    auto* createBtn = new QPushButton("+ Create Backup", this);
    createBtn->setObjectName("PrimaryBtn");
    auto* restoreBtn = new QPushButton("Restore Preview...", this);
    restoreBtn->setObjectName("PinkBtn");
    auto* detailsBtn = new QPushButton("Details", this);
    auto* exportBtn = new QPushButton("Export", this);
    auto* delBtn = new QPushButton("Delete", this);
    delBtn->setObjectName("DangerBtn");

    m_typeFilter = new QComboBox(this);
    m_typeFilter->addItems({"All Categories", "Instance", "World", "Local Server", "Launcher Config"});

    top->addWidget(createBtn);
    top->addWidget(restoreBtn);
    top->addWidget(detailsBtn);
    top->addWidget(exportBtn);
    top->addWidget(delBtn);
    top->addStretch();
    top->addWidget(m_typeFilter);
    lay->addLayout(top);

    m_policySummary = new QLabel(this);
    m_policySummary->setObjectName("MutedText");
    lay->addWidget(m_policySummary);

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({"Backup Name", "Category", "Target", "Created", "Size", "Mode"});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    lay->addWidget(m_table, 1);

    auto* footer = new QHBoxLayout();
    auto* openDirBtn = new QPushButton("Open Backup Folder", this);
    auto* closeBtn = new QPushButton("Close", this);
    footer->addWidget(openDirBtn);
    footer->addStretch();
    footer->addWidget(closeBtn);
    lay->addLayout(footer);

    connect(m_typeFilter, &QComboBox::currentIndexChanged, this, &BackupManagerDialog::rebuildTable);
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
            QMessageBox::information(this, "Export Backup (Mock)", "Would export backup archive '" + b->name + "'.");
        }
    });
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().backupsDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Backup Folder", res.errorMessage);
    });
    connect(delBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* b = selectedBackup()) {
            if (QMessageBox::question(this, "Delete Backup (Mock)", "Delete mock backup '" + b->name + "'?") == QMessageBox::Yes) {
                m_state->removeBackup(b->id);
            }
        }
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_state, &AppState::backupsChanged, this, &BackupManagerDialog::rebuildTable);
    rebuildTable();
}

const BackupItem* BackupManagerDialog::selectedBackup() const {
    const int r = m_table->currentRow();
    if (r < 0) return nullptr;
    const QString id = m_table->item(r, 0)->data(Qt::UserRole).toString();
    for (const auto& b : m_state->backups()) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

void BackupManagerDialog::rebuildTable() {
    const auto& s = m_state->settings();
    m_policySummary->setText(
        QString("Directory: %1  •  Retention: keep last %2  •  Auto-backup before updates: %3")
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

// ================= ServerModImportDialog =================
ServerModImportDialog::ServerModImportDialog(AppState* state,
                                             Mode initialMode,
                                             const QString& presetProfileId,
                                             QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Import Server Mods — hikoLauncher");
    resize(740, 540);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto* banner = new QFrame(this);
    banner->setObjectName("BannerInfo");
    auto* bl = new QHBoxLayout(banner);
    bl->setContentsMargins(10, 8, 10, 8);
    auto* bLbl = new QLabel(
        "<b>Safe Isolated Mod Copy:</b> Importing mods copies them into this server's own folder without modifying any client profile. "
        "Confirmed client-only mods are unchecked by default; unknown mods remain available for manual review.",
        banner);
    bLbl->setWordWrap(true);
    bl->addWidget(bLbl);
    root->addWidget(banner);

    auto* tabs = new QTabWidget(this);

    // Tab 1: From Existing Profile / Modpack
    auto* profTab = new QWidget(tabs);
    auto* pl = new QVBoxLayout(profTab);
    auto* pRow = new QHBoxLayout();
    pRow->addWidget(new QLabel("Profile:", profTab));
    m_profileCombo = new QComboBox(profTab);
    int selectIdx = 0;
    for (int i = 0; i < m_state->targets().size(); ++i) {
        const auto& t = m_state->targets()[i];
        m_profileCombo->addItem(
            QIcon(IconFactory::targetIcon(t, 20)),
            QString("%1  [%2 • %3 • %4 mods]").arg(t.name, t.mcVersion, loaderName(t.loader)).arg(t.mods.size()),
            t.id);
        if (!presetProfileId.isEmpty() && t.id == presetProfileId) selectIdx = m_profileCombo->count() - 1;
    }
    if (m_profileCombo->count() == 0) {
        m_profileCombo->addItem("No profiles created yet", "");
    }
    if (m_profileCombo->count() > 0) m_profileCombo->setCurrentIndex(selectIdx);

    auto* selCompatBtn = new QPushButton("Select Server-Compatible", profTab);
    auto* selAllBtn = new QPushButton("Select All", profTab);
    auto* clearBtn = new QPushButton("Clear", profTab);
    pRow->addWidget(m_profileCombo, 1);
    pRow->addWidget(selCompatBtn);
    pRow->addWidget(selAllBtn);
    pRow->addWidget(clearBtn);
    pl->addLayout(pRow);

    m_profileModList = new QListWidget(profTab);
    pl->addWidget(m_profileModList, 1);
    tabs->addTab(profTab, "From Profile / Modpack");

    // Tab 2: From Saved Preset
    auto* preTab = new QWidget(tabs);
    auto* prl = new QVBoxLayout(preTab);
    auto* prRow = new QHBoxLayout();
    prRow->addWidget(new QLabel("Preset:", preTab));
    m_presetCombo = new QComboBox(preTab);
    for (const auto& tpl : m_state->templates()) {
        m_presetCombo->addItem(QString("%1 (%2 %3 • %4 mods)")
                                   .arg(tpl.name, tpl.targetMcVersion, loaderName(tpl.loader))
                                   .arg(tpl.includedMods.size()),
                               tpl.id);
    }
    auto* preAllBtn = new QPushButton("Select All", preTab);
    auto* preClearBtn = new QPushButton("Clear", preTab);
    prRow->addWidget(m_presetCombo, 1);
    prRow->addWidget(preAllBtn);
    prRow->addWidget(preClearBtn);
    prl->addLayout(prRow);

    m_presetModList = new QListWidget(preTab);
    prl->addWidget(m_presetModList, 1);
    tabs->addTab(preTab, "From Preset");

    // Tab 3: Local Mod JAR Files
    auto* jarTab = new QWidget(tabs);
    auto* jl = new QVBoxLayout(jarTab);
    auto* jBar = new QHBoxLayout();
    auto* pickJarsBtn = new QPushButton("+ Add Local .jar Files...", jarTab);
    pickJarsBtn->setObjectName("PrimaryBtn");
    auto* addSampleJarBtn = new QPushButton("+ Add Sample Local JAR (Mock)", jarTab);
    auto* remJarBtn = new QPushButton("Remove Selected", jarTab);
    jBar->addWidget(pickJarsBtn);
    jBar->addWidget(addSampleJarBtn);
    jBar->addWidget(remJarBtn);
    jBar->addStretch();
    jl->addLayout(jBar);

    m_localJarList = new QListWidget(jarTab);
    jl->addWidget(m_localJarList, 1);
    tabs->addTab(jarTab, "Local Mod JARs");

    tabs->setCurrentIndex(static_cast<int>(initialMode));
    root->addWidget(tabs, 1);

    auto* footer = new QHBoxLayout();
    m_summaryLbl = new QLabel(this);
    m_summaryLbl->setObjectName("SecondaryText");
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* importBtn = new QPushButton("Import Selected Mods", this);
    importBtn->setObjectName("PrimaryBtn");
    footer->addWidget(m_summaryLbl, 1);
    footer->addWidget(cancelBtn);
    footer->addWidget(importBtn);
    root->addLayout(footer);

    connect(m_profileCombo, &QComboBox::currentIndexChanged, this, &ServerModImportDialog::rebuildProfileMods);
    connect(m_presetCombo, &QComboBox::currentIndexChanged, this, &ServerModImportDialog::rebuildPresetMods);
    connect(selCompatBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_profileModList->count(); ++i) {
            auto* it = m_profileModList->item(i);
            const auto side = static_cast<ModSide>(it->data(Qt::UserRole + 1).toInt());
            it->setCheckState(side == ModSide::Client ? Qt::Unchecked : Qt::Checked);
        }
        updateSummary();
    });
    connect(selAllBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_profileModList->count(); ++i) m_profileModList->item(i)->setCheckState(Qt::Checked);
        updateSummary();
    });
    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_profileModList->count(); ++i) m_profileModList->item(i)->setCheckState(Qt::Unchecked);
        updateSummary();
    });
    connect(preAllBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_presetModList->count(); ++i) m_presetModList->item(i)->setCheckState(Qt::Checked);
        updateSummary();
    });
    connect(preClearBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_presetModList->count(); ++i) m_presetModList->item(i)->setCheckState(Qt::Unchecked);
        updateSummary();
    });
    connect(pickJarsBtn, &QPushButton::clicked, this, [this]() {
        const QStringList files = QFileDialog::getOpenFileNames(this, "Select Local Mod JAR Files", "", "Java Archives (*.jar)");
        for (const QString& f : files) {
            const QString fname = f.section('/', -1);
            ModItem m;
            m.id = "srv-local-" + fname;
            m.name = fname.endsWith(".jar", Qt::CaseInsensitive) ? fname.chopped(4) : fname;
            m.fileName = fname;
            m.version = "Local JAR";
            m.latestVersion = "Local JAR";
            m.author = "Local File";
            m.source = "Local JAR";
            m.enabled = true;
            m.side = ModSide::Unknown;
            m.compat = CompatState::UnknownCompatibility;
            m.sizeText = "Local";
            m_localJars.push_back(m);
            m_localJarList->addItem(QString("%1  [Unknown Side — Manual Review Allowed]").arg(fname));
        }
        updateSummary();
    });
    connect(addSampleJarBtn, &QPushButton::clicked, this, [this]() {
        ModItem m;
        m.id = QString("srv-local-sample-%1").arg(m_localJars.size() + 1);
        m.name = QString("CustomServerTweak-%1").arg(m_localJars.size() + 1);
        m.fileName = m.name.toLower() + ".jar";
        m.version = "1.0.0";
        m.latestVersion = "1.0.0";
        m.author = "Local File";
        m.source = "Local JAR";
        m.enabled = true;
        m.side = ModSide::Unknown;
        m.compat = CompatState::UnknownCompatibility;
        m.sizeText = "164 KB";
        m_localJars.push_back(m);
        m_localJarList->addItem(QString("%1  [Unknown Side — Local JAR]").arg(m.fileName));
        updateSummary();
    });
    connect(remJarBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_localJarList->currentRow();
        if (r >= 0 && r < m_localJars.size()) {
            m_localJars.removeAt(r);
            delete m_localJarList->takeItem(r);
            updateSummary();
        }
    });
    connect(m_profileModList, &QListWidget::itemChanged, this, [this]() { updateSummary(); });
    connect(m_presetModList, &QListWidget::itemChanged, this, [this]() { updateSummary(); });
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(importBtn, &QPushButton::clicked, this, &QDialog::accept);

    rebuildProfileMods();
    rebuildPresetMods();
    updateSummary();
}

void ServerModImportDialog::rebuildProfileMods() {
    m_profileModList->blockSignals(true);
    m_profileModList->clear();
    const QString pid = m_profileCombo->currentData().toString();
    if (const auto* prof = m_state->findTarget(pid)) {
        for (const auto& m : prof->mods) {
            auto* it = new QListWidgetItem(m_profileModList);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            // Automatically exclude confirmed client-only mods, include server/both/unknown for review
            it->setCheckState(m.side == ModSide::Client ? Qt::Unchecked : Qt::Checked);
            it->setData(Qt::UserRole, m.id);
            it->setData(Qt::UserRole + 1, static_cast<int>(m.side));
            const QString tag = (m.side == ModSide::Client)
                                    ? "Client-only (excluded by default)"
                                    : (m.side == ModSide::Unknown ? "Unknown side (review)" : modSideName(m.side));
            it->setText(QString("%1 %2  •  %3  •  %4").arg(m.name, m.version, tag, m.source));
        }
    }
    m_profileModList->blockSignals(false);
    updateSummary();
}

void ServerModImportDialog::rebuildPresetMods() {
    m_presetModList->blockSignals(true);
    m_presetModList->clear();
    const QString tid = m_presetCombo->currentData().toString();
    for (const auto& tpl : m_state->templates()) {
        if (tpl.id == tid) {
            for (const QString& mName : tpl.includedMods) {
                auto* it = new QListWidgetItem(m_presetModList);
                it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                it->setCheckState(Qt::Unchecked);
                it->setText(QString("%1  (from preset '%2')").arg(mName, tpl.name));
                it->setData(Qt::UserRole, mName);
            }
            break;
        }
    }
    m_presetModList->blockSignals(false);
    updateSummary();
}

QVector<ModItem> ServerModImportDialog::selectedMods() const {
    QVector<ModItem> out;
    const QString pid = m_profileCombo->currentData().toString();
    if (const auto* prof = m_state->findTarget(pid)) {
        for (int i = 0; i < m_profileModList->count(); ++i) {
            auto* it = m_profileModList->item(i);
            if (it->checkState() != Qt::Checked) continue;
            const QString mid = it->data(Qt::UserRole).toString();
            for (const auto& m : prof->mods) {
                if (m.id == mid) { out.push_back(m); break; }
            }
        }
    }
    for (int i = 0; i < m_presetModList->count(); ++i) {
        auto* it = m_presetModList->item(i);
        if (it->checkState() != Qt::Checked) continue;
        const QString name = it->data(Qt::UserRole).toString();
        out.push_back({"srv-pre-" + name, name, name.toLower().replace(' ', '-') + ".jar",
                       "Preset", "Preset", "Preset", "Imported from preset", "Preset",
                       true, ModSide::Both, CompatState::Compatible, {}, "", "1.1 MB", "#72D6A0"});
    }
    for (const auto& lj : m_localJars) out.push_back(lj);
    return out;
}

void ServerModImportDialog::updateSummary() {
    const auto mods = selectedMods();
    m_summaryLbl->setText(QString("%1 mod(s) ready to copy into isolated server folder.").arg(mods.size()));
}

// ================= SelectContentVersionDialog =================
SelectContentVersionDialog::SelectContentVersionDialog(const QString& itemName,
                                                       const QString& currentVersion,
                                                       const QString& latestVersion,
                                                       const QString& mcVersion,
                                                       const QString& loaderText,
                                                       QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QString("Select Compatible Version — %1").arg(itemName));
    resize(480, 320);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto* hdr = new QLabel(
        QString("<b>%1</b> — Showing versions strictly compatible with <b>Minecraft %2 (%3)</b>.")
            .arg(itemName, mcVersion, loaderText),
        this);
    hdr->setWordWrap(true);
    root->addWidget(hdr);

    m_list = new QListWidget(this);
    QStringList versions;
    if (!latestVersion.isEmpty()) versions << latestVersion;
    if (!currentVersion.isEmpty() && !versions.contains(currentVersion)) versions << currentVersion;
    // Provide realistic older compatible releases for the same MC version & loader
    versions << (currentVersion + "-prev1") << (currentVersion + "-lts");

    for (const QString& v : versions) {
        QString label = QString("%1  •  MC %2 (%3)").arg(v, mcVersion, loaderText);
        if (v == latestVersion) label += "  [Latest]";
        if (v == currentVersion) label += "  [Installed]";
        auto* it = new QListWidgetItem(label, m_list);
        it->setData(Qt::UserRole, v);
        if (v == currentVersion) m_list->setCurrentItem(it);
    }
    if (m_list->currentRow() < 0 && m_list->count() > 0) m_list->setCurrentRow(0);
    root->addWidget(m_list, 1);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* applyBtn = new QPushButton("Switch Version (Mock)", this);
    applyBtn->setObjectName("PrimaryBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(applyBtn);
    root->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyBtn, &QPushButton::clicked, this, &QDialog::accept);
}

QString SelectContentVersionDialog::selectedVersion() const {
    if (auto* it = m_list->currentItem()) return it->data(Qt::UserRole).toString();
    return {};
}

} // namespace hiko
