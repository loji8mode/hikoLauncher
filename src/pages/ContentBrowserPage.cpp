#include "ContentBrowserPage.h"
#include "../core/DirectoryOpener.h"
#include "../core/HtmlSanitizer.h"
#include "../core/MissingDependencyService.h"
#include "../dialogs/ContentDetailDialog.h"
#include "../dialogs/ContentUpdateDialog.h"
#include "../dialogs/CopyContentDialog.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/DependencyDialog.h"
#include "../dialogs/MissingDependenciesDialog.h"
#include "../dialogs/ModpackInstallDialog.h"
#include "../dialogs/SecondaryManagerDialogs.h"
#include "../dialogs/TemplateEditorDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"

#include <QAbstractItemView>
#include <QDesktopServices>
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPixmap>
#include <QScrollArea>
#include <QShowEvent>
#include <QSplitter>
#include <QSqlQuery>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QUrl>
#include <QWidgetAction>
#include <algorithm>

namespace hiko {

namespace {

// Native Qt QComboBox that elides long & Unicode labels cleanly within SC_ComboBoxEditField
// (preventing clipping against the dropdown arrow in Dark/Light themes) and widens its popup
// view so full preset/profile names render cleanly with tooltips (§14).
class ElidingComboBox final : public QComboBox {
public:
    explicit ElidingComboBox(QWidget* parent = nullptr) : QComboBox(parent) {
        setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        setMinimumContentsLength(6);
        if (auto* v = view()) {
            v->setTextElideMode(Qt::ElideNone);
        }
    }

    QSize minimumSizeHint() const override {
        return QSize(90, QComboBox::minimumSizeHint().height());
    }

    QSize sizeHint() const override {
        const QSize base = QComboBox::sizeHint();
        return QSize(qBound(120, base.width(), 240), base.height());
    }

    void showPopup() override {
        if (auto* v = view()) {
            const QFontMetrics fm(v->font());
            int maxW = width();
            for (int i = 0; i < count(); ++i) {
                const int w = fm.horizontalAdvance(itemText(i)) + 40;
                if (w > maxW) maxW = w;
            }
            v->setMinimumWidth(qBound(width(), maxW, 480));
        }
        QComboBox::showPopup();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QStylePainter p(this);
        p.setPen(palette().color(QPalette::Text));

        QStyleOptionComboBox opt;
        initStyleOption(&opt);

        p.drawComplexControl(QStyle::CC_ComboBox, opt);

        const QRect editRect = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
        const QRect arrowRect = style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxArrow, this);
        const int rightEdge = arrowRect.isValid() && arrowRect.left() > editRect.left()
                                  ? qMin(editRect.right(), arrowRect.left() - 6)
                                  : (editRect.right() - 6);
        const QRect textRect(editRect.left() + 4, editRect.top(), qMax(20, rightEdge - editRect.left() - 4), editRect.height());

        const int iconPad = opt.currentIcon.isNull() ? 0 : (opt.iconSize.width() + 6);
        const int availW = qMax(16, textRect.width() - iconPad);
        opt.currentText = fontMetrics().elidedText(opt.currentText, Qt::ElideRight, availW);

        p.save();
        p.setClipRect(textRect);
        p.drawControl(QStyle::CE_ComboBoxLabel, opt);
        p.restore();
    }
};

QString formatCompactNumber(qint64 n) {
    if (n >= 1000000) return QString("%1M").arg(n / 1000000.0, 0, 'f', 1);
    if (n >= 1000) return QString("%1K").arg(n / 1000.0, 0, 'f', 1);
    return QString::number(n);
}

QString compatBadgeShortText(LocalCompatStatus st) {
    switch (st) {
        case LocalCompatStatus::Compatible: return "Compatible";
        case LocalCompatStatus::Incompatible: return "Incompatible";
        case LocalCompatStatus::MissingDependency: return "Missing Dep";
        case LocalCompatStatus::DisabledDependency: return "Disabled Dep";
        case LocalCompatStatus::DuplicateModId: return "Duplicate ID";
        case LocalCompatStatus::UnknownCompatibility: return "Unknown";
    }
    return "Unknown";
}

QString compatSubColor(LocalCompatStatus st) {
    switch (st) {
        case LocalCompatStatus::Compatible: return "#72D6A0";
        case LocalCompatStatus::Incompatible:
        case LocalCompatStatus::DuplicateModId: return "#E57373";
        case LocalCompatStatus::MissingDependency:
        case LocalCompatStatus::DisabledDependency: return "#E6B86A";
        case LocalCompatStatus::UnknownCompatibility: return {};
    }
    return {};
}

} // namespace

