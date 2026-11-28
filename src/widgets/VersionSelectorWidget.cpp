#include "VersionSelectorWidget.h"
#include "Badge.h"
#include "IconFactory.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace hiko {

VersionSelectorPopup::VersionSelectorPopup(AppState* state, QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Select Minecraft Version or Instance");
    setMinimumSize(620, 520);
    resize(680, 560);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Select Launch Target (Versions & Instances)", this);
    title->setObjectName("SectionTitle");
    m_countLabel = new QLabel(this);
    m_countLabel->setObjectName("MutedText");
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(m_countLabel);
    root->addLayout(hdr);

    // Search + Loader + Installed Only
    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(8);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("Search version, loader, or instance name (e.g. 1.21.4, Fabric, Sakura)...");
    m_search->setClearButtonEnabled(true);

    m_loaderFilter = new QComboBox(this);
    m_loaderFilter->addItems({"All Loaders", "Vanilla", "Fabric", "Forge", "NeoForge"});

    m_installedOnly = new QCheckBox("Installed only", this);

    topRow->addWidget(m_search, 1);
    topRow->addWidget(m_loaderFilter);
    topRow->addWidget(m_installedOnly);
    root->addLayout(topRow);

    // Category filter chips
    auto* chipsRow = new QHBoxLayout();
    chipsRow->setSpacing(6);
    auto* group = new QButtonGroup(this);
    group->setExclusive(true);

    auto makeChip = [&](const QString& text, bool checked = false) {
        auto* btn = new QPushButton(text, this);
        btn->setObjectName("FilterChip");
        btn->setCheckable(true);
        btn->setChecked(checked);
        group->addButton(btn);
        chipsRow->addWidget(btn);
        connect(btn, &QPushButton::clicked, this, &VersionSelectorPopup::rebuildList);
        return btn;
    };

    m_chipAll = makeChip("All", true);
    m_chipInstances = makeChip("Custom Instances");
    m_chipRelease = makeChip("Releases");
    m_chipModded = makeChip("Modded");
    m_chipSnapshot = makeChip("Snapshots");
    m_chipHistorical = makeChip("Historical");
    chipsRow->addStretch();
    root->addLayout(chipsRow);

    // Visual List
    m_list = new QListWidget(this);
    m_list->setSpacing(3);
    m_list->setUniformItemSizes(false);
    root->addWidget(m_list, 1);

    // Footer buttons
    auto* footer = new QHBoxLayout();
    auto* legend = new QLabel("Green dot = Installed  •  Grey dot = Available to install  •  Pink dot = Running (Mock)", this);
    legend->setObjectName("MutedText");
    auto* closeBtn = new QPushButton("Close", this);
    auto* selectBtn = new QPushButton("Select Target", this);
    selectBtn->setObjectName("PrimaryBtn");
    footer->addWidget(legend);
    footer->addStretch();
    footer->addWidget(closeBtn);
    footer->addWidget(selectBtn);
    root->addLayout(footer);

    connect(m_search, &QLineEdit::textChanged, this, &VersionSelectorPopup::rebuildList);
    connect(m_loaderFilter, &QComboBox::currentIndexChanged, this, &VersionSelectorPopup::rebuildList);
    connect(m_installedOnly, &QCheckBox::toggled, this, &VersionSelectorPopup::rebuildList);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(selectBtn, &QPushButton::clicked, this, [this]() {
        if (auto* item = m_list->currentItem()) {
            const QString id = item->data(Qt::UserRole).toString();
            m_state->setSelectedTarget(id);
            emit targetSelected(id);
            accept();
        }
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString id = item->data(Qt::UserRole).toString();
        m_state->setSelectedTarget(id);
        emit targetSelected(id);
        accept();
    });

    rebuildList();
}

void VersionSelectorPopup::rebuildList() {
    m_list->clear();
    const QString q = m_search->text().trimmed();
    const QString loaderStr = m_loaderFilter->currentText();
    const bool instOnly = m_installedOnly->isChecked();

    int shown = 0;
    for (const auto& t : m_state->targets()) {
        if (instOnly && !t.installed) continue;
        if (loaderStr != "All Loaders" && loaderName(t.loader) != loaderStr) continue;

        if (m_chipInstances->isChecked() && !t.isInstance) continue;
        if (m_chipRelease->isChecked() && (t.isInstance || t.category != VersionCategory::Release)) continue;
        if (m_chipModded->isChecked() && t.loader == LoaderType::Vanilla) continue;
        if (m_chipSnapshot->isChecked() && t.category != VersionCategory::Snapshot) continue;
        if (m_chipHistorical->isChecked() && t.category != VersionCategory::Historical) continue;

        if (!q.isEmpty()) {
            const QString haystack = t.name + " " + t.mcVersion + " " + loaderName(t.loader) + " " + t.groupName;
            if (!haystack.contains(q, Qt::CaseInsensitive)) continue;
        }

        auto* item = new QListWidgetItem(m_list);
        item->setData(Qt::UserRole, t.id);

        auto* rowWidget = new QWidget(m_list);
        auto* h = new QHBoxLayout(rowWidget);
        h->setContentsMargins(8, 6, 8, 6);
        h->setSpacing(10);

        auto* iconLbl = new QLabel(rowWidget);
        iconLbl->setPixmap(IconFactory::targetIcon(t, 32));
        iconLbl->setFixedSize(34, 34);
        h->addWidget(iconLbl);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(2);
        auto* nameLbl = new QLabel(t.name, rowWidget);
        nameLbl->setStyleSheet("font-weight: 600;");
        QString meta = QString("MC %1  •  %2%3")
                           .arg(t.mcVersion, loaderName(t.loader),
                                t.loaderVersion.isEmpty() ? "" : (" " + t.loaderVersion));
        if (t.isInstance) meta += QString("  •  %1 mods").arg(t.mods.size());
        auto* metaLbl = new QLabel(meta, rowWidget);
        metaLbl->setObjectName("MutedText");
        mid->addWidget(nameLbl);
        mid->addWidget(metaLbl);
        h->addLayout(mid, 1);

        if (t.isInstance) {
            h->addWidget(new Badge("Instance", BadgeTone::Pink, rowWidget));
        } else {
            h->addWidget(new Badge(versionCategoryName(t.category), BadgeTone::Neutral, rowWidget));
        }
        h->addWidget(new Badge(t.installed ? "Installed" : "Available",
                               t.installed ? BadgeTone::Green : BadgeTone::Neutral, rowWidget));

        item->setSizeHint(rowWidget->sizeHint() + QSize(0, 4));
        m_list->addItem(item);
        m_list->setItemWidget(item, rowWidget);

        if (t.id == m_state->selectedTargetId()) {
            m_list->setCurrentItem(item);
        }
        ++shown;
    }

    m_countLabel->setText(QString("%1 of %2 entries shown").arg(shown).arg(m_state->targets().size()));
}

} // namespace hiko
