#include "ContentDetailDialog.h"
#include "DependencyDialog.h"
#include "ModpackInstallDialog.h"
#include "../widgets/IconFactory.h"

#include <QDesktopServices>
#include <QFrame>
#include <QMessageBox>
#include <QPixmap>
#include <QScrollArea>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace hiko {

namespace {

QString formatCompactCount(qint64 n) {
    if (n >= 1000000) return QString("%1M").arg(n / 1000000.0, 0, 'f', 1);
    if (n >= 1000) return QString("%1K").arg(n / 1000.0, 0, 'f', 1);
    return QString::number(n);
}

QString formatFileSize(qint64 bytes) {
    if (bytes < 0) return "Unknown size";
    if (bytes >= 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    if (bytes >= 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QString("%1 B").arg(bytes);
}

} // namespace

ContentDetailDialog::ContentDetailDialog(const RemoteProjectSummary& summary,
                                         AppState* state,
                                         const QString& targetProfileId,
                                         QWidget* parent)
    : QDialog(parent),
      m_summary(summary),
      m_state(state),
      m_targetProfileId(targetProfileId),
      m_activeProvider(summary.providerId),
      m_activeProjectId(summary.projectId) {
    setWindowTitle(QString("%1 — %2").arg(summary.name, providerDisplayName(summary.providerId)));
    resize(820, 640);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    // ================= Header =================
    auto* hdrCard = new QFrame(this);
    hdrCard->setObjectName("Card");
    auto* hl = new QHBoxLayout(hdrCard);
    hl->setContentsMargins(12, 10, 12, 10);
    hl->setSpacing(12);

    m_iconLbl = new QLabel(hdrCard);
    m_iconLbl->setFixedSize(56, 56);
    m_iconLbl->setAlignment(Qt::AlignCenter);
    m_iconLbl->setPixmap(IconFactory::projectPixmap(summary.name, "#3EB489", summary.contentType, 48));
    hl->addWidget(m_iconLbl);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(3);
    m_titleLbl = new QLabel(summary.name, hdrCard);
    m_titleLbl->setObjectName("PageTitle");
    m_metaLbl = new QLabel(hdrCard);
    m_metaLbl->setObjectName("MutedLabel");
    m_metaLbl->setWordWrap(true);
    m_statsLbl = new QLabel(hdrCard);
    m_statsLbl->setObjectName("MutedLabel");
    titleCol->addWidget(m_titleLbl);
    titleCol->addWidget(m_metaLbl);
    titleCol->addWidget(m_statsLbl);
    hl->addLayout(titleCol, 1);

    auto* rightCol = new QVBoxLayout();
    rightCol->setSpacing(6);
    m_sourceCombo = new QComboBox(hdrCard);
    m_sourceCombo->setMinimumWidth(190);
    m_sourceCombo->addItem(QIcon(IconFactory::providerIcon(summary.providerId, 14)),
                           QString("%1 (Primary)").arg(providerDisplayName(summary.providerId)),
                           QVariantList{static_cast<int>(summary.providerId), summary.projectId});
    for (const auto& alt : summary.alternateSources) {
        m_sourceCombo->addItem(QIcon(IconFactory::providerIcon(alt.providerId, 14)),
                               QString("%1 (Verified: %2)").arg(providerDisplayName(alt.providerId), alt.evidenceType),
                               QVariantList{static_cast<int>(alt.providerId), alt.projectId});
    }
    m_sourceCombo->setEnabled(m_sourceCombo->count() > 1);
    rightCol->addWidget(m_sourceCombo);

    m_refreshBtn = new QPushButton("Refresh", hdrCard);
    rightCol->addWidget(m_refreshBtn);
    hl->addLayout(rightCol);
    root->addWidget(hdrCard);

    // Status / Cache / Offline Banner
    m_statusBanner = new QLabel("Loading project details and releases...", this);
    m_statusBanner->setObjectName("MutedLabel");
    m_statusBanner->setWordWrap(true);
    root->addWidget(m_statusBanner);

    // ================= Tabs (Overview + Versions & Dependencies) =================
    auto* tabs = new QTabWidget(this);

    // Tab 1: Overview
    auto* overviewTab = new QWidget(tabs);
    auto* ol = new QVBoxLayout(overviewTab);
    ol->setContentsMargins(10, 10, 10, 10);
    ol->setSpacing(8);

    auto* linksRow = new QWidget(overviewTab);
    m_linksLay = new QHBoxLayout(linksRow);
    m_linksLay->setContentsMargins(0, 0, 0, 0);
    m_linksLay->setSpacing(6);
    ol->addWidget(linksRow);

    m_descBrowser = new QTextBrowser(overviewTab);
    m_descBrowser->setOpenExternalLinks(false);
    m_descBrowser->setReadOnly(true);
    m_descBrowser->setPlainText(summary.summary);
    ol->addWidget(m_descBrowser, 1);

    // Gallery strip (hidden until images exist)
    m_galleryContainer = new QWidget(overviewTab);
    m_galleryContainer->setVisible(false);
    auto* galWrap = new QVBoxLayout(m_galleryContainer);
    galWrap->setContentsMargins(0, 4, 0, 0);
    galWrap->setSpacing(4);
    auto* galTitle = new QLabel("Screenshots (click to enlarge)", m_galleryContainer);
    galTitle->setObjectName("SectionTitle");
    galWrap->addWidget(galTitle);
    auto* galScroll = new QScrollArea(m_galleryContainer);
    galScroll->setWidgetResizable(true);
    galScroll->setFixedHeight(112);
    galScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    galScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* galInner = new QWidget(galScroll);
    m_galleryLay = new QHBoxLayout(galInner);
    m_galleryLay->setContentsMargins(4, 4, 4, 4);
    m_galleryLay->setSpacing(8);
    m_galleryLay->addStretch();
    galScroll->setWidget(galInner);
    galWrap->addWidget(galScroll);
    ol->addWidget(m_galleryContainer);

    tabs->addTab(overviewTab, "Overview");

    // Tab 2: Releases & Dependencies
    auto* verTab = new QWidget(tabs);
    auto* vl = new QVBoxLayout(verTab);
    vl->setContentsMargins(10, 10, 10, 10);
    vl->setSpacing(8);

    auto* verPickRow = new QHBoxLayout();
    verPickRow->addWidget(new QLabel("Release:", verTab));
    m_versionCombo = new QComboBox(verTab);
    m_versionCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    verPickRow->addWidget(m_versionCombo, 1);
    vl->addLayout(verPickRow);

    m_versionMetaLbl = new QLabel("Loading releases...", verTab);
    m_versionMetaLbl->setObjectName("MutedLabel");
    m_versionMetaLbl->setWordWrap(true);
    vl->addWidget(m_versionMetaLbl);

    m_compatWarningLbl = new QLabel(verTab);
    m_compatWarningLbl->setWordWrap(true);
    m_compatWarningLbl->setVisible(false);
    vl->addWidget(m_compatWarningLbl);

    auto* clTitle = new QLabel("Changelog", verTab);
    clTitle->setObjectName("SectionTitle");
    vl->addWidget(clTitle);
    m_changelogBrowser = new QTextBrowser(verTab);
    m_changelogBrowser->setOpenExternalLinks(false);
    m_changelogBrowser->setMaximumHeight(130);
    vl->addWidget(m_changelogBrowser);

    auto* depTitle = new QLabel("Declared Dependencies (Milestone 3.0 reports dependencies honestly; automatic solver arrives in Milestone 3.1)", verTab);
    depTitle->setObjectName("SectionTitle");
    depTitle->setWordWrap(true);
    vl->addWidget(depTitle);
    m_depList = new QListWidget(verTab);
    m_depList->setMinimumHeight(110);
    vl->addWidget(m_depList, 1);

    tabs->addTab(verTab, "Versions && Dependencies");
    root->addWidget(tabs, 1);

    // ================= World Selector (Data Packs only) =================
    m_worldRow = new QWidget(this);
    auto* wl = new QHBoxLayout(m_worldRow);
    wl->setContentsMargins(0, 0, 0, 0);
    wl->addWidget(new QLabel("Destination World (Data Pack):", m_worldRow));
    m_worldCombo = new QComboBox(m_worldRow);
    wl->addWidget(m_worldCombo, 1);
    m_worldRow->setVisible(summary.contentType == ContentType::DataPack);
    root->addWidget(m_worldRow);

    // ================= Install Progress & Footer Actions =================
    m_installProg = new QProgressBar(this);
    m_installProg->setRange(0, 100);
    m_installProg->setVisible(false);
    root->addWidget(m_installProg);

    m_installStatusLbl = new QLabel(this);
    m_installStatusLbl->setObjectName("MutedLabel");
    m_installStatusLbl->setWordWrap(true);
    m_installStatusLbl->setVisible(false);
    root->addWidget(m_installStatusLbl);

    auto* foot = new QHBoxLayout();
    const auto* prof = m_state ? m_state->findTarget(m_targetProfileId) : nullptr;
    auto* destLbl = new QLabel(
        prof ? QString("Target Profile: %1 (%2 · %3)").arg(prof->name, prof->mcVersion, loaderName(prof->loader))
             : QString("No target profile selected"),
        this);
    destLbl->setObjectName("MutedLabel");
    foot->addWidget(destLbl);
    foot->addStretch();

    m_officialBtn = new QPushButton("Open Official Page", this);
    m_officialBtn->setVisible(!summary.websiteUrl.isEmpty());
    m_cancelInstallBtn = new QPushButton("Cancel Download", this);
    m_cancelInstallBtn->setVisible(false);
    m_installBtn = new QPushButton("Install Selected Version", this);
    m_installBtn->setObjectName("PrimaryBtn");
    m_installBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", this);

    foot->addWidget(m_officialBtn);
    foot->addWidget(m_cancelInstallBtn);
    foot->addWidget(m_installBtn);
    foot->addWidget(closeBtn);
    root->addLayout(foot);

    // Connections
    connect(m_sourceCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &ContentDetailDialog::onSourceChanged);
    connect(m_refreshBtn, &QPushButton::clicked, this, [this]() { requestActiveSource(true); });
    connect(m_versionCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &ContentDetailDialog::onVersionSelectionChanged);
    connect(m_installBtn, &QPushButton::clicked, this, &ContentDetailDialog::onInstallClicked);
    connect(m_officialBtn, &QPushButton::clicked, this, &ContentDetailDialog::onOpenOfficialPageClicked);
    connect(m_cancelInstallBtn, &QPushButton::clicked, this, [this]() {
        if (m_state) m_state->contentInstallService().cancelInstall();
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_descBrowser, &QTextBrowser::anchorClicked, this, [this](const QUrl& u) { openSafeHttpsUrl(u.toString()); });
    connect(m_changelogBrowser, &QTextBrowser::anchorClicked, this, [this](const QUrl& u) { openSafeHttpsUrl(u.toString()); });

    if (m_state) {
        auto& mgr = m_state->contentBrowserManager();
        connect(&mgr, &ContentBrowserManager::projectDetailsFinished, this, &ContentDetailDialog::onProjectDetailsFinished);
        connect(&mgr, &ContentBrowserManager::versionsFinished, this, &ContentDetailDialog::onVersionsFinished);
        connect(&mgr.mediaCache(), &RemoteMediaCache::mediaReady, this, &ContentDetailDialog::onMediaReady);
        connect(&mgr.installService(), &ContentInstallService::installProgress, this, &ContentDetailDialog::onInstallProgress);
        connect(&mgr.installService(), &ContentInstallService::installFinished, this, &ContentDetailDialog::onInstallFinished);
    }

    populateHeaderFromSummary(m_summary);
    rebuildWorldSelector();
    requestActiveSource(false);
}

ContentDetailDialog::~ContentDetailDialog() = default;

void ContentDetailDialog::openSafeHttpsUrl(const QString& rawUrl) {
    const QUrl u(rawUrl.trimmed());
    if (!u.isValid() || u.scheme().toLower() != "https") return;
    QDesktopServices::openUrl(u);
}

void ContentDetailDialog::populateHeaderFromSummary(const RemoteProjectSummary& sum) {
    m_titleLbl->setText(sum.name);
    const QString authorStr = sum.authors.isEmpty() ? "Unknown author" : sum.authors.join(", ");
    const QString catsStr = sum.categories.isEmpty() ? contentTypeName(sum.contentType) : sum.categories.mid(0, 5).join(", ");
    m_metaLbl->setText(QString("by %1  ·  %2  ·  %3")
                           .arg(authorStr, providerDisplayName(sum.providerId), catsStr));

    QStringList stats;
    if (sum.downloads > 0) stats << QString("%1 downloads").arg(formatCompactCount(sum.downloads));
    if (sum.followers > 0) stats << QString("%1 followers/stars").arg(formatCompactCount(sum.followers));
    if (!sum.updatedAt.isEmpty()) stats << QString("Updated %1").arg(sum.updatedAt.left(10));
    if (!m_details.licenseId.isEmpty()) stats << QString("License: %1").arg(m_details.licenseId);
    m_statsLbl->setText(stats.join("   ·   "));

    if (m_state && !sum.iconUrl.isEmpty()) {
        const QString cachedPath = m_state->remoteMediaCache().cachedPathForUrl(sum.iconUrl);
        if (!cachedPath.isEmpty()) {
            QPixmap px(cachedPath);
            if (!px.isNull()) {
                m_iconLbl->setPixmap(px.scaled(52, 52, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        } else {
            m_state->remoteMediaCache().fetchImage(sum.iconUrl, m_state->isOfflineMode());
        }
    }
}

void ContentDetailDialog::rebuildWorldSelector() {
    m_worldCombo->clear();
    if (!m_state || m_targetProfileId.isEmpty()) return;
    const auto snap = m_state->installedContentService().snapshot(m_targetProfileId);
    for (const auto& w : snap.worlds) {
        m_worldCombo->addItem(QString("%1 (%2)").arg(w.displayName, w.folderName), w.folderName);
    }
    if (m_worldCombo->count() == 0) {
        m_worldCombo->addItem("No worlds found in profile", QString());
    }
}

void ContentDetailDialog::onSourceChanged(int index) {
    const QVariantList data = m_sourceCombo->itemData(index).toList();
    if (data.size() != 2) return;
    m_activeProvider = static_cast<ProviderId>(data[0].toInt());
    m_activeProjectId = data[1].toString();
    requestActiveSource(false);
}

void ContentDetailDialog::requestActiveSource(bool bypassCache) {
    if (!m_state) return;
    m_detailsLoaded = false;
    m_versionsLoaded = false;
    m_versions.clear();
    m_versionCombo->clear();
    m_installBtn->setEnabled(false);
    m_statusBanner->setText(QString("Fetching details and versions from %1...").arg(providerDisplayName(m_activeProvider)));

    auto& mgr = m_state->contentBrowserManager();
    mgr.fetchProjectDetails(m_activeProvider, m_activeProjectId, bypassCache);
    mgr.fetchVersions(m_activeProvider, m_activeProjectId, {}, {}, bypassCache);
}

void ContentDetailDialog::onProjectDetailsFinished(ProviderId pid,
                                                   const QString& projectId,
                                                   const RemoteProjectDetails& details,
                                                   const QString& errorMessage) {
    if (pid != m_activeProvider || projectId.compare(m_activeProjectId, Qt::CaseInsensitive) != 0) return;

    if (!errorMessage.isEmpty() || !details.loaded) {
        m_statusBanner->setText(QString("Could not load full project details: %1").arg(errorMessage));
        return;
    }

    m_details = details;
    // Preserve contentType from browse context for GitHub/GitLab/DirectUrl where repo API lacks MC type
    if (pid == ProviderId::GitHub || pid == ProviderId::GitLab || pid == ProviderId::DirectUrl) {
        m_details.summary.contentType = m_summary.contentType;
    }
    m_detailsLoaded = true;
    populateHeaderFromSummary(m_details.summary);

    if (m_details.bodyFormat == "markdown") {
        m_descBrowser->setMarkdown(m_details.fullDescription);
    } else {
        m_descBrowser->setPlainText(m_details.fullDescription);
    }

    // Rebuild links bar
    while (QLayoutItem* item = m_linksLay->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    auto addLinkBtn = [this](const QString& label, const QString& url) {
        if (url.trimmed().isEmpty()) return;
        auto* btn = new QPushButton(label, this);
        connect(btn, &QPushButton::clicked, this, [this, url]() { openSafeHttpsUrl(url); });
        m_linksLay->addWidget(btn);
    };
    addLinkBtn("Official Page", m_details.summary.websiteUrl);
    addLinkBtn("Source Code", m_details.summary.sourceRepoUrl);
    addLinkBtn("Issue Tracker", m_details.issuesUrl);
    addLinkBtn("Wiki / Docs", m_details.wikiUrl);
    m_linksLay->addStretch();

    m_officialBtn->setVisible(!m_details.summary.websiteUrl.isEmpty());
    populateGallery(m_details.gallery);

    QString status = QString("Loaded from %1").arg(providerDisplayName(pid));
    if (m_details.fromCache) status += m_details.cacheExpired ? " (expired cache / offline)" : " (cached)";
    m_statusBanner->setText(status);
}

void ContentDetailDialog::populateGallery(const QVector<RemoteGalleryImage>& gallery) {
    m_galleryButtons.clear();
    m_galleryTitles.clear();
    while (QLayoutItem* item = m_galleryLay->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    if (gallery.isEmpty()) {
        m_galleryContainer->setVisible(false);
        return;
    }

    m_galleryContainer->setVisible(true);
    const int count = qMin(gallery.size(), 8);
    for (int i = 0; i < count; ++i) {
        const auto& g = gallery[i];
        auto* btn = new QPushButton("Loading...", m_galleryContainer);
        btn->setFixedSize(148, 88);
        btn->setToolTip(g.title.isEmpty() ? g.url : g.title);
        m_galleryButtons.insert(g.url, btn);
        m_galleryTitles.insert(g.url, g.title.isEmpty() ? QString("Screenshot %1").arg(i + 1) : g.title);

        if (m_state) {
            const QString cached = m_state->remoteMediaCache().cachedPathForUrl(g.url);
            if (!cached.isEmpty()) {
                QPixmap px(cached);
                if (!px.isNull()) {
                    btn->setText({});
                    btn->setIcon(QIcon(px.scaled(140, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
                    btn->setIconSize(QSize(140, 80));
                }
            } else {
                m_state->remoteMediaCache().fetchImage(g.url, m_state->isOfflineMode());
            }
        }

        connect(btn, &QPushButton::clicked, this, [this, url = g.url]() {
            if (!m_state) return;
            const QString local = m_state->remoteMediaCache().cachedPathForUrl(url);
            if (local.isEmpty()) return;
            QPixmap px(local);
            if (px.isNull()) return;
            QDialog preview(this);
            preview.setWindowTitle(m_galleryTitles.value(url, "Screenshot"));
            preview.resize(860, 560);
            auto* pl = new QVBoxLayout(&preview);
            auto* imgLbl = new QLabel(&preview);
            imgLbl->setAlignment(Qt::AlignCenter);
            imgLbl->setPixmap(px.scaled(820, 500, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            pl->addWidget(imgLbl, 1);
            auto* okBtn = new QPushButton("Close", &preview);
            connect(okBtn, &QPushButton::clicked, &preview, &QDialog::accept);
            pl->addWidget(okBtn, 0, Qt::AlignRight);
            preview.exec();
        });
        m_galleryLay->addWidget(btn);
    }
    m_galleryLay->addStretch();
}

void ContentDetailDialog::onMediaReady(const QString& url, const QString& localFilePath) {
    if (localFilePath.isEmpty()) return;
    QPixmap px(localFilePath);
    if (px.isNull()) return;

    const QString activeIconUrl = m_detailsLoaded ? m_details.summary.iconUrl : m_summary.iconUrl;
    if (url == activeIconUrl) {
        m_iconLbl->setPixmap(px.scaled(52, 52, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    if (auto* btn = m_galleryButtons.value(url, nullptr)) {
        btn->setText({});
        btn->setIcon(QIcon(px.scaled(140, 80, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        btn->setIconSize(QSize(140, 80));
    }
}

void ContentDetailDialog::onVersionsFinished(ProviderId pid,
                                             const QString& projectId,
                                             const QVector<RemoteVersionInfo>& versions,
                                             bool fromCache,
                                             bool cacheExpired,
                                             const QString& errorMessage) {
    if (pid != m_activeProvider || projectId.compare(m_activeProjectId, Qt::CaseInsensitive) != 0) return;

    m_versions = versions;
    m_versionsLoaded = true;
    m_versionCombo->blockSignals(true);
    m_versionCombo->clear();

    if (!errorMessage.isEmpty()) {
        m_versionMetaLbl->setText(QString("Failed to load releases: %1").arg(errorMessage));
        m_versionCombo->blockSignals(false);
        m_installBtn->setEnabled(false);
        return;
    }

    if (m_versions.isEmpty()) {
        m_versionMetaLbl->setText("No downloadable releases found for this project.");
        m_versionCombo->blockSignals(false);
        m_installBtn->setEnabled(false);
        return;
    }

    for (const auto& v : m_versions) {
        QString label = QString("%1  [%2]").arg(v.versionNumber.isEmpty() ? v.name : v.versionNumber,
                                                remoteReleaseChannelName(v.channel));
        if (!v.mcVersions.isEmpty()) {
            const QStringList shown = v.mcVersions.size() > 3
                                          ? (v.mcVersions.mid(0, 3) << QString("+%1").arg(v.mcVersions.size() - 3))
                                          : v.mcVersions;
            label += QString("  ·  MC %1").arg(shown.join(", "));
        }
        if (!v.loaders.isEmpty()) {
            label += QString("  ·  %1").arg(v.loaders.join("/"));
        }
        if (!v.allowsDirectDownload) {
            label += "  ·  External Download Only";
        }
        m_versionCombo->addItem(label);
    }

    const GameProfile* prof = m_state ? m_state->findTarget(m_targetProfileId) : nullptr;
    const int bestIdx = ContentBrowserManager::selectBestVersionIndex(m_versions, prof, m_summary.contentType);
    m_versionCombo->setCurrentIndex(qBound(0, bestIdx, m_versions.size() - 1));
    m_versionCombo->blockSignals(false);

    if (fromCache) {
        m_statusBanner->setText(m_statusBanner->text() + (cacheExpired ? " · Releases from expired cache" : " · Releases cached"));
    }
    updateSelectedVersionDetails();
}

void ContentDetailDialog::onVersionSelectionChanged(int /*index*/) {
    updateSelectedVersionDetails();
}

void ContentDetailDialog::updateSelectedVersionDetails() {
    const int idx = m_versionCombo->currentIndex();
    if (idx < 0 || idx >= m_versions.size() || !m_state) {
        m_installBtn->setEnabled(false);
        return;
    }

    const auto& v = m_versions[idx];
    const auto* f = v.primaryFile();
    const RemoteProjectSummary& sum = m_detailsLoaded ? m_details.summary : m_summary;
    const QString worldFolder = (sum.contentType == ContentType::DataPack)
                                    ? m_worldCombo->currentData().toString()
                                    : QString();
    const auto prev = m_state->contentInstallService().buildInstallPreview(m_targetProfileId, sum, v, worldFolder);

    QStringList meta;
    if (f) meta << QString("File: %1 (%2)").arg(f->fileName, formatFileSize(f->sizeBytes));
    if (!v.publishedAt.isEmpty()) meta << QString("Published: %1").arg(v.publishedAt.left(10));
    if (!v.mcVersions.isEmpty()) meta << QString("MC: %1").arg(v.mcVersions.join(", "));
    if (!v.loaders.isEmpty()) meta << QString("Loaders: %1").arg(v.loaders.join(", "));
    m_versionMetaLbl->setText(meta.join("   ·   "));

    if (!prev.warnings.isEmpty()) {
        m_compatWarningLbl->setVisible(true);
        m_compatWarningLbl->setText(QString::fromUtf8("⚠ ") + prev.warnings.join("\n⚠ "));
        m_compatWarningLbl->setStyleSheet("color: #f59e0b; font-weight: 500;");
    } else {
        m_compatWarningLbl->setVisible(true);
        m_compatWarningLbl->setText(QString::fromUtf8("✓ Compatible with destination profile."));
        m_compatWarningLbl->setStyleSheet("color: #22c55e; font-weight: 500;");
    }

    if (v.changelog.trimmed().isEmpty()) {
        m_changelogBrowser->setPlainText("No changelog provided for this release.");
    } else {
        m_changelogBrowser->setMarkdown(v.changelog);
    }

    // Dependencies list
    m_depList->clear();
    if (prev.dependencyChecks.isEmpty()) {
        m_depList->addItem("No upstream dependencies declared for this release.");
    } else {
        for (const auto& dc : prev.dependencyChecks) {
            auto* item = new QListWidgetItem(m_depList);
            auto* row = new QWidget(m_depList);
            auto* rl = new QHBoxLayout(row);
            rl->setContentsMargins(6, 4, 6, 4);
            rl->setSpacing(8);

            QString stateTag;
            switch (dc.state) {
                case DependencyCheckState::Satisfied:           stateTag = "[Satisfied]"; break;
                case DependencyCheckState::MissingRequired:     stateTag = "[MISSING REQUIRED]"; break;
                case DependencyCheckState::MissingOptional:     stateTag = "[Optional]"; break;
                case DependencyCheckState::IncompatiblePresent: stateTag = "[INCOMPATIBLE]"; break;
                case DependencyCheckState::Embedded:            stateTag = "[Embedded]"; break;
                case DependencyCheckState::Unknown:             stateTag = "[Unknown]"; break;
            }
            const QString depLabel = dc.dep.displayName.isEmpty() ? dc.dep.projectId : dc.dep.displayName;
            auto* lbl = new QLabel(QString("%1 %2 — %3").arg(stateTag, depLabel, dc.explanation), row);
            lbl->setWordWrap(true);
            rl->addWidget(lbl, 1);

            if ((dc.state == DependencyCheckState::MissingRequired || dc.state == DependencyCheckState::MissingOptional)
                && !dc.dep.projectId.isEmpty()
                && (dc.dep.providerId == ProviderId::Modrinth || dc.dep.providerId == ProviderId::CurseForge)) {
                auto* viewBtn = new QPushButton("View Dependency", row);
                connect(viewBtn, &QPushButton::clicked, this, [this, dep = dc.dep]() {
                    RemoteProjectSummary depSum;
                    depSum.providerId = dep.providerId;
                    depSum.projectId = dep.projectId;
                    depSum.name = dep.displayName.isEmpty() ? dep.projectId : dep.displayName;
                    depSum.contentType = ContentType::Mod;
                    ContentDetailDialog child(depSum, m_state, m_targetProfileId, this);
                    child.exec();
                });
                rl->addWidget(viewBtn);
            }

            item->setSizeHint(QSize(0, 36));
            m_depList->setItemWidget(item, row);
        }
    }

    const bool isModpack = (sum.contentType == ContentType::Modpack);
    const bool canInstall = isModpack
                                ? (v.allowsDirectDownload && !m_installingHere)
                                : (!m_targetProfileId.isEmpty()
                                   && prev.directDownloadAllowed
                                   && !prev.profileRunning
                                   && !prev.targetFilePath.isEmpty()
                                   && !m_installingHere);
    m_installBtn->setEnabled(canInstall);
    if (!v.allowsDirectDownload) {
        m_installBtn->setText("External Download Only");
        m_officialBtn->setVisible(true);
    } else if (isModpack) {
        m_installBtn->setText("Install Modpack...");
    } else {
        m_installBtn->setText("Install Selected Version");
    }
}

void ContentDetailDialog::onOpenOfficialPageClicked() {
    const int idx = m_versionCombo->currentIndex();
    if (idx >= 0 && idx < m_versions.size() && !m_versions[idx].officialPageUrl.isEmpty()) {
        openSafeHttpsUrl(m_versions[idx].officialPageUrl);
        return;
    }
    const QString url = m_detailsLoaded ? m_details.summary.websiteUrl : m_summary.websiteUrl;
    openSafeHttpsUrl(url);
}

void ContentDetailDialog::onInstallClicked() {
    const int idx = m_versionCombo->currentIndex();
    if (idx < 0 || idx >= m_versions.size() || !m_state) return;

    const RemoteProjectSummary& sum = m_detailsLoaded ? m_details.summary : m_summary;

    // Ready-made Modpack installation creates a brand-new independent profile (§9-§11)
    if (sum.contentType == ContentType::Modpack) {
        ModpackInstallDialog mpDlg(sum, m_state, m_versions[idx].versionId, this);
        if (mpDlg.exec() == QDialog::Accepted) {
            m_installStatusLbl->setVisible(true);
            m_installStatusLbl->setText(QString::fromUtf8("✓ Installed modpack '%1' as a new independent profile on Home.").arg(sum.name));
        }
        return;
    }

    // For Modrinth & CurseForge projects, route through the unified DependencyDialog
    // so required & optional dependencies are automatically resolved and transactionally installed!
    if (sum.providerId == ProviderId::Modrinth || sum.providerId == ProviderId::CurseForge) {
        DependencyDialog depDlg(sum, m_state, m_targetProfileId, m_versions[idx].versionId, this);
        if (depDlg.exec() == QDialog::Accepted) {
            m_installStatusLbl->setVisible(true);
            m_installStatusLbl->setText(QString::fromUtf8("✓ Installed %1 and resolved dependencies.").arg(sum.name));
            updateSelectedVersionDetails();
        }
        return;
    }

    const QString worldFolder = (sum.contentType == ContentType::DataPack)
                                    ? m_worldCombo->currentData().toString()
                                    : QString();
    const auto prev = m_state->contentInstallService().buildInstallPreview(m_targetProfileId, sum, m_versions[idx], worldFolder);

    bool replaceExisting = false;
    if (prev.filenameCollision) {
        const auto ans = QMessageBox::question(
            this,
            "File Already Exists",
            QString("'%1' already exists in the destination directory.\n\nReplace the existing file?")
                .arg(prev.selectedFile.fileName),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (ans != QMessageBox::Yes) return;
        replaceExisting = true;
    }

    if (!prev.matchesProfileMcVersion || !prev.matchesProfileLoader) {
        const auto ans = QMessageBox::warning(
            this,
            "Compatibility Warning",
            QString("%1\n\nInstall anyway into the selected profile?").arg(prev.warnings.join("\n")),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (ans != QMessageBox::Yes) return;
    }

    QString err;
    m_installingHere = true;
    m_installBtn->setEnabled(false);
    m_cancelInstallBtn->setVisible(true);
    m_installProg->setValue(0);
    m_installProg->setVisible(true);
    m_installStatusLbl->setVisible(true);
    m_installStatusLbl->setText(QString("Downloading %1...").arg(prev.selectedFile.fileName));

    if (!m_state->contentInstallService().startInstall(prev, replaceExisting, m_state->isOfflineMode(), {}, &err)) {
        m_installingHere = false;
        m_cancelInstallBtn->setVisible(false);
        m_installProg->setVisible(false);
        m_installStatusLbl->setText(QString("Install blocked: %1").arg(err));
        updateSelectedVersionDetails();
        QMessageBox::warning(this, "Cannot Install", err);
    }
}

void ContentDetailDialog::onInstallProgress(const QString& fileName, const DownloadBatchProgress& prog) {
    if (!m_installingHere) return;
    const int pct = prog.totalBytes > 0
                        ? qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99)
                        : 0;
    m_installProg->setValue(pct);
    m_installStatusLbl->setText(QString("Downloading %1 (%2%)...").arg(fileName).arg(pct));
}

void ContentDetailDialog::onInstallFinished(const ContentInstallResult& result) {
    if (!m_installingHere) return;
    m_installingHere = false;
    m_cancelInstallBtn->setVisible(false);

    if (result.ok) {
        m_installProg->setValue(100);
        m_installStatusLbl->setText(QString::fromUtf8("✓ Installed %1 into profile.").arg(result.fileName));
        if (m_state) {
            emit m_state->toastRequested("Content Installed",
                                         QString("Installed %1 into destination profile.").arg(result.fileName));
        }
    } else if (result.cancelled) {
        m_installProg->setVisible(false);
        m_installStatusLbl->setText("Download cancelled.");
    } else {
        m_installProg->setVisible(false);
        m_installStatusLbl->setText(QString("Install failed: %1").arg(result.errorMessage));
        QMessageBox::warning(this, "Installation Failed", result.errorMessage);
    }
    updateSelectedVersionDetails();
}

} // namespace hiko
