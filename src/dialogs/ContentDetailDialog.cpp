#include "ContentDetailDialog.h"
#include "DependencyDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>

namespace hiko {

ContentDetailDialog::ContentDetailDialog(const ContentProject& project,
                                         AppState* state,
                                         const QString& targetProfileId,
                                         QWidget* parent)
    : QDialog(parent), m_project(project), m_state(state),
      m_targetProfileId(targetProfileId.isEmpty() ? state->selectedTargetId() : targetProfileId) {
    setWindowTitle(QString("%1 — Content Details").arg(project.name));
    resize(780, 610);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    // Header Card
    auto* hdrCard = new QFrame(this);
    hdrCard->setObjectName("Card");
    auto* hl = new QHBoxLayout(hdrCard);
    hl->setContentsMargins(14, 12, 14, 12);
    hl->setSpacing(14);

    auto* iconLbl = new QLabel(hdrCard);
    iconLbl->setPixmap(IconFactory::projectPixmap(project.name, project.iconColor, project.type, 56));
    hl->addWidget(iconLbl);

    auto* info = new QVBoxLayout();
    info->setSpacing(4);
    auto* titleRow = new QHBoxLayout();
    auto* nameLbl = new QLabel(project.name, hdrCard);
    nameLbl->setObjectName("HeroTitle");
    titleRow->addWidget(nameLbl);
    titleRow->addWidget(new Badge(contentTypeName(project.type), BadgeTone::Pink, hdrCard));
    titleRow->addWidget(new Badge(modSideName(project.side) + " side", BadgeTone::Info, hdrCard));
    titleRow->addWidget(new Badge(freshnessName(project.freshness),
                                  project.freshness == DataFreshness::Online ? BadgeTone::Green : BadgeTone::Warning, hdrCard));
    titleRow->addStretch();
    info->addLayout(titleRow);

    auto* meta = new QLabel(
        QString("by <b>%1</b>  •  Downloads: %2  •  Latest: %3  •  Installed: %4")
            .arg(project.author, project.downloadsText, project.latestVersion,
                 project.installedInSelected ? project.installedVersion : "Not installed in current target"),
        hdrCard);
    meta->setObjectName("SecondaryText");
    info->addWidget(meta);

    // Canonical Multi-Source Row (§21)
    auto* srcRow = new QHBoxLayout();
    srcRow->addWidget(new QLabel("Download Source (Canonical Identity):", hdrCard));
    m_sourceCombo = new QComboBox(hdrCard);
    for (const auto& s : project.sources) m_sourceCombo->addItem(s);
    srcRow->addWidget(m_sourceCombo);
    if (project.sources.size() > 1) {
        srcRow->addWidget(new Badge(QString("%1 Verified Sources").arg(project.sources.size()), BadgeTone::Green, hdrCard));
    }
    srcRow->addStretch();
    info->addLayout(srcRow);

    hl->addLayout(info, 1);
    root->addWidget(hdrCard);

    // Uncertain Duplicate Confirmation Banner (§21)
    if (project.hasUncertainDuplicate) {
        auto* dupBanner = new QFrame(this);
        dupBanner->setObjectName("BannerWarning");
        auto* dl = new QHBoxLayout(dupBanner);
        auto* dLbl = new QLabel("<b>Possible Duplicate Match:</b> " + project.duplicateHint, dupBanner);
        dLbl->setWordWrap(true);
        auto* confirmMergeBtn = new QPushButton("Confirm Same Project (Mock)", dupBanner);
        auto* keepSepBtn = new QPushButton("Keep Separate", dupBanner);
        dl->addWidget(dLbl, 1);
        dl->addWidget(confirmMergeBtn);
        dl->addWidget(keepSepBtn);
        root->addWidget(dupBanner);

        connect(confirmMergeBtn, &QPushButton::clicked, this, [dupBanner, this]() {
            dupBanner->hide();
            m_state->addLog(LogSeverity::Info, "Launcher",
                            QString("[MOCK] Confirmed canonical mapping for '%1'.").arg(m_project.name));
        });
        connect(keepSepBtn, &QPushButton::clicked, dupBanner, &QWidget::hide);
    }

    // Tabs: Overview & Gallery, Releases, Dependencies & Compatibility
    auto* tabs = new QTabWidget(this);

    // Overview Tab
    auto* overTab = new QWidget(tabs);
    auto* ol = new QVBoxLayout(overTab);
    auto* desc = new QTextEdit(overTab);
    desc->setReadOnly(true);
    desc->setPlainText(
        project.fullDescription + "\n\n"
        "Supported Minecraft Versions: " + project.supportedMcVersions.join(", ") + "\n"
        "Supported Loaders: " + project.supportedLoaders.join(", ") + "\n"
        "Categories: " + project.categories.join(", ") + "\n"
        "Canonical ID: " + project.canonicalId + "\n"
        "Original Page: " + (project.externalUrl.isEmpty() ? "(Local / Direct)" : project.externalUrl));
    ol->addWidget(desc, 1);

    // Preview gallery placeholders
    auto* galRow = new QHBoxLayout();
    for (int i = 1; i <= 3; ++i) {
        auto* shot = new QFrame(overTab);
        shot->setObjectName("SubPanel");
        shot->setFixedHeight(78);
        auto* sl = new QVBoxLayout(shot);
        sl->setAlignment(Qt::AlignCenter);
        auto* lbl = new QLabel(QString("Preview Screenshot %1\n(Cached gallery placeholder)").arg(i), shot);
        lbl->setObjectName("MutedText");
        lbl->setAlignment(Qt::AlignCenter);
        sl->addWidget(lbl);
        galRow->addWidget(shot);
    }
    ol->addLayout(galRow);
    tabs->addTab(overTab, "Overview && Gallery");

    // Releases Tab
    auto* relTab = new QWidget(tabs);
    auto* rl = new QVBoxLayout(relTab);
    auto* relTable = new QTableWidget(project.releases.size(), 6, relTab);
    relTable->setHorizontalHeaderLabels({"Version", "MC Versions", "Loader", "Source", "Size", "Status"});
    relTable->horizontalHeader()->setStretchLastSection(true);
    relTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    relTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (int i = 0; i < project.releases.size(); ++i) {
        const auto& r = project.releases[i];
        relTable->setItem(i, 0, new QTableWidgetItem(r.versionNumber));
        relTable->setItem(i, 1, new QTableWidgetItem(r.mcVersions));
        relTable->setItem(i, 2, new QTableWidgetItem(r.loader));
        relTable->setItem(i, 3, new QTableWidgetItem(r.source));
        relTable->setItem(i, 4, new QTableWidgetItem(r.fileSize));
        relTable->setItem(i, 5, new QTableWidgetItem(r.compatibleWithCurrent ? "Compatible" : "Other MC/Loader"));
    }
    rl->addWidget(relTable);
    tabs->addTab(relTab, QString("Releases (%1)").arg(project.releases.size()));

    // Dependencies Tab
    auto* depTab = new QWidget(tabs);
    auto* dl2 = new QVBoxLayout(depTab);
    dl2->addWidget(new QLabel("<b>Required Dependencies:</b> " +
                              (project.requiredDependencies.isEmpty() ? "None" : project.requiredDependencies.join(", ")), depTab));
    dl2->addWidget(new QLabel("<b>Optional Dependencies:</b> " +
                              (project.optionalDependencies.isEmpty() ? "None" : project.optionalDependencies.join(", ")), depTab));
    dl2->addWidget(new QLabel("<b>Client / Server Side:</b> " + modSideName(project.side), depTab));
    dl2->addWidget(new QLabel("<b>Available Sources:</b> " + project.sources.join(", "), depTab));
    dl2->addStretch();
    tabs->addTab(depTab, "Dependencies && Sources");

    root->addWidget(tabs, 1);

    // Bottom Actions
    auto* footer = new QHBoxLayout();
    auto* openPageBtn = new QPushButton("Open Original Page", this);
    auto* bulkBtn = new QPushButton("Install to Multiple Targets...", this);
    bulkBtn->setObjectName("PinkBtn");
    const bool isModpack = (project.type == ContentType::Modpack);
    QString instVer;
    const bool alreadyInstalled = !isModpack && m_state->isProjectInstalledInProfile(m_targetProfileId, project, &instVer);

    auto* installBtn = new QPushButton(
        isModpack ? "Install as New Profile"
                  : (alreadyInstalled ? "Update / Reinstall" : "Install to Target Profile"),
        this);
    installBtn->setObjectName("PrimaryBtn");
    auto* closeBtn = new QPushButton("Close", this);

    footer->addWidget(openPageBtn);
    footer->addStretch();
    if (!isModpack) footer->addWidget(bulkBtn);
    footer->addWidget(installBtn);
    footer->addWidget(closeBtn);
    root->addLayout(footer);

    connect(openPageBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Original Project Page (Mock)",
                                 QString("Would open external URL in default browser:\n%1")
                                     .arg(m_project.externalUrl.isEmpty() ? "(Local source)" : m_project.externalUrl));
    });
    connect(installBtn, &QPushButton::clicked, this, [this]() {
        const auto* target = m_state->findTarget(m_targetProfileId);
        DependencyDialog dlg(m_project, target, this);
        if (dlg.exec() == QDialog::Accepted) {
            const QString resId = m_state->installContentToProfile(
                m_targetProfileId, m_project, m_sourceCombo->currentText(), dlg.selectedVersion());
            if (m_project.type == ContentType::Modpack && !resId.isEmpty()) {
                QMessageBox::information(this, "Modpack Installed (Mock)",
                                         QString("Created new independent profile '%1' in your Home / Play library.")
                                             .arg(m_project.name));
            } else {
                QMessageBox::information(this, "Installed (Mock)",
                                         QString("Installed '%1' from %2 into '%3'.")
                                             .arg(m_project.name, m_sourceCombo->currentText(),
                                                  target ? target->name : "Selected Profile"));
            }
            accept();
        }
    });
    connect(bulkBtn, &QPushButton::clicked, this, [this]() {
        BulkInstallDialog dlg(m_project, m_state, this);
        if (dlg.exec() == QDialog::Accepted) {
            const auto targets = dlg.selectedTargetNames();
            if (!targets.isEmpty()) {
                m_state->addTask({"task-bulk-" + m_project.canonicalId,
                                  QString("Bulk Install %1 (%2 targets, Mock)").arg(m_project.name).arg(targets.size()),
                                  targets.join(", "), "Install", TaskState::Completed, 100, "—", "Batch", "Batch", "Done", ""});
                QMessageBox::information(this, "Bulk Install (Mock)",
                                         QString("Simulated bulk installation of '%1' into:\n• %2")
                                             .arg(m_project.name, targets.join("\n• ")));
            }
        }
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

} // namespace hiko
