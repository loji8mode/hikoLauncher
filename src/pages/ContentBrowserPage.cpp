#include "ContentBrowserPage.h"
#include "../dialogs/ContentDetailDialog.h"
#include "../dialogs/DependencyDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>

namespace hiko {

ContentBrowserPage::ContentBrowserPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(10);

    // Search + Type + Source + Refresh Row
    auto* row1 = new QHBoxLayout();
    row1->setSpacing(8);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("Search mods, modpacks, shaders, resource packs, data packs, worlds, plugins...");
    m_search->setClearButtonEnabled(true);

    m_typeCombo = new QComboBox(this);
    m_typeCombo->addItems({"All Content Types", "Mods", "Modpacks", "Resource Packs", "Shader Packs",
                           "Data Packs", "Worlds & Maps", "Texture Packs", "Server Plugins"});

    m_sourceCombo = new QComboBox(this);
    m_sourceCombo->addItems({"All Sources", "Modrinth", "CurseForge", "GitHub", "Hangar", "Local Folders", "Direct URLs"});

    auto* refreshBtn = new QPushButton("Refresh", this);

    row1->addWidget(m_search, 1);
    row1->addWidget(m_typeCombo);
    row1->addWidget(m_sourceCombo);
    row1->addWidget(refreshBtn);
    lay->addLayout(row1);

    // Secondary Filters Row
    auto* row2 = new QHBoxLayout();
    row2->setSpacing(8);

    m_mcVerCombo = new QComboBox(this);
    m_mcVerCombo->addItems({"Any MC Version", "1.21.4", "1.21.1", "1.20.4", "1.20.1", "b1.7.3"});

    m_loaderCombo = new QComboBox(this);
    m_loaderCombo->addItems({"Any Loader", "Fabric", "NeoForge", "Forge", "Vanilla"});

    m_sortCombo = new QComboBox(this);
    m_sortCombo->addItems({"Sort: Relevance", "Sort: Name (A-Z)", "Sort: Multi-Source First"});

    m_compatOnlyChk = new QCheckBox("Compatible with selected target only", this);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName("MutedText");

    row2->addWidget(m_mcVerCombo);
    row2->addWidget(m_loaderCombo);
    row2->addWidget(m_sortCombo);
    row2->addWidget(m_compatOnlyChk);
    row2->addStretch();
    row2->addWidget(m_statusLabel);
    lay->addLayout(row2);

    // Scrollable compact visual list (NOT an ad-filled marketplace!)
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(9);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    lay->addWidget(scroll, 1);

    // Pagination footer
    auto* pager = new QHBoxLayout();
    auto* prevBtn = new QPushButton("← Previous", this);
    prevBtn->setEnabled(false);
    auto* pageLbl = new QLabel("Page 1 of 1 (Mock catalog — real multi-provider queries planned)", this);
    pageLbl->setObjectName("MutedText");
    auto* nextBtn = new QPushButton("Next →", this);
    nextBtn->setEnabled(false);
    pager->addWidget(prevBtn);
    pager->addStretch();
    pager->addWidget(pageLbl);
    pager->addStretch();
    pager->addWidget(nextBtn);
    lay->addLayout(pager);

    connect(m_search, &QLineEdit::textChanged, this, &ContentBrowserPage::rebuildCards);
    connect(m_typeCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildCards);
    connect(m_sourceCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildCards);
    connect(m_mcVerCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildCards);
    connect(m_loaderCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildCards);
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildCards);
    connect(m_compatOnlyChk, &QCheckBox::toggled, this, &ContentBrowserPage::rebuildCards);
    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        m_state->addLog(LogSeverity::Info, "Launcher", "Refreshed mock content browser catalog (no live API calls in Milestone 1).");
        rebuildCards();
    });
    connect(m_state, &AppState::offlineModeChanged, this, &ContentBrowserPage::rebuildCards);
    connect(m_state, &AppState::selectionChanged, this, &ContentBrowserPage::rebuildCards);

    rebuildCards();
}

