#include "ServerModAnalysisDialog.h"
#include "../core/MockData.h"
#include "../widgets/Badge.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace hiko {

static QString decisionText(ServerModDecision d) {
    switch (d) {
        case ServerModDecision::Include: return "Include (Server-Compatible)";
        case ServerModDecision::ExcludeClientOnly: return "Exclude (Client-Only)";
        case ServerModDecision::UnknownNeedsReview: return "Unknown (Needs Review)";
        case ServerModDecision::RequiredDependency: return "Required Dependency";
        case ServerModDecision::PotentialConflict: return "Potential Conflict";
    }
    return "Include";
}

ServerModAnalysisDialog::ServerModAnalysisDialog(const QString& sourceInstanceName, QWidget* parent)
    : QDialog(parent), m_sourceInstance(sourceInstanceName) {
    setWindowTitle("Automatic Server Mod Analysis — " + sourceInstanceName);
    resize(980, 560);

    m_items = MockData::createSampleModAnalysis(sourceInstanceName);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Server Mod Analysis for '" + sourceInstanceName + "'", this);
    title->setObjectName("SectionTitle");
    auto* reanalyzeBtn = new QPushButton("Re-Analyze Mods (Mock)", this);
    auto* detailsBtn = new QPushButton("View Selected Details", this);
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(detailsBtn);
    hdr->addWidget(reanalyzeBtn);
    root->addLayout(hdr);

    auto* safetyBanner = new QFrame(this);
    safetyBanner->setObjectName("BannerSuccess");
    auto* sl = new QHBoxLayout(safetyBanner);
    sl->setContentsMargins(10, 8, 10, 8);
    auto* safeLbl = new QLabel(
        "<b>Client Instance Protected:</b> Your original client instance remains completely untouched. "
        "The dedicated server receives its own isolated mod set based on your review below. You may manually override any row.",
        safetyBanner);
    safeLbl->setWordWrap(true);
    sl->addWidget(safeLbl);
    root->addWidget(safetyBanner);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels({"Include", "Mod", "Side", "Classification", "Evidence", "Reason"});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    root->addWidget(m_table, 1);

    m_summaryLbl = new QLabel(this);
    m_summaryLbl->setObjectName("SecondaryText");
    m_summaryLbl->setWordWrap(true);
    root->addWidget(m_summaryLbl);

    auto* footer = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* confirmBtn = new QPushButton("Confirm Server Mod Set", this);
    confirmBtn->setObjectName("PrimaryBtn");
    footer->addStretch();
    footer->addWidget(cancelBtn);
    footer->addWidget(confirmBtn);
    root->addLayout(footer);

    connect(reanalyzeBtn, &QPushButton::clicked, this, [this]() {
        m_items = MockData::createSampleModAnalysis(m_sourceInstance);
        rebuildTable();
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_table->currentRow();
        if (r < 0 || r >= m_items.size()) return;
        const auto& m = m_items[r];
        QMessageBox::information(
            this, "Mod Analysis Details — " + m.modName,
            QString("File: %1\nVersion: %2\nDetected Side: %3\nAutomatic Decision: %4\nEvidence: %5\n\nReason:\n%6")
                .arg(m.fileName, m.version, modSideName(m.detectedSide), decisionText(m.autoDecision), m.sourceEvidence, m.reason));
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* it) {
        if (!it || it->column() != 0) return;
        const int r = it->row();
        if (r >= 0 && r < m_items.size()) {
            m_items[r].userInclude = (it->checkState() == Qt::Checked);
            updateSummary();
        }
    });
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(confirmBtn, &QPushButton::clicked, this, &QDialog::accept);

    rebuildTable();
}

int ServerModAnalysisDialog::includedModCount() const {
    int c = 0;
    for (const auto& m : m_items) if (m.userInclude) ++c;
    return c;
}

void ServerModAnalysisDialog::rebuildTable() {
    m_table->blockSignals(true);
    m_table->setRowCount(m_items.size());
    for (int i = 0; i < m_items.size(); ++i) {
        const auto& m = m_items[i];
        auto* chk = new QTableWidgetItem();
        chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        chk->setCheckState(m.userInclude ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(i, 0, chk);
        m_table->setItem(i, 1, new QTableWidgetItem(QString("%1 (%2)").arg(m.modName, m.version)));
        m_table->setItem(i, 2, new QTableWidgetItem(modSideName(m.detectedSide)));
        m_table->setItem(i, 3, new QTableWidgetItem(decisionText(m.autoDecision)));
        m_table->setItem(i, 4, new QTableWidgetItem(m.sourceEvidence));
        m_table->setItem(i, 5, new QTableWidgetItem(m.reason));
    }
    m_table->resizeColumnsToContents();
    m_table->setColumnWidth(0, 62);
    m_table->setColumnWidth(1, 170);
    m_table->setColumnWidth(2, 72);
    m_table->setColumnWidth(3, 185);
    m_table->setColumnWidth(4, 175);
    m_table->blockSignals(false);
    updateSummary();
}

void ServerModAnalysisDialog::updateSummary() {
    int inc = 0, exc = 0, unk = 0, deps = 0;
    for (const auto& m : m_items) {
        if (m.userInclude) ++inc;
        else ++exc;
        if (m.autoDecision == ServerModDecision::UnknownNeedsReview) ++unk;
        if (m.autoDecision == ServerModDecision::RequiredDependency) ++deps;
    }
    m_summaryLbl->setText(
        QString("Preparation Summary: %1 mod(s) will be copied/added to the dedicated server (including %2 required dependencies), "
                "%3 excluded (client-only/disabled), %4 unknown flagged for review.")
            .arg(inc).arg(deps).arg(exc).arg(unk));
}

} // namespace hiko
