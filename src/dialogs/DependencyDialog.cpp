#include "DependencyDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

namespace hiko {

// ---------------- DependencyDialog (§22) ----------------
DependencyDialog::DependencyDialog(const ContentProject& project,
                                   const LaunchTarget* target,
                                   QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QString("Install %1 — Dependency & Compatibility Preview").arg(project.name));
    resize(600, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel(QString("Install '%1'").arg(project.name), this);
    title->setObjectName("SectionTitle");
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(new Badge("Target Preserved (No Silent Changes)", BadgeTone::Green, this));
    root->addLayout(hdr);

    const bool isModpack = (project.type == ContentType::Modpack);
    const QString targetDesc = isModpack
                                   ? QString("Creates a new independent profile '%1' in Home / Play").arg(project.name)
                                   : (target
                                          ? QString("%1 — Minecraft %2 (%3)").arg(target->name, target->mcVersion, loaderName(target->loader))
                                          : "No profile selected");
    auto* targetLbl = new QLabel(isModpack ? "Destination: " + targetDesc : "Target Profile: " + targetDesc, this);
    targetLbl->setObjectName("SecondaryText");
    root->addWidget(targetLbl);

    // Conflict warning if incompatible
    const bool isCompat = isModpack || !target ||
                          ((project.supportedMcVersions.isEmpty() || project.supportedMcVersions.contains(target->mcVersion)) &&
                           (project.type == ContentType::ResourcePack || project.type == ContentType::ShaderPack ||
                            project.type == ContentType::DataPack || project.type == ContentType::WorldMap ||
                            project.supportedLoaders.isEmpty() || project.supportedLoaders.contains(loaderName(target->loader))));
    if (!isCompat) {
        auto* conflictBox = new QFrame(this);
        conflictBox->setObjectName("BannerError");
        auto* cl = new QVBoxLayout(conflictBox);
        auto* cTitle = new QLabel("<b>Compatibility / Conflict Notice:</b>", conflictBox);
        auto* cText = new QLabel(
            QString("'%1' has no matching release for %2 (%3). hikoLauncher will never silently change your profile's Minecraft version or loader.")
                .arg(project.name, target ? target->mcVersion : "?", target ? loaderName(target->loader) : "?"),
            conflictBox);
        cText->setWordWrap(true);
        cl->addWidget(cTitle);
        cl->addWidget(cText);
        root->addWidget(conflictBox);
    }

    // Compatible Version Selector
    auto* verRow = new QHBoxLayout();
    verRow->addWidget(new QLabel("Select Release Version:", this));
    m_versionCombo = new QComboBox(this);
    for (const auto& r : project.releases) {
        m_versionCombo->addItem(
            QString("%1  (%2 • %3 • %4)")
                .arg(r.versionNumber, r.mcVersions, r.loader, r.source),
            r.versionNumber);
    }
    if (m_versionCombo->count() == 0) m_versionCombo->addItem(project.latestVersion, project.latestVersion);
    verRow->addWidget(m_versionCombo, 1);
    root->addLayout(verRow);

    // Required Dependencies
    auto* reqCard = new QFrame(this);
    reqCard->setObjectName("Card");
    auto* rl = new QVBoxLayout(reqCard);
    rl->addWidget(new QLabel("<b>Required Dependencies</b>", reqCard));
    if (project.requiredDependencies.isEmpty()) {
        auto* none = new QLabel("No additional required dependencies.", reqCard);
        none->setObjectName("MutedText");
        rl->addWidget(none);
    } else {
        auto* warn = new QLabel("Missing required dependencies detected — will be installed automatically upon confirmation:", reqCard);
        warn->setObjectName("SecondaryText");
        warn->setWordWrap(true);
        rl->addWidget(warn);
        for (const auto& dep : project.requiredDependencies) {
            auto* row = new QHBoxLayout();
            row->addWidget(new QLabel("• " + dep, reqCard));
            row->addStretch();
            row->addWidget(new Badge("Required", BadgeTone::Warning, reqCard));
            rl->addLayout(row);
        }
    }
    root->addWidget(reqCard);

    // Optional Dependencies
    auto* optCard = new QFrame(this);
    optCard->setObjectName("Card");
    auto* ol = new QVBoxLayout(optCard);
    ol->addWidget(new QLabel("<b>Optional Dependencies</b>", optCard));
    if (project.optionalDependencies.isEmpty()) {
        auto* none = new QLabel("No optional companion mods listed.", optCard);
        none->setObjectName("MutedText");
        ol->addWidget(none);
    } else {
        for (const auto& opt : project.optionalDependencies) {
            auto* cb = new QCheckBox("Install optional: " + opt, optCard);
            ol->addWidget(cb);
        }
    }
    root->addWidget(optCard);

    // Proposed Changes Summary
    m_summaryLabel = new QLabel(
        QString("Proposed Changes (Mock): Add '%1' (%2) + %3 required dependency item(s). Your Minecraft version and mod loader remain untouched.")
            .arg(project.name, project.latestVersion)
            .arg(project.requiredDependencies.size()),
        this);
    m_summaryLabel->setObjectName("SecondaryText");
    m_summaryLabel->setWordWrap(true);
    root->addWidget(m_summaryLabel);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* confirmBtn = new QPushButton(isModpack ? "Create New Profile (Mock)" : (isCompat ? "Confirm && Install (Mock)" : "Install Anyway (Mock)"), this);
    confirmBtn->setObjectName(isCompat ? "PrimaryBtn" : "DangerBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(confirmBtn);
    root->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(confirmBtn, &QPushButton::clicked, this, &QDialog::accept);
}

QString DependencyDialog::selectedVersion() const {
    return m_versionCombo ? m_versionCombo->currentData().toString() : QString();
}

// ---------------- BulkInstallDialog (§23) ----------------
BulkInstallDialog::BulkInstallDialog(const ContentProject& project, AppState* state, QWidget* parent)
    : QDialog(parent), m_project(project), m_state(state) {
    setWindowTitle(QString("Bulk Install '%1' to Multiple Targets").arg(project.name));
    resize(640, 500);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel(QString("Choose Installation Targets for %1").arg(project.name), this);
    title->setObjectName("SectionTitle");
    auto* selCompatBtn = new QPushButton("Select All Compatible", this);
    selCompatBtn->setObjectName("PinkBtn");
    auto* clearSelBtn = new QPushButton("Clear Selection", this);
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(clearSelBtn);
    hdr->addWidget(selCompatBtn);
    root->addLayout(hdr);

    auto* sub = new QLabel(
        QString("Supported MC versions: %1  •  Loaders: %2")
            .arg(project.supportedMcVersions.join(", "), project.supportedLoaders.join(", ")),
        this);
    sub->setObjectName("SecondaryText");
    root->addWidget(sub);

    m_targetList = new QListWidget(this);
    m_targetList->setSpacing(3);
    for (const auto& t : m_state->targets()) {
        if (!t.installed) continue;
        const bool verOk = project.supportedMcVersions.contains(t.mcVersion);
        const bool loaderOk = project.supportedLoaders.contains(loaderName(t.loader));
        const bool compat = verOk && loaderOk;

        auto* item = new QListWidgetItem(m_targetList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
        item->setData(Qt::UserRole, t.name);
        item->setData(Qt::UserRole + 1, compat);
        item->setText(QString("%1  [%2 • %3]  —  %4")
                          .arg(t.name, t.mcVersion, loaderName(t.loader),
                               compat ? "Compatible" : "Incompatible (version/loader mismatch)"));
        item->setIcon(QIcon(IconFactory::targetIcon(t, 24)));
        if (!compat) {
            item->setForeground(QColor("#8B939C"));
        }
    }
    root->addWidget(m_targetList, 1);

    m_summaryLbl = new QLabel("0 target(s) selected.", this);
    m_summaryLbl->setObjectName("SecondaryText");
    root->addWidget(m_summaryLbl);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* confirmBtn = new QPushButton("Confirm Bulk Install (Mock)", this);
    confirmBtn->setObjectName("PrimaryBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(confirmBtn);
    root->addLayout(btns);

    connect(selCompatBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_targetList->count(); ++i) {
            auto* it = m_targetList->item(i);
            it->setCheckState(it->data(Qt::UserRole + 1).toBool() ? Qt::Checked : Qt::Unchecked);
        }
        updateSummary();
    });
    connect(clearSelBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_targetList->count(); ++i) m_targetList->item(i)->setCheckState(Qt::Unchecked);
        updateSummary();
    });
    connect(m_targetList, &QListWidget::itemChanged, this, &BulkInstallDialog::updateSummary);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(confirmBtn, &QPushButton::clicked, this, &QDialog::accept);
}

QStringList BulkInstallDialog::selectedTargetNames() const {
    QStringList names;
    for (int i = 0; i < m_targetList->count(); ++i) {
        auto* it = m_targetList->item(i);
        if (it->checkState() == Qt::Checked) names << it->data(Qt::UserRole).toString();
    }
    return names;
}

void BulkInstallDialog::updateSummary() {
    int compatCnt = 0, incompatCnt = 0;
    for (int i = 0; i < m_targetList->count(); ++i) {
        auto* it = m_targetList->item(i);
        if (it->checkState() == Qt::Checked) {
            if (it->data(Qt::UserRole + 1).toBool()) ++compatCnt;
            else ++incompatCnt;
        }
    }
    QString txt = QString("Selected: %1 compatible target(s)").arg(compatCnt);
    if (incompatCnt > 0) txt += QString("  •  Warning: %1 incompatible target(s) also checked!").arg(incompatCnt);
    m_summaryLbl->setText(txt);
}

} // namespace hiko