void ContentBrowserPage::rebuildCards() {
    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }

    const QString q = m_search->text().trimmed();
    const int typeIdx = m_typeCombo->currentIndex();
    const QString src = m_sourceCombo->currentText();
    const QString mcVer = m_mcVerCombo->currentText();
    const QString ldr = m_loaderCombo->currentText();
    const bool compatOnly = m_compatOnlyChk->isChecked();
    const bool offline = m_state->isOfflineMode();

    int shown = 0;
    for (const auto& p : m_state->contentProjects()) {
        if (typeIdx > 0 && static_cast<int>(p.type) != (typeIdx - 1)) continue;
        if (src != "All Sources" && !p.sources.contains(src)) continue;
        if (mcVer != "Any MC Version" && !p.supportedMcVersions.contains(mcVer)) continue;
        if (ldr != "Any Loader" && !p.supportedLoaders.contains(ldr)) continue;
        if (compatOnly && !p.compatibleWithSelected) continue;
        if (!q.isEmpty()) {
            const QString hay = p.name + " " + p.author + " " + p.summary + " " + p.categories.join(" ");
            if (!hay.contains(q, Qt::CaseInsensitive)) continue;
        }

        auto* card = new QFrame(this);
        card->setObjectName("Card");
        auto* hl = new QHBoxLayout(card);
        hl->setContentsMargins(14, 10, 14, 10);
        hl->setSpacing(12);

        auto* icon = new QLabel(card);
        icon->setPixmap(IconFactory::projectPixmap(p.name, p.iconColor, p.type, 44));
        hl->addWidget(icon, 0, Qt::AlignTop);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(4);

        auto* titleRow = new QHBoxLayout();
        titleRow->setSpacing(6);
        auto* nameLbl = new QLabel(p.name, card);
        nameLbl->setObjectName("SectionTitle");
        auto* authLbl = new QLabel("by " + p.author, card);
        authLbl->setObjectName("MutedText");
        titleRow->addWidget(nameLbl);
        titleRow->addWidget(authLbl);
        titleRow->addWidget(new Badge(contentTypeName(p.type), BadgeTone::Pink, card));
        titleRow->addWidget(new Badge(
            p.sources.size() > 1 ? QString("%1 (+%2)").arg(p.primarySource).arg(p.sources.size() - 1) : p.primarySource,
            BadgeTone::Info, card));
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
        metaRow->addWidget(new Badge(p.compatibleWithSelected ? "Compatible" : "Target Mismatch",
                                     p.compatibleWithSelected ? BadgeTone::Green : BadgeTone::Warning, card));
        metaRow->addWidget(new Badge(modSideName(p.side), BadgeTone::Neutral, card));
        const DataFreshness effFresh = offline
                                           ? (p.freshness == DataFreshness::Online ? DataFreshness::Cached : p.freshness)
                                           : p.freshness;
        metaRow->addWidget(new Badge(freshnessName(effFresh),
                                     effFresh == DataFreshness::Online ? BadgeTone::Green : BadgeTone::Neutral, card));
        auto* verInfo = new QLabel(QString("v%1  •  MC: %2  •  %3 downloads")
                                       .arg(p.latestVersion, p.supportedMcVersions.join(", "), p.downloadsText), card);
        verInfo->setObjectName("MutedText");
        metaRow->addWidget(verInfo);
        metaRow->addStretch();
        mid->addLayout(metaRow);

        hl->addLayout(mid, 1);

        // Right Action Cluster
        auto* right = new QVBoxLayout();
        right->setSpacing(6);
        auto* instBtn = new QPushButton(p.installedInSelected ? "Installed / Update" : "Install", card);
        instBtn->setObjectName(p.installedInSelected ? "" : "PrimaryBtn");
        auto* detailsBtn = new QPushButton("Details", card);
        auto* bulkBtn = new QPushButton("Bulk Install...", card);

        ContentProject projCopy = p;
        connect(detailsBtn, &QPushButton::clicked, this, [this, projCopy]() {
            ContentDetailDialog dlg(projCopy, m_state, this);
            dlg.exec();
        });
        connect(instBtn, &QPushButton::clicked, this, [this, projCopy]() {
            DependencyDialog dlg(projCopy, m_state->selectedTarget(), this);
            if (dlg.exec() == QDialog::Accepted) {
                m_state->addTask({"t-dl-" + projCopy.canonicalId,
                                  "Install " + projCopy.name + " (Mock)",
                                  m_state->selectedTarget() ? m_state->selectedTarget()->name : "Target",
                                  "Download", TaskState::Completed, 100, "—", "1.4 MB", "1.4 MB", "Done", ""});
            }
        });
        connect(bulkBtn, &QPushButton::clicked, this, [this, projCopy]() {
            BulkInstallDialog dlg(projCopy, m_state, this);
            if (dlg.exec() == QDialog::Accepted) {
                const auto names = dlg.selectedTargetNames();
                if (!names.isEmpty()) {
                    QMessageBox::information(this, "Bulk Install Queued (Mock)",
                                             QString("Simulated bulk install of '%1' into %2 target(s).").arg(projCopy.name).arg(names.size()));
                }
            }
        });

        right->addWidget(instBtn);
        right->addWidget(detailsBtn);
        right->addWidget(bulkBtn);
        right->addStretch();
        hl->addLayout(right);

        m_cardsLay->addWidget(card);
        ++shown;
    }

    if (shown == 0) {
        m_cardsLay->addWidget(new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            "No Matching Content Found",
            "Try clearing search terms or relaxing the Minecraft version, loader, or compatibility filters.",
            "", this));
    }

    m_statusLabel->setText(QString("%1 project(s)  •  %2")
                               .arg(shown)
                               .arg(offline ? "Offline (Cached metadata only)" : "Online (Mock Catalog)"));
}

} // namespace hiko