ContentBrowserPage::ContentBrowserPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state), m_targetProfileId(state->browseTargetProfileId()) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 12);
    root->setSpacing(10);

    // ================= 1. Top Control Panel (Destination Profile + Presets) =================
    auto* topBar = new QFrame(this);
    topBar->setObjectName("Card");
    auto* topLay = new QHBoxLayout(topBar);
    topLay->setContentsMargins(12, 8, 12, 8);
    topLay->setSpacing(8);

    auto* dstLbl = new QLabel("Target Profile:", topBar);
    dstLbl->setStyleSheet("font-weight: 600;");
    m_profileCombo = new ElidingComboBox(topBar);
    m_profileCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_profileCombo->setMinimumWidth(90);
    m_profileCombo->setMaximumWidth(280);

    m_profileCompatBadge = new Badge("No Target", BadgeTone::Neutral, topBar);

    auto* newProfBtn = new QPushButton("+ New Profile", topBar);
    newProfBtn->setObjectName("PrimaryBtn");
    newProfBtn->setToolTip("Create a new Minecraft profile directly from Browse");

    auto* sep = new QFrame(topBar);
    sep->setFrameShape(QFrame::VLine);
    sep->setFixedHeight(22);

    auto* preLbl = new QLabel("Preset:", topBar);
    preLbl->setStyleSheet("font-weight: 600;");
    m_presetCombo = new ElidingComboBox(topBar);
    m_presetCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_presetCombo->setMinimumWidth(90);
    m_presetCombo->setMaximumWidth(280);
    connect(m_presetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx >= 0) {
            const QString tip = m_presetCombo->itemData(idx, Qt::ToolTipRole).toString();
            m_presetCombo->setToolTip(tip.isEmpty() ? m_presetCombo->itemText(idx) : tip);
        }
    });

    m_applyPresetBtn = new QPushButton("Apply", topBar);
    m_applyPresetBtn->setObjectName("PinkBtn");
    m_applyPresetBtn->setToolTip("Preview and apply the selected reusable preset to compatible profile(s)");

    auto* presetMenuBtn = new QPushButton("Presets ▾", topBar);
    presetMenuBtn->setToolTip("Create, edit, rename, duplicate, or delete presets");

    topLay->addWidget(dstLbl);
    topLay->addWidget(m_profileCombo, 1);
    topLay->addWidget(m_profileCompatBadge);
    topLay->addWidget(newProfBtn);
    topLay->addSpacing(4);
    topLay->addWidget(sep);
    topLay->addSpacing(4);
    topLay->addWidget(preLbl);
    topLay->addWidget(m_presetCombo, 1);
    topLay->addWidget(m_applyPresetBtn);
    topLay->addWidget(presetMenuBtn);
    root->addWidget(topBar);

    // ================= 2 & 3. Main Split: Available Browser (Left) + Real Installed Content (Right) =================
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(10);

    // -------- Left/Center Area: Categories + Search/Filters + Preview Catalog --------
    auto* browsePane = new QWidget(splitter);
    auto* browseLay = new QVBoxLayout(browsePane);
    browseLay->setContentsMargins(0, 0, 0, 0);
    browseLay->setSpacing(8);

    auto* catRow = new QHBoxLayout();
    catRow->setSpacing(6);
    m_catGroup = new QButtonGroup(this);
    m_catGroup->setExclusive(true);

    struct CatDef { ContentType type; QString label; };
    const QVector<CatDef> primaryCats = {
        {ContentType::Mod, "Mods"},
        {ContentType::ShaderPack, "Shaders"},
        {ContentType::ResourcePack, "Resource Packs"},
        {ContentType::Modpack, "Modpacks"}
    };
    for (int i = 0; i < primaryCats.size(); ++i) {
        auto* btn = new QPushButton(primaryCats[i].label, browsePane);
        btn->setObjectName("CategoryTab");
        btn->setCheckable(true);
        btn->setChecked(i == 0);
        btn->setCursor(Qt::PointingHandCursor);
        m_catGroup->addButton(btn, static_cast<int>(primaryCats[i].type));
        catRow->addWidget(btn);
    }

    m_moreCatBtn = new QPushButton("More ▾", browsePane);
    m_moreCatBtn->setObjectName("CategoryTab");
    m_moreCatBtn->setCheckable(true);
    m_moreCatBtn->setCursor(Qt::PointingHandCursor);
    catRow->addWidget(m_moreCatBtn);

    m_repoUrlBtn = new QPushButton("Repo / URL...", browsePane);
    m_repoUrlBtn->setObjectName("FilterChip");
    m_repoUrlBtn->setToolTip("Inspect a GitHub/GitLab repository's releases or import a direct HTTPS archive URL");
    catRow->addWidget(m_repoUrlBtn);

    catRow->addStretch();

    m_statusLabel = new QLabel(browsePane);
    m_statusLabel->setObjectName("MutedText");
    catRow->addWidget(m_statusLabel);
    browseLay->addLayout(catRow);

    auto* searchRow = new QHBoxLayout();
    searchRow->setSpacing(6);
    m_search = new QLineEdit(browsePane);
    m_search->setPlaceholderText("Search Modrinth...");
    m_search->setClearButtonEnabled(true);

    m_sortCombo = new QComboBox(browsePane);
    m_sortCombo->setMaximumWidth(126);
    m_sortCombo->addItem("Relevance", static_cast<int>(SearchSortMode::Relevance));
    m_sortCombo->addItem("Most Downloads", static_cast<int>(SearchSortMode::Downloads));
    m_sortCombo->addItem("Recently Updated", static_cast<int>(SearchSortMode::Updated));
    m_sortCombo->addItem("Newest", static_cast<int>(SearchSortMode::Newest));
    m_sortCombo->addItem("Most Followed", static_cast<int>(SearchSortMode::Followers));

    m_compatToggleBtn = new QPushButton("Compatible", browsePane);
    m_compatToggleBtn->setObjectName("FilterChip");
    m_compatToggleBtn->setCheckable(true);
    m_compatToggleBtn->setChecked(true);
    m_compatToggleBtn->setToolTip("Filter results to target profile's Minecraft version & loader");

    m_filtersBtn = new QPushButton("Filters ▾", browsePane);
    m_filtersBtn->setToolTip("Minecraft version, loader, and category filters");

    m_curseForgeBtn = new QPushButton(QIcon(IconFactory::providerIcon(ProviderId::CurseForge, 14)),
                                      "CurseForge ↗", browsePane);
    m_curseForgeBtn->setObjectName("FilterChip");
    m_curseForgeBtn->setCursor(Qt::PointingHandCursor);
    m_curseForgeBtn->setToolTip("Open the official CurseForge Minecraft website in your browser (uses your current search query if entered). Download files manually and import them via + Add.");
    connect(m_curseForgeBtn, &QPushButton::clicked, this, [this]() {
        const QUrl webUrl = HtmlSanitizer::buildCurseForgeWebsiteUrl(buildCurrentQuery(0, false));
        if (!QDesktopServices::openUrl(webUrl)) {
            QMessageBox::warning(this, "Open CurseForge Website",
                                 "Could not launch your web browser for:\n" + webUrl.toString());
        }
    });

    m_refreshSearchBtn = new QPushButton("↻", browsePane);
    m_refreshSearchBtn->setObjectName("MiniBtn");
    m_refreshSearchBtn->setFixedSize(28, 28);
    m_refreshSearchBtn->setToolTip("Refresh online results (bypass cache)");

    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_sortCombo);
    searchRow->addWidget(m_compatToggleBtn);
    searchRow->addWidget(m_filtersBtn);
    searchRow->addWidget(m_curseForgeBtn);
    searchRow->addWidget(m_refreshSearchBtn);
    browseLay->addLayout(searchRow);

    // Dynamic status banner (offline / cache / rate limit / filter override)
    m_bannerFrame = new QFrame(browsePane);
    m_bannerFrame->setObjectName("BannerInfo");
    auto* dnLay = new QHBoxLayout(m_bannerFrame);
    dnLay->setContentsMargins(10, 6, 10, 6);
    dnLay->setSpacing(8);
    m_bannerLabel = new QLabel(m_bannerFrame);
    m_bannerLabel->setWordWrap(true);
    dnLay->addWidget(m_bannerLabel, 1);
    m_bannerFrame->setVisible(false);
    browseLay->addWidget(m_bannerFrame);

    auto* scroll = new QScrollArea(browsePane);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* container = new QWidget(scroll);
    container->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(7);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    browseLay->addWidget(scroll, 1);

    splitter->addWidget(browsePane);

    // -------- Right Panel: Real Installed Content Manager --------
    auto* instPane = new QFrame(splitter);
    instPane->setObjectName("Card");
    instPane->setMinimumWidth(340);
    auto* instLay = new QVBoxLayout(instPane);
    instLay->setContentsMargins(12, 10, 12, 10);
    instLay->setSpacing(7);

    auto* instHdr = new QHBoxLayout();
    m_installedTitleLbl = new QLabel("Installed Mods (0)", instPane);
    m_installedTitleLbl->setObjectName("SectionTitle");
    m_instAddBtn = new QPushButton("+ Add", instPane);
    m_instAddBtn->setObjectName("MiniPrimaryBtn");
    m_instAddBtn->setToolTip("Add local files into this profile's real content folder");
    m_instRefreshBtn = new QPushButton("↻", instPane);
    m_instRefreshBtn->setObjectName("MiniBtn");
    m_instRefreshBtn->setFixedSize(28, 24);
    m_instRefreshBtn->setToolTip("Refresh local files from disk");
    m_instOpenDirBtn = new QPushButton("Folder", instPane);
    m_instOpenDirBtn->setObjectName("MiniBtn");
    m_instOpenDirBtn->setToolTip("Open this content folder in file manager");
    instHdr->addWidget(m_installedTitleLbl, 1);
    instHdr->addWidget(m_instAddBtn);
    instHdr->addWidget(m_instRefreshBtn);
    instHdr->addWidget(m_instOpenDirBtn);
    instLay->addLayout(instHdr);

    // Independent installed content category switcher
    auto* instCatRow = new QHBoxLayout();
    instCatRow->setSpacing(4);
    m_instCatGroup = new QButtonGroup(this);
    m_instCatGroup->setExclusive(true);
    const QVector<CatDef> instCats = {
        {ContentType::Mod, "Mods"},
        {ContentType::ShaderPack, "Shaders"},
        {ContentType::ResourcePack, "Resources"}
    };
    for (int i = 0; i < instCats.size(); ++i) {
        auto* chip = new QPushButton(instCats[i].label, instPane);
        chip->setObjectName("FilterChip");
        chip->setCheckable(true);
        chip->setChecked(i == 0);
        chip->setCursor(Qt::PointingHandCursor);
        m_instCatGroup->addButton(chip, static_cast<int>(instCats[i].type));
        instCatRow->addWidget(chip);
    }
    m_instMoreBtn = new QPushButton("More ▾", instPane);
    m_instMoreBtn->setObjectName("FilterChip");
    m_instMoreBtn->setCheckable(true);
    m_instMoreBtn->setCursor(Qt::PointingHandCursor);
    instCatRow->addWidget(m_instMoreBtn);
    instCatRow->addStretch();
    instLay->addLayout(instCatRow);

    // World selector row (shown only when Installed category == Data Packs)
    m_instWorldRow = new QWidget(instPane);
    auto* wRowLay = new QHBoxLayout(m_instWorldRow);
    wRowLay->setContentsMargins(0, 0, 0, 0);
    wRowLay->setSpacing(6);
    auto* wLbl = new QLabel("World:", m_instWorldRow);
    wLbl->setStyleSheet("font-weight: 600;");
    m_instWorldCombo = new QComboBox(m_instWorldRow);
    wRowLay->addWidget(wLbl);
    wRowLay->addWidget(m_instWorldCombo, 1);
    m_instWorldRow->setVisible(false);
    instLay->addWidget(m_instWorldRow);

    // Search + Bulk actions row
    m_instSearch = new QLineEdit(instPane);
    m_instSearch->setPlaceholderText("Filter installed files (or drag & drop here)...");
    m_instSearch->setClearButtonEnabled(true);
    instLay->addWidget(m_instSearch);

    auto* bulkRow = new QHBoxLayout();
    bulkRow->setSpacing(5);
    m_checkUpdatesBtn = new QPushButton("Check Updates", instPane);
    m_checkUpdatesBtn->setToolTip("Check installed content for newer compatible releases (never changes MC or loader)");
    m_updateAllBtn = new QPushButton("Update All", instPane);
    m_updateAllBtn->setEnabled(false);
    m_updateAllBtn->setToolTip("Resolve and preview all compatible updates together");
    auto* bulkMenuBtn = new QPushButton("Bulk ▾", instPane);
    bulkRow->addWidget(m_checkUpdatesBtn);
    bulkRow->addWidget(m_updateAllBtn);
    bulkRow->addStretch();
    bulkRow->addWidget(bulkMenuBtn);
    instLay->addLayout(bulkRow);

    m_installMissingDepsBtn = new QPushButton("Install Missing Dependencies", instPane);
    m_installMissingDepsBtn->setEnabled(false);
    m_installMissingDepsBtn->setToolTip("Automatically resolve and install missing required dependencies for the selected Browse profile");
    instLay->addWidget(m_installMissingDepsBtn);

    m_installedList = new QListWidget(instPane);
    m_installedList->setResizeMode(QListView::Adjust);
    m_installedList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_installedList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_installedList->setSpacing(2);
    m_installedList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_installedList->setAcceptDrops(true);
    m_installedList->viewport()->setAcceptDrops(true);
    m_installedList->installEventFilter(this);
    m_installedList->viewport()->installEventFilter(this);
    instLay->addWidget(m_installedList, 1);

    m_installedLockLbl = new QLabel(instPane);
    m_installedLockLbl->setObjectName("MutedText");
    m_installedLockLbl->setWordWrap(true);
    instLay->addWidget(m_installedLockLbl);

    splitter->addWidget(instPane);
    splitter->setStretchFactor(0, 60);
    splitter->setStretchFactor(1, 40);
    splitter->setSizes({610, 410});

    root->addWidget(splitter, 1);

    // ================= Signal Connections =================
    m_debounceTimer.setSingleShot(true);
    m_debounceTimer.setInterval(350);
    connect(&m_debounceTimer, &QTimer::timeout, this, [this]() { triggerSearchNow(false, false); });

    connect(m_profileCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx < 0) return;
        m_targetProfileId = m_profileCombo->itemData(idx).toString();
        m_state->setBrowseTargetProfileId(m_targetProfileId);
        m_filterMcVer = "Profile Default";
        m_filterLoader = "Profile Default";
        if (const auto* prof = targetProfile()) {
            static_cast<Badge*>(m_profileCompatBadge)->setBadge(
                QString("%1 • %2").arg(prof->mcVersion, loaderName(prof->loader)), BadgeTone::Green);
            if (!m_state->isOfflineMode()) {
                m_state->contentBrowserManager().identifyInstalledContent(prof->id);
            }
        } else {
            static_cast<Badge*>(m_profileCompatBadge)->setBadge("No Target", BadgeTone::Neutral);
        }
        m_lastUpdateReport = m_state->contentUpdateService().lastReportForProfile(m_targetProfileId);
        const int updCount = m_lastUpdateReport.updatableCount();
        m_updateAllBtn->setText(updCount > 0 ? QString("Update All (%1)").arg(updCount) : QString("Update All"));
        m_updateAllBtn->setEnabled(updCount > 0);
        m_updateAllBtn->setObjectName(updCount > 0 ? "PrimaryBtn" : "");
        m_updateAllBtn->style()->unpolish(m_updateAllBtn);
        m_updateAllBtn->style()->polish(m_updateAllBtn);
        if (isVisible() || m_initialSearchTriggered) triggerSearchNow(false, false);
        rebuildInstalledWorldSelector();
        rebuildInstalledPanel();
    });

    connect(newProfBtn, &QPushButton::clicked, this, [this]() {
        CreateInstanceDialog dlg(m_state, "", false, this);
        if (dlg.exec() == QDialog::Accepted && !dlg.createdInstanceId().isEmpty()) {
            m_targetProfileId = dlg.createdInstanceId();
            m_state->setBrowseTargetProfileId(m_targetProfileId);
            rebuildProfileSelector();
            if (isVisible() || m_initialSearchTriggered) triggerSearchNow(false, false);
            rebuildInstalledWorldSelector();
            rebuildInstalledPanel();
        }
    });

    connect(m_applyPresetBtn, &QPushButton::clicked, this, [this]() {
        const QString pid = m_presetCombo->currentData().toString();
        const auto* preset = m_state->presetService().findPreset(pid);
        if (!preset) return;
        ApplyTemplatePreviewDialog dlg(*preset, m_state, m_targetProfileId, this);
        dlg.exec();
    });

    connect(presetMenuBtn, &QPushButton::clicked, this, [this, presetMenuBtn]() {
        const QString pid = m_presetCombo->currentData().toString();
        const ContentPreset* curPreset = m_state->presetService().findPreset(pid);

        QMenu menu(this);
        menu.addAction("Create New Preset...", [this]() {
            TemplateEditorDialog dlg(m_state, nullptr, this);
            if (dlg.exec() == QDialog::Accepted) {
                QString err;
                if (m_state->presetService().createPreset(dlg.resultPreset(), &err).isEmpty()) {
                    QMessageBox::warning(this, "Create Preset Failed", err);
                }
            }
        });
        menu.addAction("Create Preset from Current Profile...", [this]() {
            const auto* prof = targetProfile();
            if (!prof) return;
            bool ok = false;
            const QString name = QInputDialog::getText(this, "Create Preset from Profile", "Preset name:",
                                                       QLineEdit::Normal, prof->name + " Preset", &ok);
            if (ok && !name.trimmed().isEmpty()) {
                QString err;
                if (m_state->presetService().createPresetFromProfile(prof->id, name.trimmed(), false, &err).isEmpty()) {
                    QMessageBox::warning(this, "Create Preset Failed", err);
                } else {
                    emit m_state->toastRequested("Preset Created", QString("Saved reusable preset '%1'.").arg(name.trimmed()));
                }
            }
        });
        QStringList selInstalledRels;
        for (auto* it : m_installedList->selectedItems()) selInstalledRels << it->data(Qt::UserRole).toString();
        if (!selInstalledRels.isEmpty()) {
            menu.addAction(QString("Create Preset from Selected Content (%1)...").arg(selInstalledRels.size()),
                           [this, selInstalledRels]() {
                               const auto* prof = targetProfile();
                               if (!prof) return;
                               bool ok = false;
                               const QString name = QInputDialog::getText(this, "Create Preset from Selection", "Preset name:",
                                                                          QLineEdit::Normal, "Custom Selection Preset", &ok);
                               if (ok && !name.trimmed().isEmpty()) {
                                   QString err;
                                   if (m_state->presetService().createPresetFromSelectedItems(
                                           prof->id, selInstalledRels, name.trimmed(), &err).isEmpty()) {
                                       QMessageBox::warning(this, "Create Preset Failed", err);
                                   }
                               }
                           });
        }
        menu.addSeparator();
        menu.addAction("Import Preset (.hikopreset.zip)...", [this]() {
            const QString f = QFileDialog::getOpenFileName(
                this, "Import Preset Archive", QString(), "hikoLauncher Presets (*.hikopreset.zip *.zip);;All Files (*)");
            if (f.isEmpty()) return;
            const auto res = m_state->presetService().importPreset(f);
            if (!res.ok) {
                QMessageBox::warning(this, "Import Preset Failed", res.errorMessage);
                return;
            }
            QString msg = QString("Imported preset '%1' (%2 entries).").arg(res.preset.name).arg(res.preset.entries.size());
            if (!res.missingLocalFiles.isEmpty()) {
                msg += QString("\n\nWarning — %1 local file(s) were missing from the archive:\n• %2")
                           .arg(res.missingLocalFiles.size()).arg(res.missingLocalFiles.join("\n• "));
            }
            QMessageBox::information(this, "Preset Imported", msg);
        });
        if (curPreset) {
            ContentPreset copy = *curPreset;
            menu.addAction("Export Selected Preset...", [this, pid, copy]() {
                const QString defName = QDir::homePath() + "/" + copy.name.simplified().replace(' ', '_') + ".hikopreset.zip";
                const QString dst = QFileDialog::getSaveFileName(this, "Export Preset Archive", defName,
                                                                 "hikoLauncher Presets (*.hikopreset.zip *.zip)");
                if (dst.isEmpty()) return;
                QString err;
                if (!m_state->presetService().exportPreset(pid, dst, &err)) {
                    QMessageBox::warning(this, "Export Preset Failed", err);
                } else {
                    emit m_state->toastRequested("Preset Exported", QString("Exported '%1'.").arg(copy.name));
                }
            });
            menu.addSeparator();
            menu.addAction("Edit Selected Preset...", [this, copy]() {
                TemplateEditorDialog dlg(m_state, &copy, this);
                if (dlg.exec() == QDialog::Accepted) {
                    QString err;
                    if (!m_state->presetService().updatePreset(dlg.resultPreset(), &err)) {
                        QMessageBox::warning(this, "Update Preset Failed", err);
                    }
                }
            });
            menu.addAction("Rename Preset...", [this, pid, copy]() {
                bool ok = false;
                const QString n = QInputDialog::getText(this, "Rename Preset", "New preset name:",
                                                        QLineEdit::Normal, copy.name, &ok);
                if (ok && !n.trimmed().isEmpty()) {
                    QString err;
                    if (!m_state->presetService().renamePreset(pid, n.trimmed(), &err)) {
                        QMessageBox::warning(this, "Rename Preset Failed", err);
                    }
                }
            });
            menu.addAction("Duplicate Preset", [this, pid]() {
                QString err;
                if (m_state->presetService().duplicatePreset(pid, QString(), &err).isEmpty()) {
                    QMessageBox::warning(this, "Duplicate Preset Failed", err);
                }
            });
            menu.addSeparator();
            const QString name = curPreset->name;
            menu.addAction("Delete Preset", [this, pid, name]() {
                if (QMessageBox::question(this, "Delete Preset", "Delete preset '" + name + "'?") == QMessageBox::Yes) {
                    m_state->presetService().deletePreset(pid);
                }
            });
        }
        menu.exec(presetMenuBtn->mapToGlobal(QPoint(0, presetMenuBtn->height() + 2)));
    });

    // Left Browse categories
    connect(m_catGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_moreCatBtn->setChecked(false);
        m_moreCatBtn->setText("More ▾");
        setBrowseCategory(static_cast<ContentType>(id));
    });
    connect(m_moreCatBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        const QVector<QPair<ContentType, QString>> extras = {
            {ContentType::DataPack, "Data Packs"},
            {ContentType::WorldMap, "Worlds && Maps"},
            {ContentType::TexturePack, "Texture Packs"},
            {ContentType::ServerPlugin, "Server Plugins"}
        };
        for (const auto& ex : extras) {
            menu.addAction(ex.second, [this, ex]() {
                m_catGroup->setExclusive(false);
                for (auto* b : m_catGroup->buttons()) b->setChecked(false);
                m_catGroup->setExclusive(true);
                m_moreCatBtn->setChecked(true);
                m_moreCatBtn->setText(ex.second + " ▾");
                setBrowseCategory(ex.first);
            });
        }
        menu.exec(m_moreCatBtn->mapToGlobal(QPoint(0, m_moreCatBtn->height() + 2)));
    });

    connect(m_repoUrlBtn, &QPushButton::clicked, this, &ContentBrowserPage::openRepoOrUrlDialog);
    connect(m_search, &QLineEdit::textChanged, this, &ContentBrowserPage::scheduleDebouncedSearch);
    connect(m_search, &QLineEdit::returnPressed, this, [this]() {
        m_debounceTimer.stop();
        triggerSearchNow(false, false);
    });
    connect(m_sortCombo, &QComboBox::currentIndexChanged, this, [this]() { triggerSearchNow(false, false); });
    connect(m_compatToggleBtn, &QPushButton::toggled, this, [this]() { triggerSearchNow(false, false); });
    connect(m_filtersBtn, &QPushButton::clicked, this, &ContentBrowserPage::updateAdvancedFilterMenu);
    connect(m_refreshSearchBtn, &QPushButton::clicked, this, [this]() { triggerSearchNow(true, false); });

    // Right Independent Installed Panel Categories
    connect(m_instCatGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_instMoreBtn->setChecked(false);
        m_instMoreBtn->setText("More ▾");
        setInstalledCategory(static_cast<ContentType>(id));
    });
    connect(m_instMoreBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(this);
        const QVector<QPair<ContentType, QString>> extras = {
            {ContentType::DataPack, "Data Packs"},
            {ContentType::WorldMap, "Worlds"},
            {ContentType::TexturePack, "Texture Packs"}
        };
        for (const auto& ex : extras) {
            menu.addAction(ex.second, [this, ex]() {
                m_instCatGroup->setExclusive(false);
                for (auto* b : m_instCatGroup->buttons()) b->setChecked(false);
                m_instCatGroup->setExclusive(true);
                m_instMoreBtn->setChecked(true);
                m_instMoreBtn->setText(ex.second + " ▾");
                setInstalledCategory(ex.first);
            });
        }
        menu.exec(m_instMoreBtn->mapToGlobal(QPoint(0, m_instMoreBtn->height() + 2)));
    });

    connect(m_instSearch, &QLineEdit::textChanged, this, &ContentBrowserPage::rebuildInstalledPanel);
    connect(m_instWorldCombo, &QComboBox::currentIndexChanged, this, &ContentBrowserPage::rebuildInstalledPanel);
    connect(m_instAddBtn, &QPushButton::clicked, this, &ContentBrowserPage::handleAddLocalContent);
    connect(m_instRefreshBtn, &QPushButton::clicked, this, [this]() {
        if (const auto* prof = targetProfile()) {
            m_state->installedContentService().refreshProfileSync(prof->id, false);
            if (!m_state->isOfflineMode()) {
                m_state->contentBrowserManager().identifyInstalledContent(prof->id);
            }
        }
    });
    connect(m_instOpenDirBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        const QString wf = (m_installedCategory == ContentType::DataPack) ? m_instWorldCombo->currentData().toString() : QString();
        const QString dir = m_state->installedContentService().contentDirectoryPath(prof->id, installedLocalType(), wf);
        if (dir.isEmpty()) {
            QMessageBox::information(this, "No Target Folder",
                                     m_installedCategory == ContentType::DataPack
                                         ? "Create or import a world first to open its datapacks folder."
                                         : "Select a profile first.");
            return;
        }
        const auto res = DirectoryOpener::openDirectory(dir, true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
    });

    // Real compatible content update checks & bulk updates (§12-§16)
    connect(m_checkUpdatesBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        m_checkUpdatesBtn->setEnabled(false);
        m_checkUpdatesBtn->setText("Checking...");
        m_state->contentUpdateService().checkUpdatesForProfile(prof->id, false);
    });
    connect(m_updateAllBtn, &QPushButton::clicked, this, [this]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        const auto report = m_state->contentUpdateService().lastReportForProfile(prof->id);
        ContentUpdateDialog dlg(m_state, prof->id, report, QString(), this);
        if (dlg.exec() == QDialog::Accepted) {
            m_state->contentUpdateService().checkUpdatesForProfile(prof->id, false);
        }
    });
    connect(m_installMissingDepsBtn, &QPushButton::clicked, this, [this]() {
        openInstallMissingDependenciesDialog();
    });
    connect(&m_state->contentUpdateService(), &ContentUpdateService::updateCheckFinished, this,
            [this](const ProfileUpdateReport& report) {
                m_checkUpdatesBtn->setEnabled(true);
                m_checkUpdatesBtn->setText("Check Updates");
                if (report.profileId != m_targetProfileId) return;
                m_lastUpdateReport = report;
                const int updCount = report.updatableCount();
                m_updateAllBtn->setText(updCount > 0 ? QString("Update All (%1)").arg(updCount) : QString("Update All"));
                m_updateAllBtn->setEnabled(updCount > 0);
                m_updateAllBtn->setObjectName(updCount > 0 ? "PrimaryBtn" : "");
                m_updateAllBtn->style()->unpolish(m_updateAllBtn);
                m_updateAllBtn->style()->polish(m_updateAllBtn);
                rebuildInstalledPanel();
            });
    connect(&m_state->contentUpdateService(), &ContentUpdateService::pinsChanged, this,
            [this](const QString& pid) {
                if (pid == m_targetProfileId) {
                    m_lastUpdateReport = m_state->contentUpdateService().lastReportForProfile(pid);
                    const int updCount = m_lastUpdateReport.updatableCount();
                    m_updateAllBtn->setText(updCount > 0 ? QString("Update All (%1)").arg(updCount) : QString("Update All"));
                    m_updateAllBtn->setEnabled(updCount > 0);
                    rebuildInstalledPanel();
                }
            });

    connect(bulkMenuBtn, &QPushButton::clicked, this, [this, bulkMenuBtn]() {
        const auto* prof = targetProfile();
        if (!prof) return;
        QMenu menu(this);
        QStringList selRels;
        for (auto* it : m_installedList->selectedItems()) selRels << it->data(Qt::UserRole).toString();

        if (m_installedCategory == ContentType::Mod) {
            const auto snap = m_state->installedContentService().snapshot(prof->id);
            const auto miss = MissingDependencyService::analyzeProfileMissingDependencies(*prof, snap);
            const int missCnt = miss.requirements.size();
            auto* missAct = menu.addAction(
                missCnt > 0
                    ? QString("Install Missing Dependencies (%1)...").arg(missCnt)
                    : QStringLiteral("Install Missing Dependencies (None Missing)"),
                [this]() { openInstallMissingDependenciesDialog(); });
            missAct->setEnabled(missCnt > 0);
            menu.addSeparator();
        }

        if (m_installedCategory == ContentType::Mod && !selRels.isEmpty()) {
            menu.addAction(QString("Enable Selected (%1)").arg(selRels.size()), [this, prof, selRels]() {
                QStringList errs;
                m_state->installedContentService().setModsEnabledBulk(prof->id, selRels, true, &errs);
                if (!errs.isEmpty()) QMessageBox::warning(this, "Enable Mods", errs.join("\n"));
            });
            menu.addAction(QString("Disable Selected (%1)").arg(selRels.size()), [this, prof, selRels]() {
                const auto snap = m_state->installedContentService().snapshot(prof->id);
                QStringList warnings;
                for (const QString& rel : selRels) {
                    const auto deps = DependencyResolver::findDependentInstalledMods(snap, rel);
                    for (const auto& w : deps) {
                        warnings << QString("• %1 requires %2 (%3)").arg(w.dependentDisplayName, rel, w.declaredRequirement);
                    }
                }
                if (!warnings.isEmpty()) {
                    const auto ans = QMessageBox::warning(
                        this, "Dependent Mods Warning",
                        QString("Other installed mods depend on the selected mod(s):\n\n%1\n\nDisable anyway?")
                            .arg(warnings.join("\n")),
                        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                    if (ans != QMessageBox::Yes) return;
                }
                QStringList errs;
                m_state->installedContentService().setModsEnabledBulk(prof->id, selRels, false, &errs);
                if (!errs.isEmpty()) QMessageBox::warning(this, "Disable Mods", errs.join("\n"));
            });
            menu.addSeparator();
        }
        if (!selRels.isEmpty()) {
            menu.addAction(QString("Copy Selected to Another %1...")
                               .arg(m_installedCategory == ContentType::DataPack ? "World" : "Profile"),
                           this, &ContentBrowserPage::handleCopySelectedInstalled);
            menu.addAction(QString("Remove Selected (%1)...").arg(selRels.size()),
                           this, &ContentBrowserPage::handleRemoveSelectedInstalled);
            menu.addSeparator();
        }
        menu.addAction("Refresh Local Files", [this, prof]() {
            m_state->installedContentService().refreshProfileSync(prof->id, false);
        });
        menu.addAction("Open Content Folder", [this]() { m_instOpenDirBtn->click(); });
        menu.exec(bulkMenuBtn->mapToGlobal(QPoint(0, bulkMenuBtn->height() + 2)));
    });

    connect(m_installedList, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (auto* it = m_installedList->itemAt(pos)) {
            showInstalledItemMenu(it->data(Qt::UserRole).toString(), m_installedList->viewport()->mapToGlobal(pos));
        }
    });

    connect(m_state, &AppState::targetsChanged, this, [this]() {
        m_targetProfileId = m_state->browseTargetProfileId();
        rebuildProfileSelector();
        renderAvailableCards();
        rebuildInstalledWorldSelector();
        rebuildInstalledPanel();
    });
    connect(m_state, &AppState::browseTargetChanged, this, [this](const QString& pid) {
        m_targetProfileId = pid;
        m_lastUpdateReport = m_state->contentUpdateService().lastReportForProfile(m_targetProfileId);
        const int updCount = m_lastUpdateReport.updatableCount();
        m_updateAllBtn->setText(updCount > 0 ? QString("Update All (%1)").arg(updCount) : QString("Update All"));
        m_updateAllBtn->setEnabled(updCount > 0);
        m_updateAllBtn->setObjectName(updCount > 0 ? "PrimaryBtn" : "");
        m_updateAllBtn->style()->unpolish(m_updateAllBtn);
        m_updateAllBtn->style()->polish(m_updateAllBtn);
        rebuildProfileSelector();
        if (isVisible() || m_initialSearchTriggered) triggerSearchNow(false, false);
        rebuildInstalledWorldSelector();
        rebuildInstalledPanel();
    });
    connect(m_state, &AppState::installedContentChanged, this, [this](const QString& pid) {
        if (pid == m_targetProfileId) {
            rebuildInstalledWorldSelector();
            rebuildInstalledPanel();
            renderAvailableCards();
        }
    });
    connect(m_state, &AppState::providersChanged, this, [this]() {
        if (isVisible() || m_initialSearchTriggered) triggerSearchNow(false, false);
    });
    connect(m_state, &AppState::templatesChanged, this, &ContentBrowserPage::rebuildPresetSelector);
    connect(m_state, &AppState::offlineModeChanged, this, [this]() {
        updateBannerNotice();
        if (isVisible() || m_initialSearchTriggered) triggerSearchNow(false, false);
    });

    auto& mgr = m_state->contentBrowserManager();
    connect(&mgr, &ContentBrowserManager::searchStarted, this, [this](quint64 reqId) {
        m_expectedRequestId = reqId;
    });
    connect(&mgr, &ContentBrowserManager::unifiedSearchFinished, this, &ContentBrowserPage::onUnifiedSearchFinished);
    connect(&mgr.mediaCache(), &RemoteMediaCache::mediaReady, this, &ContentBrowserPage::onMediaReady);
    connect(&mgr.transactionService(), &ContentTransactionService::transactionFinished,
            this, &ContentBrowserPage::onDirectInstallTransactionFinished);

    m_directInstallResolver = new DependencyResolutionCoordinator(&mgr, this);
    connect(m_directInstallResolver, &DependencyResolutionCoordinator::resolutionFinished,
            this, &ContentBrowserPage::onDirectInstallResolutionFinished);

    rebuildProfileSelector();
    rebuildPresetSelector();
    rebuildInstalledWorldSelector();
    rebuildInstalledPanel();
    updateBannerNotice();
}

void ContentBrowserPage::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (!m_initialSearchTriggered) {
        m_initialSearchTriggered = true;
        if (const auto* prof = targetProfile()) {
            if (!m_state->isOfflineMode()) {
                m_state->contentBrowserManager().identifyInstalledContent(prof->id);
            }
        }
        triggerSearchNow(false, false);
    }
}

bool ContentBrowserPage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_installedList || watched == m_installedList->viewport()) {
        if (event->type() == QEvent::DragEnter) {
            auto* de = static_cast<QDragEnterEvent*>(event);
            if (de->mimeData()->hasUrls()) {
                de->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto* drop = static_cast<QDropEvent*>(event);
            QStringList paths;
            for (const QUrl& u : drop->mimeData()->urls()) {
                if (u.isLocalFile()) paths << u.toLocalFile();
            }
            if (!paths.isEmpty()) {
                handleDroppedPaths(paths);
                drop->acceptProposedAction();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

LaunchTarget* ContentBrowserPage::targetProfile() const {
    if (auto* p = m_state->findTarget(m_targetProfileId)) return p;
    return m_state->browseTargetProfile();
}

LocalContentType ContentBrowserPage::installedLocalType() const {
    switch (m_installedCategory) {
        case ContentType::Mod: return LocalContentType::Mod;
        case ContentType::ResourcePack: return LocalContentType::ResourcePack;
        case ContentType::ShaderPack: return LocalContentType::ShaderPack;
        case ContentType::DataPack: return LocalContentType::DataPack;
        case ContentType::WorldMap: return LocalContentType::World;
        case ContentType::TexturePack: return LocalContentType::TexturePack;
        default: return LocalContentType::Mod;
    }
}

void ContentBrowserPage::setBrowseCategory(ContentType type) {
    m_browseCategory = type;
    m_search->setPlaceholderText(QString("Search %1 on Modrinth...").arg(contentTypeName(type)));
    triggerSearchNow(false, false);
}

void ContentBrowserPage::selectBrowseCategory(ContentType type) {
    if (auto* btn = m_catGroup->button(static_cast<int>(type))) {
        btn->setChecked(true);
        m_moreCatBtn->setChecked(false);
        m_moreCatBtn->setText("More ▾");
    } else {
        m_catGroup->setExclusive(false);
        for (auto* b : m_catGroup->buttons()) b->setChecked(false);
        m_catGroup->setExclusive(true);
        m_moreCatBtn->setChecked(true);
        m_moreCatBtn->setText(contentTypeName(type) + " ▾");
    }
    setBrowseCategory(type);
}

void ContentBrowserPage::setSearchTextAndRun(const QString& text, bool bypassCache) {
    m_debounceTimer.stop();
    m_search->blockSignals(true);
    m_search->setText(text);
    m_search->blockSignals(false);
    triggerSearchNow(bypassCache, false);
}

void ContentBrowserPage::scheduleDebouncedSearch() {
    m_debounceTimer.start();
}

ProviderSearchQuery ContentBrowserPage::buildCurrentQuery(int offset, bool bypassCache) const {
    ProviderSearchQuery q;
    q.contentType = m_browseCategory;
    q.queryText = m_search->text().trimmed();
    q.sortMode = static_cast<SearchSortMode>(m_sortCombo->currentData().toInt());
    q.offset = offset;
    q.limit = 20;
    q.bypassCache = bypassCache;
    q.providers = {ProviderId::Modrinth};

    if (m_filterTag != "All Categories") {
        q.category = m_filterTag;
    }

    const auto* prof = targetProfile();
    const bool compatOn = m_compatToggleBtn->isChecked();
    const bool isModpack = (m_browseCategory == ContentType::Modpack);

    if (m_filterMcVer == "Profile Default") {
        if (compatOn && !isModpack && prof && !prof->mcVersion.isEmpty()) {
            q.mcVersion = prof->mcVersion;
        }
    } else if (m_filterMcVer != "Any Version") {
        q.mcVersion = m_filterMcVer;
    }

    if (m_browseCategory == ContentType::Mod) {
        if (m_filterLoader == "Profile Default") {
            if (compatOn && prof && prof->loader != LoaderType::Vanilla) {
                q.loader = loaderName(prof->loader);
            }
        } else if (m_filterLoader != "Any Loader" && m_filterLoader != "Vanilla") {
            q.loader = m_filterLoader;
        }
    }

    return q;
}

void ContentBrowserPage::triggerSearchNow(bool bypassCache, bool appendPage) {
    m_initialSearchTriggered = true;
    m_appendingPage = appendPage;
    if (!appendPage) {
        m_loadedItems.clear();
    }
    const int offset = appendPage ? m_loadedItems.size() : 0;
    const auto q = buildCurrentQuery(offset, bypassCache);

    m_searchInFlight = true;
    m_statusLabel->setText(appendPage ? "Loading more..." : "Searching...");
    updateBannerNotice();

    if (!appendPage) {
        renderAvailableCards(); // Show honest loading indicator immediately
    }
    m_expectedRequestId = m_state->contentBrowserManager().search(q);
}

void ContentBrowserPage::onUnifiedSearchFinished(const UnifiedSearchResult& result) {
    if (result.requestId != m_expectedRequestId) return;

    m_searchInFlight = false;
    m_lastSearchResult = result;

    if (result.ok) {
        if (m_appendingPage) {
            QSet<QString> seen;
            for (const auto& existing : m_loadedItems) {
                seen.insert(providerIdKey(existing.providerId) + ":" + existing.projectId);
            }
            for (const auto& item : result.items) {
                const QString k = providerIdKey(item.providerId) + ":" + item.projectId;
                if (!seen.contains(k)) {
                    m_loadedItems.push_back(item);
                    seen.insert(k);
                }
            }
        } else {
            m_loadedItems = result.items;
        }
    } else if (!m_appendingPage) {
        m_loadedItems.clear();
    }
    m_appendingPage = false;

    updateBannerNotice();
    renderAvailableCards();
}

void ContentBrowserPage::onMediaReady(const QString& url, const QString& localFilePath) {
    if (localFilePath.isEmpty()) return;
    const auto it = m_iconLabelsByUrl.find(url);
    if (it == m_iconLabelsByUrl.end()) return;
    QPixmap px(localFilePath);
    if (px.isNull()) return;
    const QPixmap scaled = px.scaled(40, 40, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    for (const auto& lblPtr : it.value()) {
        if (lblPtr) lblPtr->setPixmap(scaled);
    }
}

void ContentBrowserPage::updateBannerNotice() {
    QStringList parts;
    if (m_state->isOfflineMode()) {
        parts << "<b>Offline Mode:</b> Serving cached provider results only.";
    }
    if (m_lastSearchResult.anyRateLimited) {
        parts << "<b>Rate Limited:</b> One or more providers asked hikoLauncher to slow down; serving cached data where available.";
    }
    for (const QString& n : m_lastSearchResult.providerNotices) {
        if (!n.trimmed().isEmpty()) parts << n.toHtmlEscaped();
    }

    const auto* prof = targetProfile();
    const bool manualOverride = (m_filterMcVer != "Profile Default" || m_filterLoader != "Profile Default");
    if (manualOverride && prof) {
        parts << QString("<b>Filter Override Active:</b> Search filters (%1 / %2) differ from destination profile <b>%3</b> (%4 • %5).")
                     .arg(m_filterMcVer.toHtmlEscaped(), m_filterLoader.toHtmlEscaped(),
                          prof->name.toHtmlEscaped(), prof->mcVersion.toHtmlEscaped(), loaderName(prof->loader));
    }

    if (parts.isEmpty()) {
        m_bannerFrame->setVisible(false);
    } else {
        m_bannerLabel->setText(parts.join("  •  "));
        m_bannerFrame->setVisible(true);
    }
}

void ContentBrowserPage::setInstalledCategory(ContentType type) {
    m_installedCategory = type;
    m_instWorldRow->setVisible(type == ContentType::DataPack);
    if (type == ContentType::DataPack) rebuildInstalledWorldSelector();
    rebuildInstalledPanel();
}

void ContentBrowserPage::rebuildProfileSelector() {
    m_profileCombo->blockSignals(true);
    m_profileCombo->clear();

    if (m_state->targets().isEmpty()) {
        m_profileCombo->addItem("No profiles yet — click + New Profile", "");
        m_targetProfileId.clear();
        static_cast<Badge*>(m_profileCompatBadge)->setBadge("No Target", BadgeTone::Neutral);
        m_profileCombo->blockSignals(false);
        return;
    }

    int matchIdx = 0;
    for (int i = 0; i < m_state->targets().size(); ++i) {
        const auto& t = m_state->targets()[i];
        m_profileCombo->addItem(
            QIcon(IconFactory::targetIcon(t, 20)),
            QString("%1  (%2 %3)").arg(t.name, t.mcVersion, loaderName(t.loader)),
            t.id);
        if (t.id == m_targetProfileId) matchIdx = i;
    }
    m_profileCombo->setCurrentIndex(matchIdx);
    m_targetProfileId = m_profileCombo->currentData().toString();
    m_state->setBrowseTargetProfileId(m_targetProfileId);
    if (const auto* prof = targetProfile()) {
        static_cast<Badge*>(m_profileCompatBadge)->setBadge(
            QString("%1 • %2").arg(prof->mcVersion, loaderName(prof->loader)), BadgeTone::Green);
    }
    m_profileCombo->blockSignals(false);
}

void ContentBrowserPage::rebuildPresetSelector() {
    const QString prev = m_presetCombo->currentData().toString();
    m_presetCombo->blockSignals(true);
    m_presetCombo->clear();
    const auto& list = m_state->presetService().presets();
    int idx = 0;
    for (int i = 0; i < list.size(); ++i) {
        const auto& p = list[i];
        const QString label = QString("%1 (%2)").arg(p.name).arg(p.entries.size());
        m_presetCombo->addItem(label, p.id);
        const QString tip = p.description.trimmed().isEmpty()
                                ? label
                                : QString("%1\n%2").arg(label, p.description.trimmed());
        m_presetCombo->setItemData(i, tip, Qt::ToolTipRole);
        if (p.id == prev) idx = i;
    }
    if (m_presetCombo->count() == 0) {
        m_presetCombo->addItem("No Presets Yet", QString());
        m_presetCombo->setToolTip("No presets created yet. Use Presets ▾ to create or import one.");
        m_applyPresetBtn->setEnabled(false);
    } else {
        m_presetCombo->setCurrentIndex(idx);
        m_presetCombo->setToolTip(m_presetCombo->itemData(idx, Qt::ToolTipRole).toString());
        m_applyPresetBtn->setEnabled(true);
    }
    m_presetCombo->blockSignals(false);
}

void ContentBrowserPage::updateAdvancedFilterMenu() {
    QMenu menu(this);
    auto* panel = new QWidget(&menu);
    auto* lay = new QVBoxLayout(panel);
    lay->setContentsMargins(10, 10, 10, 10);
    lay->setSpacing(8);

    auto* mcLbl = new QLabel("Minecraft Version:", panel);
    auto* mcCombo = new QComboBox(panel);
    mcCombo->addItems({"Profile Default", "Any Version"});
    QStringList mcVers;
    for (const auto& v : m_state->versionService().versions()) {
        if (v.category == VersionCategory::Release && mcVers.size() < 25) {
            mcVers << v.id;
        }
    }
    if (mcVers.isEmpty()) mcVers = {"1.21.4", "1.21.1", "1.20.4", "1.20.1", "1.19.4", "1.19.2", "1.18.2", "1.16.5"};
    mcCombo->addItems(mcVers);
    mcCombo->setCurrentText(m_filterMcVer);

    auto* ldLbl = new QLabel("Loader:", panel);
    auto* ldCombo = new QComboBox(panel);
    ldCombo->addItems({"Profile Default", "Any Loader", "Fabric", "NeoForge", "Forge"});
    ldCombo->setCurrentText(m_filterLoader);

    auto* catLbl = new QLabel("Tag / Category:", panel);
    auto* tagCombo = new QComboBox(panel);
    tagCombo->addItems({"All Categories", "Optimization", "Technology", "Magic", "Adventure", "Decoration", "Utility", "Library", "Worldgen", "Storage", "Food", "Equipment"});
    tagCombo->setCurrentText(m_filterTag);

    auto* resetBtn = new QPushButton("Reset Filters", panel);

    lay->addWidget(mcLbl);
    lay->addWidget(mcCombo);
    lay->addWidget(ldLbl);
    lay->addWidget(ldCombo);
    lay->addWidget(catLbl);
    lay->addWidget(tagCombo);
    lay->addWidget(resetBtn);

    connect(mcCombo, &QComboBox::currentTextChanged, this, [this](const QString& v) { m_filterMcVer = v; triggerSearchNow(false, false); });
    connect(ldCombo, &QComboBox::currentTextChanged, this, [this](const QString& v) { m_filterLoader = v; triggerSearchNow(false, false); });
    connect(tagCombo, &QComboBox::currentTextChanged, this, [this](const QString& v) { m_filterTag = v; triggerSearchNow(false, false); });
    connect(resetBtn, &QPushButton::clicked, this, [this, mcCombo, ldCombo, tagCombo]() {
        m_filterMcVer = "Profile Default";
        m_filterLoader = "Profile Default";
        m_filterTag = "All Categories";
        mcCombo->setCurrentText(m_filterMcVer);
        ldCombo->setCurrentText(m_filterLoader);
        tagCombo->setCurrentText(m_filterTag);
        triggerSearchNow(false, false);
    });

    auto* wa = new QWidgetAction(&menu);
    wa->setDefaultWidget(panel);
    menu.addAction(wa);
    menu.exec(m_filtersBtn->mapToGlobal(QPoint(0, m_filtersBtn->height() + 2)));
}

void ContentBrowserPage::renderAvailableCards() {
    m_iconLabelsByUrl.clear();
    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete it;
    }

    if (m_searchInFlight && m_loadedItems.isEmpty()) {
        auto* loadingBox = new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Loading,
            "Searching Modrinth...",
            "Fetching live results and compatibility metadata asynchronously.",
            "", this);
        loadingBox->setMinimumHeight(150);
        m_cardsLay->addWidget(loadingBox);
        m_cardsLay->addStretch();
        return;
    }

    if (m_lastSearchResult.terminalState == SearchTerminalState::Unsupported && m_loadedItems.isEmpty() && m_initialSearchTriggered) {
        auto* unsupBox = new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            QString("%1 — Local Import Only").arg(contentTypeName(m_browseCategory)),
            m_lastSearchResult.errorMessage.isEmpty()
                ? QString("Modrinth does not list %1 in online catalog search. Use + Add in the Installed panel or Repo / URL... to import local files.")
                      .arg(contentTypeName(m_browseCategory))
                : m_lastSearchResult.errorMessage,
            "", this);
        unsupBox->setMinimumHeight(150);
        m_cardsLay->addWidget(unsupBox);
        m_cardsLay->addStretch();
        m_statusLabel->setText("Unsupported category");
        return;
    }

    if (!m_lastSearchResult.ok && m_loadedItems.isEmpty() && m_initialSearchTriggered) {
        const QString errTitle = m_lastSearchResult.terminalState == SearchTerminalState::TimedOut
                                     ? QStringLiteral("Search Timed Out")
                                     : (m_state->isOfflineMode()
                                            ? QStringLiteral("No Cached Results Offline")
                                            : QStringLiteral("Search Failed"));
        auto* errBox = new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Error,
            errTitle,
            m_lastSearchResult.errorMessage.isEmpty()
                ? "Could not reach Modrinth. Check your network connection and try again."
                : m_lastSearchResult.errorMessage,
            "Retry", this);
        errBox->setMinimumHeight(160);
        connect(errBox, &StatePlaceholderWidget::actionTriggered, this, [this]() { triggerSearchNow(true, false); });
        m_cardsLay->addWidget(errBox);
        m_cardsLay->addStretch();
        m_statusLabel->setText(m_lastSearchResult.terminalState == SearchTerminalState::TimedOut ? "Timed out" : "0 results");
        return;
    }

    const auto* prof = targetProfile();
    const bool isModpackTab = (m_browseCategory == ContentType::Modpack);
    auto& mgr = m_state->contentBrowserManager();
    auto& media = m_state->remoteMediaCache();

    for (const auto& p : m_loadedItems) {
        QString installedVer;
        bool verifiedMatch = false;
        const bool installed = !isModpackTab && prof
                               && mgr.isRemoteProjectInstalled(prof->id, p, &installedVer, &verifiedMatch);

        bool matchesProfileMc = true;
        bool matchesProfileLoader = true;
        if (prof) {
            if (!p.mcVersions.isEmpty() && !p.mcVersions.contains(prof->mcVersion, Qt::CaseInsensitive)) {
                matchesProfileMc = false;
            }
            if (p.contentType == ContentType::Mod) {
                if (prof->loader == LoaderType::Vanilla) {
                    matchesProfileLoader = false;
                } else if (!p.loaders.isEmpty() && !p.loaders.contains(loaderName(prof->loader), Qt::CaseInsensitive)) {
                    matchesProfileLoader = false;
                }
            }
        }
        const bool compatWithProfile = matchesProfileMc && matchesProfileLoader;

        auto* card = new QFrame(this);
        card->setObjectName("Card");
        card->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        auto* hl = new QHBoxLayout(card);
        hl->setContentsMargins(10, 9, 10, 9);
        hl->setSpacing(9);

        auto* icon = new QLabel(card);
        icon->setFixedSize(40, 40);
        icon->setAlignment(Qt::AlignCenter);
        icon->setPixmap(IconFactory::projectPixmap(p.name, "#3EB489", p.contentType, 40));
        if (!p.iconUrl.isEmpty()) {
            const QString cachedPath = media.cachedPathForUrl(p.iconUrl);
            if (!cachedPath.isEmpty()) {
                QPixmap px(cachedPath);
                if (!px.isNull()) icon->setPixmap(px.scaled(40, 40, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            } else {
                m_iconLabelsByUrl[p.iconUrl].push_back(icon);
                media.fetchImage(p.iconUrl, m_state->isOfflineMode());
            }
        }
        hl->addWidget(icon, 0, Qt::AlignTop);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(3);

        auto* titleRow = new QHBoxLayout();
        titleRow->setSpacing(6);
        auto* nameBtn = new QPushButton(p.name, card);
        nameBtn->setObjectName("LinkTitleBtn");
        nameBtn->setCursor(Qt::PointingHandCursor);
        const QString authorText = p.authors.isEmpty() ? "Unknown" : p.authors.join(", ");
        auto* authLbl = new QLabel("by " + authorText, card);
        authLbl->setObjectName("MutedText");
        titleRow->addWidget(nameBtn);
        titleRow->addWidget(authLbl);

        // Stage 5.1C (§11): Individual compact [Icon] Name provider badges (never "Modrinth +1" counts)
        const auto providers = CanonicalIdentityMatcher::uniqueProvidersForSummary(p);
        for (ProviderId pid : providers) {
            auto* provPill = new QFrame(card);
            provPill->setObjectName("ProviderPill");
            provPill->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
            const QColor acc = IconFactory::providerAccentColor(pid);
            const QString bgRgba = QString("rgba(%1,%2,%3,28)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
            const QString bdRgba = QString("rgba(%1,%2,%3,120)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
            provPill->setStyleSheet(
                QString("QFrame#ProviderPill { background: %1; border: 1px solid %2; border-radius: 6px; }")
                    .arg(bgRgba, bdRgba));
            auto* pLay = new QHBoxLayout(provPill);
            pLay->setContentsMargins(5, 1, 6, 1);
            pLay->setSpacing(4);
            auto* pIco = new QLabel(provPill);
            pIco->setPixmap(IconFactory::providerIcon(pid, 13));
            pIco->setFixedSize(13, 13);
            pIco->setStyleSheet("background: transparent; border: none;");
            auto* pName = new QLabel(providerDisplayName(pid), provPill);
            pName->setStyleSheet("background: transparent; border: none; font-size: 11px; font-weight: 600;");
            pLay->addWidget(pIco);
            pLay->addWidget(pName);
            titleRow->addWidget(provPill);
        }
        if (!p.allowsDirectDownload) {
            titleRow->addWidget(new Badge("External Only", BadgeTone::Warning, card));
        }
        titleRow->addStretch();
        mid->addLayout(titleRow);

        auto* descLbl = new QLabel(p.summary, card);
        descLbl->setObjectName("SecondaryText");
        descLbl->setWordWrap(true);
        mid->addWidget(descLbl);

        auto* metaRow = new QHBoxLayout();
        metaRow->setSpacing(6);
        if (isModpackTab) {
            metaRow->addWidget(new Badge("Modpack", BadgeTone::Pink, card));
        } else if (installed) {
            const QString verTag = installedVer.isEmpty() ? "Installed" : ("Installed " + installedVer);
            metaRow->addWidget(new Badge(verTag, BadgeTone::Green, card));
        } else if (!prof) {
            metaRow->addWidget(new Badge("No Target Profile", BadgeTone::Neutral, card));
        } else if (p.mcVersions.isEmpty() && p.loaders.isEmpty()) {
            metaRow->addWidget(new Badge("Unknown Compat", BadgeTone::Neutral, card));
        } else {
            metaRow->addWidget(new Badge(compatWithProfile ? "Compatible" : "Profile Differs",
                                         compatWithProfile ? BadgeTone::Green : BadgeTone::Warning, card));
        }

        QStringList stats;
        if (p.downloads > 0) stats << QString("%1 dl").arg(formatCompactNumber(p.downloads));
        if (p.followers > 0) stats << QString("%1 ★").arg(formatCompactNumber(p.followers));
        if (!p.loaders.isEmpty()) stats << p.loaders.mid(0, 2).join("/");
        if (!p.updatedAt.isEmpty()) stats << p.updatedAt.left(10);
        auto* verLbl = new QLabel(stats.join(" · "), card);
        verLbl->setObjectName("MutedText");
        verLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        metaRow->addWidget(verLbl, 1);
        mid->addLayout(metaRow);
        hl->addLayout(mid, 1);

        auto* actCol = new QVBoxLayout();
        actCol->setSpacing(5);
        const QString projKey = makeProviderProjectKey(p.providerId, p.projectId);
        const bool isInstallingThis = (!m_activeDirectInstallKey.isEmpty() && m_activeDirectInstallKey == projKey);
        const QString btnText = isInstallingThis
                                    ? QStringLiteral("Installing...")
                                    : (isModpackTab ? QStringLiteral("Install")
                                                    : (installed ? QStringLiteral("Reinstall") : QStringLiteral("Install")));
        auto* instBtn = new QPushButton(btnText, card);
        instBtn->setObjectName(isInstallingThis ? "" : (isModpackTab ? "PrimaryBtn" : (installed ? "" : "PrimaryBtn")));
        instBtn->setEnabled(!isInstallingThis);
        instBtn->setFixedWidth(84);
        auto* detBtn = new QPushButton("Details", card);
        detBtn->setObjectName("GhostBtn");
        detBtn->setFixedWidth(84);

        RemoteProjectSummary projCopy = p;
        connect(nameBtn, &QPushButton::clicked, this, [this, projCopy]() { openProjectDetails(projCopy); });
        connect(detBtn, &QPushButton::clicked, this, [this, projCopy]() { openProjectDetails(projCopy); });
        connect(instBtn, &QPushButton::clicked, this, [this, projCopy, isModpackTab, installed]() {
            if (isModpackTab) {
                ModpackInstallDialog mpDlg(projCopy, m_state, QString(), this);
                mpDlg.exec();
            } else {
                installProject(projCopy, installed);
            }
        });

        actCol->addWidget(instBtn);
        actCol->addWidget(detBtn);
        actCol->addStretch();
        hl->addLayout(actCol);

        m_cardsLay->addWidget(card);
    }

    if (m_loadedItems.isEmpty()) {
        auto* emptyBox = new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            "No Matching Results",
            "Try different search terms, switch categories, or toggle off Compatible to broaden results.",
            "", this);
        emptyBox->setMinimumHeight(140);
        m_cardsLay->addWidget(emptyBox);
        m_cardsLay->addStretch();
    } else if (m_lastSearchResult.hasMore) {
        auto* moreBtn = new QPushButton(
            QString("Load More Results (%1 of %2 shown)").arg(m_loadedItems.size()).arg(m_lastSearchResult.totalHits),
            this);
        moreBtn->setObjectName("GhostBtn");
        connect(moreBtn, &QPushButton::clicked, this, [this]() { triggerSearchNow(false, true); });
        m_cardsLay->addWidget(moreBtn, 0, Qt::AlignCenter);
    }

    const QString cacheTag = m_lastSearchResult.fromCache ? " (cached)" : "";
    m_statusLabel->setText(QString("%1 of %2 result%3%4")
                               .arg(m_loadedItems.size())
                               .arg(m_lastSearchResult.totalHits)
                               .arg(m_lastSearchResult.totalHits == 1 ? "" : "s")
                               .arg(cacheTag));
}

void ContentBrowserPage::installProject(const RemoteProjectSummary& proj, bool isReinstall) {
    const auto* prof = targetProfile();
    if (!prof) {
        QMessageBox::information(this, "No Target Profile",
                                 "Create or select a destination Minecraft profile at the top of Browse before installing content.");
        return;
    }

    // Preserve running-profile safety lock (§6)
    if (m_state->launcherService().isProfileLockedByRunningClient(prof->id)) {
        QMessageBox::warning(this, "Profile Currently Running",
                             QString("'%1' is currently running in Minecraft.\n\nClose the running game before installing or replacing content.")
                                 .arg(prof->name));
        return;
    }

    // Replacing existing content, installing unverified direct URLs / Git repos, or DataPacks with ambiguous world targets
    // require explicit user confirmation via DependencyDialog (§6).
    QString autoWorldFolder;
    if (proj.contentType == ContentType::DataPack) {
        const auto snap = m_state->installedContentService().snapshot(prof->id);
        if (snap.worlds.size() == 1) {
            autoWorldFolder = snap.worlds.first().folderName;
        } else {
            DependencyDialog dlg(proj, m_state, prof->id, QString(), this);
            dlg.exec();
            return;
        }
    }

    const bool canDirectInstall = !isReinstall
                                  && proj.providerId == ProviderId::Modrinth
                                  && proj.allowsDirectDownload
                                  && proj.contentType != ContentType::Modpack;

    if (!canDirectInstall) {
        DependencyDialog dlg(proj, m_state, prof->id, QString(), this);
        dlg.exec();
        return;
    }

    if (m_directInstallResolver->isRunning() || m_state->contentTransactionService().isBusy()) {
        QMessageBox::information(this, "Installation In Progress",
                                 "Another content installation is already running. Check Downloads & Tasks for live progress.");
        return;
    }

    // Direct one-click installation (§6): resolve compatible version + required dependencies (never optional deps)
    // and immediately execute the verified staged transaction with ZERO redundant confirmation dialog!
    m_directInstallProject = proj;
    m_directInstallProfileId = prof->id;
    m_activeDirectInstallKey = makeProviderProjectKey(proj.providerId, proj.projectId);

    m_directInstallTaskId = m_state->taskManager().registerTask(
        QString("Install %1").arg(proj.name),
        AppTaskType::ContentInstall,
        prof->name,
        "Resolving compatible version & required dependencies...",
        AppTaskState::Running,
        m_directInstallResolver,
        [this]() {
            if (m_directInstallResolver) m_directInstallResolver->cancel();
        });

    m_statusLabel->setText(QString("Installing %1...").arg(proj.name));
    renderAvailableCards();

    DependencyResolutionRequest req;
    req.profile = *prof;
    req.installedSnapshot = m_state->installedContentService().snapshot(prof->id);
    if (!req.installedSnapshot.loaded) {
        req.installedSnapshot = m_state->installedContentService().refreshProfileSync(prof->id, false);
    }
    if (m_state->database().isOpen()) {
        QSqlQuery q(m_state->database().connection());
        q.prepare(R"(
            SELECT content_type, relative_path, provider_id, project_id,
                   pinned_version_id, pinned_version_number, exclude_from_bulk_updates, allowed_channels, updated_at
            FROM content_pins
            WHERE profile_id = ?
        )");
        q.addBindValue(prof->id);
        if (q.exec()) {
            while (q.next()) {
                ContentPinRecord p;
                p.profileId = prof->id;
                p.contentType = static_cast<LocalContentType>(q.value(0).toInt());
                p.relativePath = q.value(1).toString();
                p.providerId = q.value(2).toString();
                p.projectId = q.value(3).toString();
                p.pinnedVersionId = q.value(4).toString();
                p.pinnedVersionNumber = q.value(5).toString();
                p.excludeFromBulkUpdates = (q.value(6).toInt() != 0);
                p.allowedChannels = ReleaseChannelMask::fromInt(q.value(7).toInt());
                p.updatedAt = q.value(8).toString();
                req.pins.push_back(std::move(p));
            }
        }
    }
    req.defaultAllowedChannels = ReleaseChannelFlag::Release;
    // Never auto-select optional dependencies (§6)

    RequestedInstallTarget tgt;
    tgt.providerId = proj.providerId;
    tgt.projectId = proj.projectId;
    tgt.contentType = proj.contentType;
    tgt.worldFolder = autoWorldFolder;
    req.targets.push_back(tgt);

    m_directInstallResolver->startResolution(req);
}

void ContentBrowserPage::onDirectInstallResolutionFinished(const DependencyResolutionResult& result) {
    if (m_activeDirectInstallKey.isEmpty()) return;

    const RemoteProjectSummary proj = m_directInstallProject;
    const QString profId = m_directInstallProfileId;
    const QString resolveTaskId = m_directInstallTaskId;
    m_directInstallTaskId.clear();

    if (result.cancelled) {
        if (!resolveTaskId.isEmpty()) {
            m_state->taskManager().finishTask(resolveTaskId, AppTaskState::Cancelled, "Cancelled");
        }
        m_activeDirectInstallKey.clear();
        renderAvailableCards();
        return;
    }

    QString confirmReason;
    if (requiresInstallConfirmation(result, false, &confirmReason)) {
        if (!resolveTaskId.isEmpty()) {
            m_state->taskManager().finishTask(resolveTaskId, AppTaskState::Cancelled,
                                              "Requires confirmation: " + confirmReason);
        }
        m_activeDirectInstallKey.clear();
        renderAvailableCards();
        DependencyDialog dlg(proj, m_state, profId, QString(), this);
        dlg.exec();
        return;
    }

    if (!resolveTaskId.isEmpty()) {
        m_state->taskManager().finishTask(resolveTaskId, AppTaskState::Completed,
                                          QString("Resolved %1 file%2")
                                              .arg(result.actions.size())
                                              .arg(result.actions.size() == 1 ? "" : "s"));
    }

    ContentTransactionPlan plan;
    plan.profileId = profId;
    plan.summaryLabel = result.actions.size() > 1
                            ? QString("Install %1 (+%2 required dep%3)")
                                  .arg(proj.name)
                                  .arg(result.actions.size() - 1)
                                  .arg(result.actions.size() - 1 == 1 ? "" : "s")
                            : QString("Install %1").arg(proj.name);
    plan.actions = result.actions;
    plan.allowReplaceExistingCollision = false;

    QString startErr;
    if (!m_state->contentTransactionService().startTransaction(plan, m_state->isOfflineMode(), &startErr)) {
        m_activeDirectInstallKey.clear();
        renderAvailableCards();
        QMessageBox::warning(this, "Installation Failed",
                             startErr.isEmpty() ? "Could not start installation transaction." : startErr);
    }
}

void ContentBrowserPage::onDirectInstallTransactionFinished(const ContentTransactionResult& result) {
    if (m_activeDirectInstallKey.isEmpty()) return;
    if (!m_directInstallProfileId.isEmpty() && result.profileId != m_directInstallProfileId) return;

    const QString projName = m_directInstallProject.name;
    const QString profId = m_directInstallProfileId;
    m_activeDirectInstallKey.clear();
    m_directInstallProfileId.clear();

    if (!profId.isEmpty()) {
        m_state->installedContentService().refreshProfileSync(profId, false);
    }
    rebuildInstalledPanel();
    renderAvailableCards();

    if (result.ok) {
        const int depCount = qMax(0, result.installedCount - 1);
        m_statusLabel->setText(depCount > 0
                                   ? QString("Installed %1 (+%2 required dep%3)").arg(projName).arg(depCount).arg(depCount == 1 ? "" : "s")
                                   : QString("Installed %1").arg(projName));
    } else if (!result.cancelled) {
        QMessageBox::warning(this, "Installation Failed",
                             result.errorMessage.isEmpty()
                                 ? QString("Could not install '%1'.").arg(projName)
                                 : result.errorMessage);
    }
}

void ContentBrowserPage::openProjectDetails(const RemoteProjectSummary& proj) {
    ContentDetailDialog dlg(proj, m_state, m_targetProfileId, this);
    dlg.exec();
}

void ContentBrowserPage::openInstallMissingDependenciesDialog(const QString& singleModRelativePath) {
    const auto* prof = targetProfile();
    if (!prof) {
        QMessageBox::information(this, "No Target Profile",
                                 "Select a Browse destination profile above before installing missing dependencies.");
        return;
    }
    if (prof->loader == LoaderType::Vanilla) {
        QMessageBox::information(this, "Vanilla Profile",
                                 "Vanilla profiles do not use mod loaders or mod dependencies.");
        return;
    }
    MissingDependenciesDialog dlg(m_state, prof->id, singleModRelativePath, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_state->installedContentService().refreshProfileSync(prof->id, false);
        rebuildInstalledPanel();
        renderAvailableCards();
    }
}

void ContentBrowserPage::updateMissingDependenciesButtonState(const ProfileContentSnapshot& snap) {
    if (!m_installMissingDepsBtn) return;
    const auto* prof = targetProfile();
    const bool showInMods = (m_installedCategory == ContentType::Mod);
    m_installMissingDepsBtn->setVisible(showInMods);
    if (!showInMods) return;

    if (!prof || prof->loader == LoaderType::Vanilla) {
        m_installMissingDepsBtn->setText("Install Missing Dependencies");
        m_installMissingDepsBtn->setEnabled(false);
        m_installMissingDepsBtn->setObjectName("");
        m_installMissingDepsBtn->setToolTip("Select a Fabric, Forge, or NeoForge profile to manage mod dependencies.");
        m_installMissingDepsBtn->style()->unpolish(m_installMissingDepsBtn);
        m_installMissingDepsBtn->style()->polish(m_installMissingDepsBtn);
        return;
    }

    const auto analysis = MissingDependencyService::analyzeProfileMissingDependencies(*prof, snap);
    const int count = analysis.requirements.size();
    if (count > 0) {
        QStringList depSummary;
        for (const auto& r : analysis.requirements) {
            const QString stateTxt = (r.status == MissingDepStatus::DisabledInstalled)
                                         ? QStringLiteral("disabled")
                                         : (r.status == MissingDepStatus::IncompatibleVersion
                                                ? QStringLiteral("incompatible version")
                                                : QStringLiteral("missing"));
            depSummary << QString("• %1 (%2) — required by %3")
                              .arg(r.originalDepModId, stateTxt, r.requiredByDisplayNames.join(", "));
        }
        m_installMissingDepsBtn->setText(QString("Install Missing Dependencies (%1)").arg(count));
        m_installMissingDepsBtn->setEnabled(true);
        m_installMissingDepsBtn->setObjectName("PinkBtn");
        m_installMissingDepsBtn->setToolTip(
            QString("Target Browse profile '%1' has %2 unsatisfied required dependency item%3:\n%4")
                .arg(prof->name).arg(count).arg(count == 1 ? "" : "s", depSummary.join("\n")));
    } else {
        m_installMissingDepsBtn->setText("Install Missing Dependencies (None Missing)");
        m_installMissingDepsBtn->setEnabled(false);
        m_installMissingDepsBtn->setObjectName("");
        m_installMissingDepsBtn->setToolTip("All declared required dependencies for enabled mods in this Browse profile are satisfied.");
    }
    m_installMissingDepsBtn->style()->unpolish(m_installMissingDepsBtn);
    m_installMissingDepsBtn->style()->polish(m_installMissingDepsBtn);
}

void ContentBrowserPage::openRepoOrUrlDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle("GitHub / GitLab Releases & Direct HTTPS URL");
    dlg.resize(540, 260);
    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(10);

    auto* info = new QLabel(
        "Paste a public <b>GitHub</b> repository (e.g. <code>CaffeineMC/lithium</code>), "
        "<b>GitLab</b> project URL, or a direct <b>HTTPS</b> <code>.jar</code> / <code>.zip</code> file URL.\n"
        "Repository and direct downloads are staged and locally inspected for compatibility before installation.",
        &dlg);
    info->setWordWrap(true);
    lay->addWidget(info);

    auto* form = new QFormLayout();
    auto* sourceTypeCombo = new QComboBox(&dlg);
    sourceTypeCombo->addItem("GitHub Repository Releases", static_cast<int>(ProviderId::GitHub));
    sourceTypeCombo->addItem("GitLab Project Releases", static_cast<int>(ProviderId::GitLab));
    sourceTypeCombo->addItem("Direct HTTPS Archive URL", static_cast<int>(ProviderId::DirectUrl));

    auto* contentTypeCombo = new QComboBox(&dlg);
    contentTypeCombo->addItem("Mod (.jar)", static_cast<int>(ContentType::Mod));
    contentTypeCombo->addItem("Resource Pack (.zip)", static_cast<int>(ContentType::ResourcePack));
    contentTypeCombo->addItem("Shader Pack (.zip)", static_cast<int>(ContentType::ShaderPack));
    contentTypeCombo->addItem("Data Pack (.zip)", static_cast<int>(ContentType::DataPack));

    auto* urlEdit = new QLineEdit(&dlg);
    urlEdit->setPlaceholderText("https://github.com/owner/repo  or  https://.../mod.jar");

    form->addRow("Source:", sourceTypeCombo);
    form->addRow("Content Type:", contentTypeCombo);
    form->addRow("Repository / URL:", urlEdit);
    lay->addLayout(form);

    auto* btnRow = new QHBoxLayout();
    auto* importLocalPackBtn = new QPushButton("Import Local Modpack / Profile...", &dlg);
    importLocalPackBtn->setToolTip("Import a local .mrpack, CurseForge .zip, or .hikoprofile.zip archive as a new independent profile");
    btnRow->addWidget(importLocalPackBtn);
    btnRow->addStretch();
    auto* okBtn = new QPushButton("Inspect / Install", &dlg);
    okBtn->setObjectName("PrimaryBtn");
    auto* cancelBtn = new QPushButton("Cancel", &dlg);
    btnRow->addWidget(okBtn);
    btnRow->addWidget(cancelBtn);
    lay->addLayout(btnRow);

    connect(importLocalPackBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString arch = QFileDialog::getOpenFileName(
            &dlg, "Import Local Modpack / Profile Archive", QString(),
            "Modpack & Profile Archives (*.mrpack *.hikoprofile.zip *.zip);;All Files (*)");
        if (arch.isEmpty()) return;
        dlg.accept();
        ModpackInstallDialog mpDlg(arch, m_state, this);
        mpDlg.exec();
    });

    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(okBtn, &QPushButton::clicked, &dlg, [&]() {
        const auto pid = static_cast<ProviderId>(sourceTypeCombo->currentData().toInt());
        const auto ctype = static_cast<ContentType>(contentTypeCombo->currentData().toInt());
        const QString raw = urlEdit->text().trimmed();
        QString err;

        if (pid == ProviderId::GitHub) {
            QString owner, repo;
            if (!GitHubProvider::parseRepoIdentifier(raw, &owner, &repo, &err)) {
                QMessageBox::warning(&dlg, "Invalid GitHub Repository", err);
                return;
            }
            RemoteProjectSummary sum;
            sum.providerId = ProviderId::GitHub;
            sum.projectId = owner + "/" + repo;
            sum.name = repo;
            sum.contentType = ctype;
            dlg.accept();
            openProjectDetails(sum);
        } else if (pid == ProviderId::GitLab) {
            QString fullPath;
            if (!GitLabProvider::parseProjectPath(raw, &fullPath, &err)) {
                QMessageBox::warning(&dlg, "Invalid GitLab Project", err);
                return;
            }
            RemoteProjectSummary sum;
            sum.providerId = ProviderId::GitLab;
            sum.projectId = fullPath;
            sum.name = fullPath.section('/', -1);
            sum.contentType = ctype;
            dlg.accept();
            openProjectDetails(sum);
        } else {
            RemoteProjectSummary sum;
            RemoteVersionInfo ver;
            if (!DirectUrlProvider::buildDirectInstallArtifacts(raw, ctype, &sum, &ver, &err)) {
                QMessageBox::warning(&dlg, "Invalid Direct HTTPS URL", err);
                return;
            }
            dlg.accept();
            installProject(sum);
        }
    });

    dlg.exec();
}

void ContentBrowserPage::rebuildInstalledWorldSelector() {
    const QString prevFolder = m_instWorldCombo->currentData().toString();
    m_instWorldCombo->blockSignals(true);
    m_instWorldCombo->clear();

    const auto* prof = targetProfile();
    if (prof) {
        const auto snap = m_state->installedContentService().snapshot(prof->id);
        int matchIdx = 0;
        for (int i = 0; i < snap.worlds.size(); ++i) {
            const auto& w = snap.worlds[i];
            m_instWorldCombo->addItem(
                QString("%1  (%2 data pack%3)").arg(w.displayName).arg(w.dataPacks.size()).arg(w.dataPacks.size() == 1 ? "" : "s"),
                w.folderName);
            if (w.folderName == prevFolder) matchIdx = i;
        }
        if (m_instWorldCombo->count() > 0) {
            m_instWorldCombo->setCurrentIndex(matchIdx);
        } else {
            m_instWorldCombo->addItem("No worlds in this profile", "");
        }
    } else {
        m_instWorldCombo->addItem("No profile selected", "");
    }
    m_instWorldCombo->blockSignals(false);
}

void ContentBrowserPage::rebuildInstalledPanel() {
    m_installedList->clear();
    const auto* prof = targetProfile();
    if (!prof) {
        m_installedTitleLbl->setText(QString("Installed %1 (0)").arg(contentTypeName(m_installedCategory)));
        m_installedLockLbl->setText("Create or select a target profile above to manage its real local content.");
        updateMissingDependenciesButtonState(ProfileContentSnapshot{});
        return;
    }

    auto& svc = m_state->installedContentService();
    if (!svc.hasSnapshot(prof->id)) {
        svc.refreshProfileAsync(prof->id);
    }
    const auto snap = svc.snapshot(prof->id);
    updateMissingDependenciesButtonState(snap);
    const QString filterQ = m_instSearch->text().trimmed();
    int totalCount = 0;
    int enabledCount = 0;

    auto addContentRow = [&](const InstalledContentItem& itemData) {
        if (!filterQ.isEmpty()) {
            const QString hay = itemData.displayName + " " + itemData.fileName + " " +
                                itemData.modId + " " + itemData.version + " " + itemData.compatSummary;
            if (!hay.contains(filterQ, Qt::CaseInsensitive)) return;
        }

        auto* item = new QListWidgetItem(m_installedList);
        item->setData(Qt::UserRole, itemData.relativePath);
        QString tip = QString("%1\nFile: %2\n%3").arg(itemData.displayName, itemData.fileName, itemData.compatSummary);
        if (!itemData.compatDetails.isEmpty()) {
            tip += "\n\nDetails:\n• " + itemData.compatDetails.join("\n• ");
        }
        if (itemData.type == LocalContentType::Mod
            && (itemData.compatStatus == LocalCompatStatus::MissingDependency
                || itemData.compatStatus == LocalCompatStatus::DisabledDependency)) {
            tip += "\n\nRight-click or click ⋯ → Install Missing Dependencies.";
        }
        item->setToolTip(tip);

        auto* row = new QWidget(m_installedList);
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(6, 5, 6, 5);
        rl->setSpacing(7);

        auto* ic = new QLabel(row);
        ic->setPixmap(IconFactory::installedContentPixmap(itemData, 28));
        ic->setFixedSize(28, 28);
        rl->addWidget(ic);

        const auto pinRec = m_state->contentUpdateService().pinForItem(prof->id, itemData.type, itemData.relativePath);
        const bool isPinned = pinRec.isPinned();
        const ContentUpdateEntry* updEntry = nullptr;
        if (m_lastUpdateReport.profileId == prof->id) {
            for (const auto& ue : m_lastUpdateReport.entries) {
                if (ue.installedItem.relativePath == itemData.relativePath) {
                    updEntry = &ue;
                    break;
                }
            }
        }

        auto* mid = new QVBoxLayout();
        mid->setSpacing(1);
        QString titleStr = itemData.enabled ? itemData.displayName : (itemData.displayName + " (Disabled)");
        if (isPinned) titleStr += " [Pinned]";
        auto* nLbl = new QLabel(titleStr, row);
        nLbl->setStyleSheet(itemData.enabled ? "font-weight: 600;" : "color: #777F88;");

        QStringList subParts;
        if (!itemData.version.isEmpty()) subParts << itemData.version;
        else subParts << itemData.fileName;
        if (updEntry && updEntry->status == ContentUpdateStatus::UpdateAvailable) {
            subParts << QString("→ %1").arg(updEntry->latestEligibleVersion.versionNumber);
        } else if (itemData.type == LocalContentType::Mod) {
            subParts << compatBadgeShortText(itemData.compatStatus);
        } else {
            subParts << itemData.sizeText;
        }
        auto* sLbl = new QLabel(subParts.join(" • "), row);
        sLbl->setObjectName("MutedText");
        const QString col = compatSubColor(itemData.compatStatus);
        if (!col.isEmpty() && itemData.type == LocalContentType::Mod) {
            sLbl->setStyleSheet(QString("color: %1; font-size: 11px;").arg(col));
        }
        mid->addWidget(nLbl);
        mid->addWidget(sLbl);
        rl->addLayout(mid, 1);

        if (updEntry && updEntry->status == ContentUpdateStatus::UpdateAvailable) {
            auto* updBtn = new QPushButton("Update", row);
            updBtn->setObjectName("PinkBtn");
            updBtn->setFixedHeight(24);
            updBtn->setToolTip(QString("Update %1 to %2").arg(itemData.displayName, updEntry->latestEligibleVersion.versionNumber));
            const QString profId = prof->id;
            const QString relPath = itemData.relativePath;
            connect(updBtn, &QPushButton::clicked, this, [this, profId, relPath]() {
                ContentUpdateDialog dlg(m_state, profId, m_lastUpdateReport, relPath, this);
                if (dlg.exec() == QDialog::Accepted) {
                    m_state->contentUpdateService().checkUpdatesForProfile(profId, false);
                }
            });
            rl->addWidget(updBtn);
        }

        if (itemData.supportsEnableToggle) {
            auto* togBtn = new QPushButton(itemData.enabled ? "On" : "Off", row);
            togBtn->setObjectName(itemData.enabled ? "MiniPrimaryBtn" : "MiniBtn");
            togBtn->setFixedSize(38, 24);
            togBtn->setToolTip(itemData.enabled
                ? "Disable mod (renames to .jar.disabled)"
                : "Enable mod (restores .jar filename)");
            const QString profId = prof->id;
            const QString relPath = itemData.relativePath;
            const QString dispName = itemData.displayName;
            const bool nextEnabled = !itemData.enabled;
            connect(togBtn, &QPushButton::clicked, this, [this, profId, relPath, dispName, nextEnabled]() {
                if (!nextEnabled) {
                    const auto curSnap = m_state->installedContentService().snapshot(profId);
                    const auto deps = DependencyResolver::findDependentInstalledMods(curSnap, relPath);
                    if (!deps.isEmpty()) {
                        QStringList names;
                        for (const auto& d : deps) names << QString("• %1 (requires %2)").arg(d.dependentDisplayName, d.declaredRequirement);
                        const auto ans = QMessageBox::warning(
                            this, "Dependency Warning",
                            QString("Other enabled mod(s) declare a required dependency on '%1':\n\n%2\n\nDisable '%1' anyway? (Dependent mods will not be deleted.)")
                                .arg(dispName, names.join("\n")),
                            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
                        if (ans != QMessageBox::Yes) return;
                    }
                }
                QString err;
                if (!m_state->installedContentService().setModEnabled(profId, relPath, nextEnabled, nullptr, &err)) {
                    QMessageBox::warning(this, "Unable to Toggle Mod", err);
                }
            });
            rl->addWidget(togBtn);
        }

        auto* menuBtn = new QPushButton("⋯", row);
        menuBtn->setObjectName("MiniBtn");
        menuBtn->setFixedSize(28, 24);
        const QString relPath = itemData.relativePath;
        connect(menuBtn, &QPushButton::clicked, this, [this, relPath, menuBtn]() {
            showInstalledItemMenu(relPath, menuBtn->mapToGlobal(QPoint(0, menuBtn->height() + 2)));
        });
        rl->addWidget(menuBtn);

        item->setSizeHint(QSize(0, 48));
        m_installedList->addItem(item);
        m_installedList->setItemWidget(item, row);
        ++totalCount;
        if (itemData.enabled) ++enabledCount;
    };

    if (m_installedCategory == ContentType::Mod) {
        for (const auto& m : snap.mods) addContentRow(m);
    } else if (m_installedCategory == ContentType::ShaderPack) {
        for (const auto& s : snap.shaderPacks) addContentRow(s);
    } else if (m_installedCategory == ContentType::ResourcePack) {
        for (const auto& r : snap.resourcePacks) addContentRow(r);
    } else if (m_installedCategory == ContentType::TexturePack) {
        for (const auto& t : snap.texturePacks) addContentRow(t);
    } else if (m_installedCategory == ContentType::DataPack) {
        const QString wf = m_instWorldCombo->currentData().toString();
        if (const auto* w = snap.findWorld(wf)) {
            for (const auto& dp : w->dataPacks) addContentRow(dp);
        }
    } else if (m_installedCategory == ContentType::WorldMap) {
        for (const auto& w : snap.worlds) {
            if (!filterQ.isEmpty() &&
                !w.displayName.contains(filterQ, Qt::CaseInsensitive) &&
                !w.folderName.contains(filterQ, Qt::CaseInsensitive)) {
                continue;
            }
            auto* item = new QListWidgetItem(m_installedList);
            item->setData(Qt::UserRole, w.relativePath);
            item->setToolTip(QString("World: %1\nFolder: %2\n%3").arg(w.displayName, w.folderName, w.compatibilityNote));

            auto* row = new QWidget(m_installedList);
            auto* rl = new QHBoxLayout(row);
            rl->setContentsMargins(6, 5, 6, 5);
            rl->setSpacing(7);

            auto* ic = new QLabel(row);
            ic->setPixmap(IconFactory::worldIconPixmap(w, 28));
            ic->setFixedSize(28, 28);
            rl->addWidget(ic);

            auto* mid = new QVBoxLayout();
            mid->setSpacing(1);
            auto* nLbl = new QLabel(w.displayName, row);
            nLbl->setStyleSheet("font-weight: 600;");
            auto* sLbl = new QLabel(QString("%1 • %2 • %3").arg(w.mcVersionName.isEmpty() ? "Unknown MC" : w.mcVersionName, w.gameMode, w.sizeText), row);
            sLbl->setObjectName("MutedText");
            if (w.versionMismatchWarning) sLbl->setStyleSheet("color: #E6B86A; font-size: 11px;");
            mid->addWidget(nLbl);
            mid->addWidget(sLbl);
            rl->addLayout(mid, 1);

            auto* menuBtn = new QPushButton("⋯", row);
            menuBtn->setObjectName("MiniBtn");
            menuBtn->setFixedSize(28, 24);
            const QString relPath = w.relativePath;
            connect(menuBtn, &QPushButton::clicked, this, [this, relPath, menuBtn]() {
                showInstalledItemMenu(relPath, menuBtn->mapToGlobal(QPoint(0, menuBtn->height() + 2)));
            });
            rl->addWidget(menuBtn);

            item->setSizeHint(QSize(0, 48));
            m_installedList->addItem(item);
            m_installedList->setItemWidget(item, row);
            ++totalCount;
        }
    }

    if (m_installedCategory == ContentType::Mod && snap.mods.size() > 0 && enabledCount != snap.mods.size()) {
        m_installedTitleLbl->setText(QString("Installed Mods (%1/%2)").arg(enabledCount).arg(totalCount));
    } else {
        m_installedTitleLbl->setText(QString("Installed %1 (%2)").arg(contentTypeName(m_installedCategory)).arg(totalCount));
    }

    QString foot = QString("Target: %1 (%2 • %3)").arg(prof->name, prof->mcVersion, loaderName(prof->loader));
    if (m_installedCategory == ContentType::ResourcePack) {
        foot += " — Installed packs must be activated inside Minecraft's Resource Packs menu.";
    } else if (m_installedCategory == ContentType::ShaderPack) {
        foot += " — Shaders require Iris/Oculus and in-game selection.";
    } else if (m_installedCategory == ContentType::DataPack) {
        foot += " — Scoped to selected world's datapacks/ folder; level.dat is never rewritten.";
    } else if (m_installedCategory == ContentType::Mod) {
        foot += " — Drag & drop .jar files here or use + Add.";
    }
    m_installedLockLbl->setText(foot);
}

void ContentBrowserPage::handleAddLocalContent() {
    const auto* prof = targetProfile();
    if (!prof) return;

    if (m_installedCategory == ContentType::WorldMap) {
        QMenu menu(this);
        menu.addAction("Import World from ZIP Archive...", [this, prof]() {
            const QString zip = QFileDialog::getOpenFileName(this, "Import World ZIP", "", "ZIP Archives (*.zip)");
            if (zip.isEmpty()) return;
            QString folder, err;
            if (!m_state->installedContentService().importWorldFromZip(prof->id, zip, &folder, &err)) {
                QMessageBox::warning(this, "Import World Failed", err);
            }
        });
        menu.addAction("Import World from Folder...", [this, prof]() {
            const QString dir = QFileDialog::getExistingDirectory(this, "Select World Folder");
            if (dir.isEmpty()) return;
            QString folder, err;
            if (!m_state->installedContentService().importWorldFromFolder(prof->id, dir, &folder, &err)) {
                QMessageBox::warning(this, "Import World Failed", err);
            }
        });
        menu.exec(m_instAddBtn->mapToGlobal(QPoint(0, m_instAddBtn->height() + 2)));
        return;
    }

    QStringList files;
    if (m_installedCategory == ContentType::Mod) {
        files = QFileDialog::getOpenFileNames(this, "Add Local Mod JAR(s)", "", "Java Archives (*.jar)");
    } else {
        files = QFileDialog::getOpenFileNames(this, "Add Local Pack Archive(s)", "", "ZIP Archives (*.zip)");
    }
    if (!files.isEmpty()) handleDroppedPaths(files);
}

void ContentBrowserPage::handleDroppedPaths(const QStringList& localPaths) {
    const auto* prof = targetProfile();
    if (!prof || localPaths.isEmpty()) return;

    auto& svc = m_state->installedContentService();
    if (m_installedCategory == ContentType::WorldMap) {
        for (const QString& p : localPaths) {
            QString folder, err;
            const QFileInfo fi(p);
            const bool ok = fi.isDir()
                ? svc.importWorldFromFolder(prof->id, p, &folder, &err)
                : svc.importWorldFromZip(prof->id, p, &folder, &err);
            if (!ok) QMessageBox::warning(this, "Import World Failed", err);
        }
        return;
    }

    QStringList conflicts;
    QString err;
    if (m_installedCategory == ContentType::DataPack) {
        const QString wf = m_instWorldCombo->currentData().toString();
        if (wf.isEmpty()) {
            QMessageBox::information(this, "Select a World", "Create or select a world before adding data packs.");
            return;
        }
        svc.importDataPacks(prof->id, wf, localPaths, false, &conflicts, &err);
        if (!conflicts.isEmpty()) {
            const auto ans = QMessageBox::question(
                this, "Replace Existing Data Packs?",
                QString("%1 file(s) already exist in '%2/datapacks/':\n%3\n\nReplace them?")
                    .arg(conflicts.size()).arg(wf, conflicts.join(", ")));
            if (ans == QMessageBox::Yes) {
                svc.importDataPacks(prof->id, wf, localPaths, true, nullptr, &err);
            }
        }
        if (!err.isEmpty()) QMessageBox::warning(this, "Add Data Packs", err);
        return;
    }

    svc.importFiles(prof->id, installedLocalType(), localPaths, false, &conflicts, &err);
    if (!conflicts.isEmpty()) {
        const auto ans = QMessageBox::question(
            this, "Replace Existing Files?",
            QString("%1 file(s) already exist in this profile:\n%2\n\nReplace them?")
                .arg(conflicts.size()).arg(conflicts.join(", ")));
        if (ans == QMessageBox::Yes) {
            svc.importFiles(prof->id, installedLocalType(), localPaths, true, nullptr, &err);
        }
    }
    if (!err.isEmpty()) QMessageBox::warning(this, "Add Local Content", err);
}

void ContentBrowserPage::handleRemoveSelectedInstalled() {
    const auto* prof = targetProfile();
    if (!prof) return;
    QStringList rels;
    for (auto* it : m_installedList->selectedItems()) rels << it->data(Qt::UserRole).toString();
    if (rels.isEmpty()) return;

    const auto ans = QMessageBox::warning(
        this, "Confirm Permanent Removal",
        QString("Permanently remove %1 selected %2 item%3 from '%4'?")
            .arg(rels.size()).arg(contentTypeName(m_installedCategory), rels.size() == 1 ? "" : "s", prof->name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (ans != QMessageBox::Yes) return;

    QString err;
    auto& svc = m_state->installedContentService();
    if (m_installedCategory == ContentType::WorldMap) {
        for (const QString& rel : rels) {
            const QString wf = rel.section('/', -1);
            if (!svc.deleteWorld(prof->id, wf, &err)) {
                QMessageBox::warning(this, "Delete World Failed", err);
                break;
            }
        }
    } else if (m_installedCategory == ContentType::DataPack) {
        const QString wf = m_instWorldCombo->currentData().toString();
        svc.removeDataPacks(prof->id, wf, rels, &err);
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Data Packs", err);
    } else {
        svc.removeItems(prof->id, installedLocalType(), rels, &err);
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Content", err);
    }
}

void ContentBrowserPage::handleCopySelectedInstalled() {
    const auto* prof = targetProfile();
    if (!prof) return;
    QStringList rels;
    for (auto* it : m_installedList->selectedItems()) rels << it->data(Qt::UserRole).toString();
    if (rels.isEmpty()) return;

    const QString wf = (m_installedCategory == ContentType::DataPack) ? m_instWorldCombo->currentData().toString() : QString();
    CopyContentDialog dlg(m_state, prof->id, installedLocalType(), rels, wf, this);
    dlg.exec();
}

void ContentBrowserPage::showInstalledItemDetails(const InstalledContentItem& item) {
    QString sha1 = item.sha1;
    QString sha512 = item.sha512;
    if (!item.isDirectory && sha1.isEmpty()) {
        m_state->installedContentService().ensureItemHashes(item.profileId, item.type, item.relativePath, &sha1, &sha512);
    }

    QStringList lines;
    lines << QString("Name: %1").arg(item.displayName);
    lines << QString("File: %1").arg(item.fileName);
    lines << QString("Path: %1").arg(item.absolutePath);
    if (!item.modId.isEmpty()) lines << QString("Mod ID: %1").arg(item.modId);
    if (!item.additionalModIds.isEmpty()) lines << QString("Additional IDs: %1").arg(item.additionalModIds.join(", "));
    if (!item.detectedLoader.isEmpty()) lines << QString("Detected Loader: %1").arg(item.detectedLoader);
    if (!item.version.isEmpty()) lines << QString("Version / Format: %1").arg(item.version);
    if (!item.authors.isEmpty()) lines << QString("Author(s): %1").arg(item.authors.join(", "));
    if (item.type == LocalContentType::Mod) {
        lines << QString("State: %1").arg(item.enabled ? "Enabled" : "Disabled (.jar.disabled)");
        lines << QString("Side: %1").arg(modSideName(item.side));
        if (!item.declaredMcVersionRange.isEmpty()) {
            lines << QString("Declared Minecraft Range: %1").arg(item.declaredMcVersionRange);
        }
    }
    lines << QString("Metadata Source: %1").arg(item.metadataSource);
    lines << QString("Compatibility: %1").arg(item.compatSummary);
    if (!item.compatDetails.isEmpty()) lines << "Notes: " + item.compatDetails.join(" ");
    lines << QString("Size: %1  •  Modified: %2").arg(item.sizeText, item.lastModifiedText);
    if (!sha1.isEmpty()) lines << QString("SHA-1: %1").arg(sha1);
    if (!item.dependencies.isEmpty()) {
        QStringList depLines;
        for (const auto& d : item.dependencies) {
            depLines << QString("  • %1 %2 (%3)")
                            .arg(d.modId, d.versionRange.isEmpty() ? "*" : d.versionRange,
                                 d.required ? "required" : "optional");
        }
        lines << "" << "Declared Dependencies:" << depLines.join("\n");
    }
    if (!item.description.isEmpty()) {
        lines << "" << item.description;
    }

    QMessageBox::information(this, "Details — " + item.displayName, lines.join("\n"));
}

void ContentBrowserPage::showInstalledWorldDetails(const InstalledWorldItem& world) {
    QStringList lines;
    lines << QString("World Name (level.dat): %1").arg(world.displayName);
    lines << QString("Save Folder: %1").arg(world.folderName);
    lines << QString("Path: %1").arg(world.absolutePath);
    lines << QString("Minecraft Version: %1 (DataVersion: %2)")
                 .arg(world.mcVersionName.isEmpty() ? "Unknown" : world.mcVersionName)
                 .arg(world.dataVersion);
    lines << QString("Game Mode: %1").arg(world.gameMode);
    if (!world.seedText.isEmpty()) lines << QString("Seed: %1").arg(world.seedText);
    lines << QString("Last Played: %1").arg(world.lastPlayedText);
    lines << QString("Folder Size: %1").arg(world.sizeText);
    lines << QString("Compatibility: %1").arg(world.compatibilityNote);
    lines << QString("World Data Packs (datapacks/): %1").arg(world.dataPacks.size());
    if (!world.nbtEnabledDataPacks.isEmpty()) {
        lines << QString("level.dat Enabled Packs (read-only): %1").arg(world.nbtEnabledDataPacks.join(", "));
    }
    QMessageBox::information(this, "World Details — " + world.displayName, lines.join("\n"));
}

void ContentBrowserPage::showInstalledItemMenu(const QString& itemId, const QPoint& globalPos) {
    const auto* prof = targetProfile();
    if (!prof) return;
    const auto snap = m_state->installedContentService().snapshot(prof->id);

    if (m_installedCategory == ContentType::WorldMap) {
        const QString wf = itemId.section('/', -1);
        const auto* w = snap.findWorld(wf);
        if (!w) return;
        InstalledWorldItem wCopy = *w;
        QMenu menu(this);
        menu.addAction("View World Details", [this, wCopy]() { showInstalledWorldDetails(wCopy); });
        menu.addAction("Open World Folder", [this, wCopy]() {
            const auto res = DirectoryOpener::openDirectory(wCopy.absolutePath, false);
            if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
        });
        menu.addSeparator();
        menu.addAction("Export World to ZIP...", [this, prof, wCopy]() {
            const QString dst = QFileDialog::getSaveFileName(this, "Export World to ZIP", wCopy.folderName + ".zip", "ZIP Archives (*.zip)");
            if (dst.isEmpty()) return;
            QString err;
            if (!m_state->installedContentService().exportWorldToZip(prof->id, wCopy.folderName, dst, &err)) {
                QMessageBox::warning(this, "Export Failed", err);
            } else {
                QMessageBox::information(this, "World Exported", "Exported world archive to:\n" + dst);
            }
        });
        menu.addAction("Duplicate World", [this, prof, wCopy]() {
            QString created, err;
            if (!m_state->installedContentService().duplicateWorld(prof->id, wCopy.folderName, "", &created, &err)) {
                QMessageBox::warning(this, "Duplicate Failed", err);
            }
        });
        menu.addAction("Rename World Folder...", [this, prof, wCopy]() {
            bool ok = false;
            const QString nn = QInputDialog::getText(
                this, "Rename World Folder",
                "New save folder name (renames directory only; preserves level.dat NBT display name):",
                QLineEdit::Normal, wCopy.folderName, &ok);
            if (!ok || nn.trimmed().isEmpty()) return;
            QString err;
            if (!m_state->installedContentService().renameWorldFolder(prof->id, wCopy.folderName, nn.trimmed(), &err)) {
                QMessageBox::warning(this, "Rename Failed", err);
            }
        });
        menu.addAction("Copy World to Another Profile...", [this, prof, wCopy]() {
            CopyContentDialog dlg(m_state, prof->id, LocalContentType::World, {wCopy.relativePath}, QString(), this);
            dlg.exec();
        });
        menu.addSeparator();
        menu.addAction("Delete World...", [this, prof, wCopy]() {
            const auto ans = QMessageBox::warning(
                this, "Confirm Permanent World Deletion",
                QString("Permanently delete world '%1' (folder '%2', %3)?\nThis cannot be undone.")
                    .arg(wCopy.displayName, wCopy.folderName, wCopy.sizeText),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
            QString err;
            if (!m_state->installedContentService().deleteWorld(prof->id, wCopy.folderName, &err)) {
                QMessageBox::warning(this, "Delete World Failed", err);
            }
        });
        menu.exec(globalPos);
        return;
    }

    const InstalledContentItem* found = nullptr;
    auto searchIn = [&](const QVector<InstalledContentItem>& vec) {
        for (const auto& it : vec) if (it.relativePath == itemId) { found = &it; return; }
    };
    if (m_installedCategory == ContentType::Mod) searchIn(snap.mods);
    else if (m_installedCategory == ContentType::ShaderPack) searchIn(snap.shaderPacks);
    else if (m_installedCategory == ContentType::ResourcePack) searchIn(snap.resourcePacks);
    else if (m_installedCategory == ContentType::TexturePack) searchIn(snap.texturePacks);
    else if (m_installedCategory == ContentType::DataPack) {
        if (const auto* w = snap.findWorld(m_instWorldCombo->currentData().toString())) {
            searchIn(w->dataPacks);
        }
    }
    if (!found) return;
    InstalledContentItem itemCopy = *found;

    QMenu menu(this);
    if (itemCopy.type == LocalContentType::Mod
        && (itemCopy.compatStatus == LocalCompatStatus::MissingDependency
            || itemCopy.compatStatus == LocalCompatStatus::DisabledDependency)) {
        menu.addAction("Install Missing Dependencies...", [this, itemCopy]() {
            openInstallMissingDependenciesDialog(itemCopy.relativePath);
        });
        menu.addSeparator();
    }
    const auto pinRec = m_state->contentUpdateService().pinForItem(prof->id, itemCopy.type, itemCopy.relativePath);
    const ContentUpdateEntry* updEntry = nullptr;
    if (m_lastUpdateReport.profileId == prof->id) {
        for (const auto& ue : m_lastUpdateReport.entries) {
            if (ue.installedItem.relativePath == itemCopy.relativePath) { updEntry = &ue; break; }
        }
    }

    if (updEntry && updEntry->status == ContentUpdateStatus::UpdateAvailable) {
        menu.addAction(QString("Update to %1...").arg(updEntry->latestEligibleVersion.versionNumber),
                       [this, prof, itemCopy]() {
            ContentUpdateDialog dlg(m_state, prof->id, m_lastUpdateReport, itemCopy.relativePath, this);
            if (dlg.exec() == QDialog::Accepted) {
                m_state->contentUpdateService().checkUpdatesForProfile(prof->id, false);
            }
        });
    }
    if (pinRec.isPinned()) {
        menu.addAction(QString("Unpin Version (%1)").arg(pinRec.pinnedVersionNumber), [this, prof, itemCopy]() {
            m_state->contentUpdateService().unpinItem(prof->id, itemCopy.type, itemCopy.relativePath);
        });
    } else {
        menu.addAction("Pin Current Version (Exclude from Update All)", [this, prof, itemCopy]() {
            m_state->contentUpdateService().pinItemVersion(prof->id, itemCopy, true);
        });
    }
    auto* chMenu = menu.addMenu("Allowed Release Channels");
    const auto curCh = pinRec.allowedChannels;
    auto addChAct = [&](const QString& label, ReleaseChannelMask mask) {
        auto* a = chMenu->addAction(label, [this, prof, itemCopy, mask]() {
            m_state->contentUpdateService().setItemAllowedChannels(prof->id, itemCopy, mask);
        });
        a->setCheckable(true);
        a->setChecked(curCh == mask);
    };
    addChAct("Release Only (Default)", ReleaseChannelFlag::Release);
    addChAct("Release + Beta", ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta);
    addChAct("Release + Beta + Alpha", ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta | ReleaseChannelFlag::Alpha);
    menu.addSeparator();

    if (itemCopy.supportsEnableToggle) {
        menu.addAction(itemCopy.enabled ? "Disable Mod (.jar.disabled)" : "Enable Mod (.jar)", [this, prof, itemCopy, snap]() {
            if (itemCopy.enabled) {
                const auto deps = DependencyResolver::findDependentInstalledMods(snap, itemCopy.relativePath);
                if (!deps.isEmpty()) {
                    QStringList names;
                    for (const auto& d : deps) names << QString("• %1 (requires %2)").arg(d.dependentDisplayName, d.declaredRequirement);
                    const auto ans = QMessageBox::warning(
                        this, "Dependency Warning",
                        QString("Other enabled mod(s) declare a required dependency on '%1':\n\n%2\n\nDisable '%1' anyway?")
                            .arg(itemCopy.displayName, names.join("\n")),
                        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
                    if (ans != QMessageBox::Yes) return;
                }
            }
            QString err;
            if (!m_state->installedContentService().setModEnabled(prof->id, itemCopy.relativePath, !itemCopy.enabled, nullptr, &err)) {
                QMessageBox::warning(this, "Unable to Toggle Mod", err);
            }
        });
        menu.addSeparator();
    }
    menu.addAction("View Details && Dependencies", [this, itemCopy]() { showInstalledItemDetails(itemCopy); });
    menu.addAction(itemCopy.type == LocalContentType::DataPack ? "Copy to Another World..." : "Copy to Another Profile...",
                   [this, prof, itemCopy]() {
        CopyContentDialog dlg(m_state, prof->id, itemCopy.type, {itemCopy.relativePath}, itemCopy.worldFolder, this);
        dlg.exec();
    });
    menu.addSeparator();
    menu.addAction("Remove File...", [this, prof, itemCopy, snap]() {
        QString extraWarn;
        if (itemCopy.type == LocalContentType::Mod) {
            const auto deps = DependencyResolver::findDependentInstalledMods(snap, itemCopy.relativePath);
            if (!deps.isEmpty()) {
                QStringList names;
                for (const auto& d : deps) names << QString("• %1 (requires %2)").arg(d.dependentDisplayName, d.declaredRequirement);
                extraWarn = QString("\n\nWARNING: Installed mod(s) require '%1':\n%2\n(Dependent mods will NOT be automatically deleted.)")
                                .arg(itemCopy.displayName, names.join("\n"));
            }
        }
        const auto ans = QMessageBox::warning(
            this, "Confirm Permanent Removal",
            QString("Permanently remove '%1' (%2) from '%3'?%4")
                .arg(itemCopy.displayName, itemCopy.fileName, prof->name, extraWarn),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        QString err;
        if (itemCopy.type == LocalContentType::DataPack) {
            m_state->installedContentService().removeDataPacks(prof->id, itemCopy.worldFolder, {itemCopy.relativePath}, &err);
        } else {
            m_state->installedContentService().removeItems(prof->id, itemCopy.type, {itemCopy.relativePath}, &err);
        }
        if (!err.isEmpty()) QMessageBox::warning(this, "Remove Failed", err);
    });
    menu.exec(globalPos);
}

} // namespace hiko
