#include "ModpackInstallDialog.h"
#include "../core/ContentMetadataParser.h"
#include "../widgets/IconFactory.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QUrl>
#include <QVBoxLayout>

namespace hiko {

ModpackInstallDialog::ModpackInstallDialog(const RemoteProjectSummary& project,
                                           AppState* state,
                                           const QString& preselectedVersionId,
                                           QWidget* parent)
    : QDialog(parent),
      m_state(state),
      m_isLocalImport(false),
      m_project(project),
      m_preselectedVersionId(preselectedVersionId) {
    setWindowTitle(QString("Install Modpack — %1").arg(project.name));
    resize(840, 620);
    buildUi();

    m_titleLbl->setText(QString("<b>%1</b>").arg(project.name.toHtmlEscaped()));
    m_subtitleLbl->setText(QString("%1 Modpack • %2")
                               .arg(providerDisplayName(project.providerId),
                                    project.authors.isEmpty() ? QString("Community") : project.authors.join(", ")));
    m_profileNameEdit->setText(project.name);

    if (m_state) {
        auto& mgr = m_state->contentBrowserManager();
        connect(&mgr, &ContentBrowserManager::versionsFinished,
                this, &ModpackInstallDialog::onRemoteVersionsFinished);
        connect(&m_state->modpackService(), &ModpackService::archiveDownloadProgress, this,
                [this](const QString& label, const DownloadBatchProgress& prog) {
                    m_statusLbl->setText(label);
                    m_progress->setVisible(true);
                    if (prog.totalBytes > 0) {
                        m_progress->setRange(0, 100);
                        m_progress->setValue(qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99));
                    } else {
                        m_progress->setRange(0, 0);
                    }
                });
        connect(&m_state->modpackService(), &ModpackService::archiveDownloadedAndInspected,
                this, &ModpackInstallDialog::onArchiveDownloadedAndInspected);
        connect(&m_state->modpackService(), &ModpackService::curseForgeResolutionFinished,
                this, &ModpackInstallDialog::onCurseForgeResolved);
        connect(&m_state->modpackService(), &ModpackService::modpackInstallProgress,
                this, &ModpackInstallDialog::onInstallProgress);
        connect(&m_state->modpackService(), &ModpackService::modpackInstallFinished,
                this, &ModpackInstallDialog::onInstallFinished);

        // Fetch cached icon if available
        if (!project.iconUrl.isEmpty()) {
            const QString cached = m_state->remoteMediaCache().cachedPathForUrl(project.iconUrl);
            if (!cached.isEmpty()) {
                QPixmap pm(cached);
                if (!pm.isNull()) m_iconLbl->setPixmap(pm.scaled(48, 48, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        }

        m_statusLbl->setText("Fetching available modpack releases...");
        m_progress->setVisible(true);
        m_progress->setRange(0, 0);
        mgr.fetchVersions(project.providerId, project.projectId, QString(), QString(), false);
    }
}

ModpackInstallDialog::ModpackInstallDialog(const QString& localArchivePath,
                                           AppState* state,
                                           QWidget* parent)
    : QDialog(parent),
      m_state(state),
      m_isLocalImport(true),
      m_localArchivePath(localArchivePath) {
    setWindowTitle("Import Modpack / Profile Archive");
    resize(840, 620);
    buildUi();
    m_releaseRow->setVisible(false);

    if (m_state) {
        connect(&m_state->modpackService(), &ModpackService::curseForgeResolutionFinished,
                this, &ModpackInstallDialog::onCurseForgeResolved);
        connect(&m_state->modpackService(), &ModpackService::modpackInstallProgress,
                this, &ModpackInstallDialog::onInstallProgress);
        connect(&m_state->modpackService(), &ModpackService::modpackInstallFinished,
                this, &ModpackInstallDialog::onInstallFinished);
    }

    m_manifest = ModpackManifestParser::inspectArchive(localArchivePath);
    if (!m_manifest.valid) {
        m_titleLbl->setText(QString("<b>%1</b>").arg(QFileInfo(localArchivePath).fileName().toHtmlEscaped()));
        m_subtitleLbl->setText(modpackFormatDisplayName(m_manifest.format));
        m_bannerLbl->setText(QString::fromUtf8("✕ ") + m_manifest.errorMessage);
        m_bannerLbl->setStyleSheet("color: #ef4444; font-weight: 600;");
        m_bannerLbl->setVisible(true);
        m_statusLbl->setText("Unsupported or invalid archive.");
        m_installBtn->setEnabled(false);
        return;
    }

    m_manifestReady = true;
    m_profileNameEdit->setText(m_manifest.name);
    renderManifestPreview();

    if (m_manifest.format == ModpackFormat::CurseForgeZip && m_state) {
        m_statusLbl->setText("Resolving CurseForge manifest file metadata...");
        QString err;
        m_state->modpackService().resolveCurseForgeManifest(m_manifest, m_state->isOfflineMode(), &err);
    }
}

ModpackInstallDialog::~ModpackInstallDialog() {
    if (m_state) {
        m_state->modpackService().cancelArchiveDownload();
        if (m_installing) {
            m_state->modpackService().cancelActiveInstall();
        } else if (!m_isLocalImport && !m_manifest.archivePath.isEmpty()) {
            // Remove temporary downloaded Browse preview archive when dialog closes without installing (§13)
            m_state->modpackService().cleanupDownloadedArchiveStaging(m_manifest.archivePath);
        }
    }
}

void ModpackInstallDialog::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    // Header
    auto* hdr = new QHBoxLayout();
    hdr->setSpacing(12);
    m_iconLbl = new QLabel(this);
    m_iconLbl->setFixedSize(48, 48);
    m_iconLbl->setPixmap(IconFactory::appLogoPixmap(48));
    hdr->addWidget(m_iconLbl);

    auto* hdrTxt = new QVBoxLayout();
    hdrTxt->setSpacing(2);
    m_titleLbl = new QLabel("<b>Modpack</b>", this);
    m_titleLbl->setStyleSheet("font-size: 15px;");
    m_subtitleLbl = new QLabel(this);
    m_subtitleLbl->setObjectName("MutedText");
    hdrTxt->addWidget(m_titleLbl);
    hdrTxt->addWidget(m_subtitleLbl);
    hdr->addLayout(hdrTxt, 1);
    root->addLayout(hdr);

    // Release selector (online Browse mode)
    m_releaseRow = new QWidget(this);
    auto* rLay = new QHBoxLayout(m_releaseRow);
    rLay->setContentsMargins(0, 0, 0, 0);
    rLay->addWidget(new QLabel("Modpack Release:", m_releaseRow));
    m_releaseCombo = new QComboBox(m_releaseRow);
    rLay->addWidget(m_releaseCombo, 1);
    root->addWidget(m_releaseRow);
    connect(m_releaseCombo, &QComboBox::currentIndexChanged, this, &ModpackInstallDialog::onReleaseComboChanged);

    // Profile destination & requirements card
    auto* metaCard = new QFrame(this);
    metaCard->setObjectName("Card");
    auto* fl = new QFormLayout(metaCard);
    fl->setContentsMargins(12, 10, 12, 10);
    fl->setSpacing(6);

    m_profileNameEdit = new QLineEdit(metaCard);
    m_profileNameEdit->setPlaceholderText("New independent profile name...");
    fl->addRow("New Profile Name:", m_profileNameEdit);

    m_reqsLbl = new QLabel("Inspecting manifest requirements...", metaCard);
    m_reqsLbl->setWordWrap(true);
    fl->addRow("Requirements:", m_reqsLbl);

    m_sizeLbl = new QLabel("—", metaCard);
    m_sizeLbl->setObjectName("MutedText");
    fl->addRow("Estimated Download:", m_sizeLbl);
    root->addWidget(metaCard);

    m_bannerLbl = new QLabel(this);
    m_bannerLbl->setWordWrap(true);
    m_bannerLbl->setVisible(false);
    root->addWidget(m_bannerLbl);

    // Grouped manifest content tree
    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(4);
    m_tree->setHeaderLabels({"Content / File", "Destination / Role", "Size", "Status / Notes"});
    m_tree->setRootIsDecorated(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(0, 230);
    m_tree->setColumnWidth(1, 210);
    m_tree->setColumnWidth(2, 82);
    root->addWidget(m_tree, 1);
    connect(m_tree, &QTreeWidget::itemChanged, this, &ModpackInstallDialog::onTreeItemChanged);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* cur, QTreeWidgetItem*) {
        const QString url = cur ? cur->data(0, Qt::UserRole + 2).toString() : QString();
        const bool isRestricted = cur ? cur->data(0, Qt::UserRole + 3).toBool() : false;
        m_openOfficialBtn->setVisible(!url.isEmpty());
        m_locateManualBtn->setVisible(isRestricted);
    });

    m_selectHomeChk = new QCheckBox("Select this new modpack profile on Home after installation", this);
    m_selectHomeChk->setChecked(false); // Preserve existing Home selection by default (§10)
    root->addWidget(m_selectHomeChk);

    m_progress = new QProgressBar(this);
    m_progress->setVisible(false);
    root->addWidget(m_progress);

    m_statusLbl = new QLabel(this);
    m_statusLbl->setObjectName("MutedText");
    m_statusLbl->setWordWrap(true);
    root->addWidget(m_statusLbl);

    auto* btns = new QHBoxLayout();
    m_openOfficialBtn = new QPushButton("Open Official Page", this);
    m_openOfficialBtn->setVisible(false);
    m_locateManualBtn = new QPushButton("Locate Downloaded File...", this);
    m_locateManualBtn->setVisible(false);
    m_installBtn = new QPushButton("Install Modpack", this);
    m_installBtn->setObjectName("PrimaryBtn");
    m_installBtn->setEnabled(false);
    m_cancelBtn = new QPushButton("Cancel", this);
    btns->addWidget(m_openOfficialBtn);
    btns->addWidget(m_locateManualBtn);
    btns->addStretch();
    btns->addWidget(m_installBtn);
    btns->addWidget(m_cancelBtn);
    root->addLayout(btns);

    connect(m_openOfficialBtn, &QPushButton::clicked, this, &ModpackInstallDialog::onOpenOfficialPageClicked);
    connect(m_locateManualBtn, &QPushButton::clicked, this, &ModpackInstallDialog::onLocateManualFileClicked);
    connect(m_installBtn, &QPushButton::clicked, this, &ModpackInstallDialog::onInstallClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_installing && m_state) {
            m_state->modpackService().cancelActiveInstall();
        } else {
            reject();
        }
    });
}

void ModpackInstallDialog::onRemoteVersionsFinished(ProviderId pid,
                                                    const QString& projectId,
                                                    const QVector<RemoteVersionInfo>& versions,
                                                    bool, bool,
                                                    const QString& errorMessage) {
    if (pid != m_project.providerId || projectId != m_project.projectId) return;

    m_remoteVersions = versions;
    m_releaseCombo->blockSignals(true);
    m_releaseCombo->clear();

    if (versions.isEmpty()) {
        m_releaseCombo->blockSignals(false);
        m_progress->setVisible(false);
        m_bannerLbl->setText(errorMessage.isEmpty() ? "No downloadable modpack releases found." : errorMessage);
        m_bannerLbl->setStyleSheet("color: #ef4444; font-weight: 600;");
        m_bannerLbl->setVisible(true);
        return;
    }

    int selIdx = 0;
    for (int i = 0; i < versions.size(); ++i) {
        const auto& v = versions[i];
        const QString mcTxt = v.mcVersions.isEmpty() ? "?" : v.mcVersions.first();
        const QString ldTxt = v.loaders.isEmpty() ? "" : (" · " + v.loaders.join("/"));
        m_releaseCombo->addItem(
            QString("%1 [%2] · MC %3%4").arg(v.versionNumber.isEmpty() ? v.name : v.versionNumber,
                                             remoteReleaseChannelName(v.channel), mcTxt, ldTxt),
            v.versionId);
        if (!m_preselectedVersionId.isEmpty() && v.versionId == m_preselectedVersionId) {
            selIdx = i;
        }
    }
    m_releaseCombo->setCurrentIndex(selIdx);
    m_releaseCombo->blockSignals(false);
    onReleaseComboChanged(selIdx);
}

void ModpackInstallDialog::onReleaseComboChanged(int idx) {
    if (idx < 0 || idx >= m_remoteVersions.size() || !m_state) return;
    m_manifestReady = false;
    m_installBtn->setEnabled(false);
    m_bannerLbl->setVisible(false);
    m_tree->clear();
    m_statusLbl->setText("Downloading modpack manifest archive for inspection...");
    m_progress->setVisible(true);
    m_progress->setRange(0, 0);

    QString err;
    if (!m_state->modpackService().downloadAndInspectModpackArchive(
            m_project, m_remoteVersions[idx], m_state->isOfflineMode(), &err)) {
        m_progress->setVisible(false);
        m_bannerLbl->setText(QString::fromUtf8("✕ ") + err);
        m_bannerLbl->setStyleSheet("color: #ef4444; font-weight: 600;");
        m_bannerLbl->setVisible(true);
        m_statusLbl->setText("Unable to retrieve modpack manifest.");
    }
}

void ModpackInstallDialog::onArchiveDownloadedAndInspected(const ModpackManifest& manifest, const QString& errorMessage) {
    m_progress->setVisible(false);
    if (!errorMessage.isEmpty() || !manifest.valid) {
        m_manifestReady = false;
        m_bannerLbl->setText(QString::fromUtf8("✕ ") + (errorMessage.isEmpty() ? manifest.errorMessage : errorMessage));
        m_bannerLbl->setStyleSheet("color: #ef4444; font-weight: 600;");
        m_bannerLbl->setVisible(true);
        m_statusLbl->setText("Modpack manifest validation failed.");
        return;
    }

    m_manifest = manifest;
    m_manifestReady = true;
    if (m_profileNameEdit->text().trimmed().isEmpty() || m_profileNameEdit->text().trimmed() == m_project.name) {
        m_profileNameEdit->setText(manifest.name);
    }
    renderManifestPreview();

    if (m_manifest.format == ModpackFormat::CurseForgeZip && m_state) {
        m_statusLbl->setText("Resolving CurseForge manifest file metadata...");
        QString err;
        m_state->modpackService().resolveCurseForgeManifest(m_manifest, m_state->isOfflineMode(), &err);
    }
}

void ModpackInstallDialog::onCurseForgeResolved(const ModpackManifest& manifest, bool ok, const QString& errorMessage) {
    m_manifest = manifest;
    renderManifestPreview();
    if (!ok && !errorMessage.isEmpty()) {
        m_bannerLbl->setText(QString::fromUtf8("⚠ ") + errorMessage);
        m_bannerLbl->setStyleSheet("color: #f59e0b; font-weight: 600;");
        m_bannerLbl->setVisible(true);
        m_statusLbl->setText("CurseForge API resolution blocked.");
    } else {
        m_statusLbl->setText("CurseForge manifest resolved.");
    }
}

void ModpackInstallDialog::renderManifestPreview() {
    m_rebuildingTree = true;
    m_tree->clear();

    m_titleLbl->setText(QString("<b>%1</b> %2")
                            .arg(m_manifest.name.toHtmlEscaped(),
                                 m_manifest.version.isEmpty() ? QString() : ("v" + m_manifest.version.toHtmlEscaped())));
    m_subtitleLbl->setText(QString("%1%2")
                               .arg(modpackFormatDisplayName(m_manifest.format),
                                    m_manifest.author.isEmpty() ? QString() : (" • by " + m_manifest.author)));

    const QString ldFull = (m_manifest.loader == LoaderType::Vanilla)
                               ? "Vanilla"
                               : QString("%1 %2").arg(loaderName(m_manifest.loader), m_manifest.loaderVersion);
    m_reqsLbl->setText(QString("Minecraft <b>%1</b> • Loader: <b>%2</b> • Recommended Java: <b>Java %3</b> • "
                               "Creates a brand-new independent profile (Minecraft runtime verified on Play)")
                           .arg(m_manifest.mcVersion, ldFull).arg(m_manifest.recommendedJavaMajor));

    auto makeGroup = [&](const QString& title) -> QTreeWidgetItem* {
        auto* g = new QTreeWidgetItem(m_tree);
        g->setText(0, title);
        g->setFirstColumnSpanned(true);
        QFont f = g->font(0);
        f.setBold(true);
        g->setFont(0, f);
        g->setExpanded(true);
        return g;
    };

    QVector<ModpackFileEntry> reqFiles, optFiles, restrictedFiles;
    for (const auto& f : m_manifest.files) {
        if (f.isExcludedForClient()) continue;
        const bool hasManual = m_manualFilesByRelPath.contains(f.relativePath);
        if (!f.embeddedInArchive && (!f.allowsDirectDownload || f.needsMetadataResolution) && !hasManual) {
            restrictedFiles.push_back(f);
        } else if (f.isOptionalForClient()) {
            optFiles.push_back(f);
        } else {
            reqFiles.push_back(f);
        }
    }

    if (!restrictedFiles.isEmpty()) {
        auto* g = makeGroup(QString("Unavailable / Restricted Files (%1 — action required)").arg(restrictedFiles.size()));
        for (const auto& f : restrictedFiles) {
            auto* it = new QTreeWidgetItem(g);
            it->setText(0, f.displayName);
            it->setText(1, f.relativePath);
            it->setText(2, f.fileSizeBytes > 0 ? ContentMetadataParser::formatByteSize(f.fileSizeBytes) : "Unknown");
            it->setText(3, f.needsMetadataResolution ? "Needs CurseForge API key" : f.restrictionReason);
            it->setForeground(3, QColor("#f59e0b"));
            it->setData(0, Qt::UserRole, f.relativePath);
            it->setData(0, Qt::UserRole + 2, f.officialPageUrl);
            it->setData(0, Qt::UserRole + 3, true);
        }
    }

    if (!reqFiles.isEmpty()) {
        auto* g = makeGroup(QString("Required Content (%1)").arg(reqFiles.size()));
        for (const auto& f : reqFiles) {
            auto* it = new QTreeWidgetItem(g);
            it->setText(0, f.displayName);
            it->setText(1, f.relativePath);
            it->setText(2, f.fileSizeBytes > 0 ? ContentMetadataParser::formatByteSize(f.fileSizeBytes) : "Unknown");
            const bool manual = m_manualFilesByRelPath.contains(f.relativePath);
            it->setText(3, manual ? "Manually supplied local file (validated)"
                                  : (f.embeddedInArchive ? "Embedded in archive" : "Exact manifest release"));
            if (manual) it->setForeground(3, QColor("#22c55e"));
        }
    }

    if (!optFiles.isEmpty()) {
        auto* g = makeGroup(QString("Optional Content (%1 — check to include)").arg(optFiles.size()));
        for (const auto& f : optFiles) {
            auto* it = new QTreeWidgetItem(g);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(0, m_selectedOptionalPaths.contains(f.relativePath) ? Qt::Checked : Qt::Unchecked);
            it->setText(0, f.displayName);
            it->setText(1, f.relativePath);
            it->setText(2, f.fileSizeBytes > 0 ? ContentMetadataParser::formatByteSize(f.fileSizeBytes) : "Unknown");
            it->setText(3, "Optional client file");
            it->setData(0, Qt::UserRole, f.relativePath);
            it->setData(0, Qt::UserRole + 1, "optional");
        }
    }

    if (!m_manifest.overrides.isEmpty()) {
        auto* g = makeGroup(QString("Configuration & Pack Overrides (%1 files)").arg(m_manifest.overrides.size()));
        g->setExpanded(m_manifest.overrides.size() <= 12);
        for (const auto& ov : m_manifest.overrides) {
            auto* it = new QTreeWidgetItem(g);
            it->setText(0, QFileInfo(ov.targetRelativePath).fileName());
            it->setText(1, ov.targetRelativePath);
            it->setText(2, ContentMetadataParser::formatByteSize(ov.uncompressedBytes));
            it->setText(3, ov.isClientSpecific ? "client-overrides/ (applied last)" : "overrides/");
        }
    }

    if (m_manifest.excludedServerOnlyFileCount > 0 || m_manifest.excludedServerOverrideCount > 0 || !m_manifest.warnings.isEmpty()) {
        auto* g = makeGroup("Notes & Excluded Server-Only Items");
        if (m_manifest.excludedServerOnlyFileCount > 0) {
            auto* it = new QTreeWidgetItem(g);
            it->setText(0, QString("%1 server-only file(s) excluded from client install").arg(m_manifest.excludedServerOnlyFileCount));
            it->setFirstColumnSpanned(true);
            it->setForeground(0, QColor("#9ca3af"));
        }
        if (m_manifest.excludedServerOverrideCount > 0) {
            auto* it = new QTreeWidgetItem(g);
            it->setText(0, QString("%1 server-overrides/ file(s) excluded from client install").arg(m_manifest.excludedServerOverrideCount));
            it->setFirstColumnSpanned(true);
            it->setForeground(0, QColor("#9ca3af"));
        }
        for (const QString& w : m_manifest.warnings) {
            auto* it = new QTreeWidgetItem(g);
            it->setText(0, w);
            it->setFirstColumnSpanned(true);
            it->setForeground(0, QColor("#f59e0b"));
        }
    }

    m_rebuildingTree = false;
    updateSizeAndInstallState();
}

void ModpackInstallDialog::updateSizeAndInstallState() {
    if (!m_manifestReady || !m_manifest.valid) {
        m_installBtn->setEnabled(false);
        return;
    }

    const qint64 dlBytes = m_manifest.knownDownloadBytes(m_selectedOptionalPaths);
    const qint64 ovBytes = m_manifest.totalOverrideBytes();
    const bool unknownSizes = m_manifest.hasUnknownFileSizes();

    QString szTxt;
    if (dlBytes == 0 && !unknownSizes) {
        szTxt = QString("0 B remote (%1 embedded/overrides)").arg(ContentMetadataParser::formatByteSize(ovBytes));
    } else if (unknownSizes) {
        szTxt = dlBytes > 0
                    ? QString("%1 + unknown file sizes (%2 overrides)")
                          .arg(ContentMetadataParser::formatByteSize(dlBytes), ContentMetadataParser::formatByteSize(ovBytes))
                    : QString("Unknown remote size (%1 overrides)").arg(ContentMetadataParser::formatByteSize(ovBytes));
    } else {
        szTxt = QString("%1 remote + %2 overrides")
                    .arg(ContentMetadataParser::formatByteSize(dlBytes), ContentMetadataParser::formatByteSize(ovBytes));
    }
    m_sizeLbl->setText(szTxt);

    int blockers = 0;
    for (const auto& f : m_manifest.files) {
        if (f.isExcludedForClient()) continue;
        if (f.isOptionalForClient() && !m_selectedOptionalPaths.contains(f.relativePath)) continue;
        if (!f.embeddedInArchive && (!f.allowsDirectDownload || f.needsMetadataResolution)
            && !m_manualFilesByRelPath.contains(f.relativePath)) {
            ++blockers;
        }
    }

    if (blockers > 0) {
        m_bannerLbl->setText(QString::fromUtf8("⚠ %1 required file(s) cannot be downloaded automatically. "
                                               "Download them from their official pages and click 'Locate Downloaded File...', or configure a CurseForge API key.")
                                 .arg(blockers));
        m_bannerLbl->setStyleSheet("color: #f59e0b; font-weight: 600;");
        m_bannerLbl->setVisible(true);
        m_installBtn->setEnabled(false);
    } else {
        m_bannerLbl->setVisible(false);
        m_statusLbl->setText(QString::fromUtf8("✓ Ready to create independent profile with %1 required + %2 optional file(s) and %3 override(s).")
                                 .arg(m_manifest.requiredFileCount())
                                 .arg(m_selectedOptionalPaths.size())
                                 .arg(m_manifest.overrides.size()));
        m_installBtn->setEnabled(!m_installing);
    }
}

void ModpackInstallDialog::onTreeItemChanged(QTreeWidgetItem* item, int column) {
    if (m_rebuildingTree || !item || column != 0) return;
    if (item->data(0, Qt::UserRole + 1).toString() != "optional") return;
    const QString rel = item->data(0, Qt::UserRole).toString();
    if (item->checkState(0) == Qt::Checked) m_selectedOptionalPaths.insert(rel);
    else m_selectedOptionalPaths.remove(rel);
    updateSizeAndInstallState();
}

void ModpackInstallDialog::onOpenOfficialPageClicked() {
    auto* cur = m_tree->currentItem();
    if (!cur) return;
    const QUrl u(cur->data(0, Qt::UserRole + 2).toString());
    if (u.isValid() && u.scheme().compare("https", Qt::CaseInsensitive) == 0) {
        QDesktopServices::openUrl(u);
    }
}

void ModpackInstallDialog::onLocateManualFileClicked() {
    auto* cur = m_tree->currentItem();
    if (!cur) return;
    const QString rel = cur->data(0, Qt::UserRole).toString();
    const QString chosen = QFileDialog::getOpenFileName(
        this, "Locate Downloaded Modpack File", QString(), "Minecraft Archives (*.jar *.zip);;All Files (*)");
    if (chosen.isEmpty()) return;

    // Validate hash/size against manifest metadata when available (§12)
    for (const auto& f : m_manifest.files) {
        if (f.relativePath == rel) {
            if (!f.sha1.isEmpty() || !f.sha512.isEmpty()) {
                if (!DownloadManager::isFileValidOnDisk(chosen, f.sha1, f.fileSizeBytes, f.sha512)) {
                    QMessageBox::warning(this, "File Verification Failed",
                                         "The selected file does not match the expected checksum/size from the modpack manifest.");
                    return;
                }
            }
            break;
        }
    }

    m_manualFilesByRelPath.insert(rel, chosen);
    renderManifestPreview();
}

void ModpackInstallDialog::onInstallClicked() {
    if (!m_state || !m_manifestReady || m_installing) return;
    const QString profName = m_profileNameEdit->text().trimmed();
    if (profName.isEmpty()) {
        QMessageBox::warning(this, "Profile Name Required", "Please enter a name for the new modpack profile.");
        return;
    }

    ModpackInstallOptions opts;
    opts.profileName = profName;
    opts.selectedOptionalRelativePaths = m_selectedOptionalPaths;
    opts.manualFileOverridesByRelPath = m_manualFilesByRelPath;
    opts.selectNewProfileOnHome = m_selectHomeChk->isChecked();
    if (!m_project.iconUrl.isEmpty()) {
        opts.customIconLocalPath = m_state->remoteMediaCache().cachedPathForUrl(m_project.iconUrl);
    }

    m_installing = true;
    m_installBtn->setEnabled(false);
    m_profileNameEdit->setEnabled(false);
    m_releaseCombo->setEnabled(false);
    m_progress->setVisible(true);
    m_progress->setRange(0, 100);
    m_progress->setValue(5);
    m_statusLbl->setText("Preparing staged modpack profile...");

    QString immErr;
    if (!m_state->modpackService().startModpackInstall(m_manifest, opts, m_state->isOfflineMode(), &immErr)) {
        m_installing = false;
        m_installBtn->setEnabled(true);
        m_profileNameEdit->setEnabled(true);
        m_releaseCombo->setEnabled(true);
        m_progress->setVisible(false);
        QMessageBox::warning(this, "Modpack Installation Blocked", immErr);
    }
}

void ModpackInstallDialog::onInstallProgress(const QString& statusText, int percent, const DownloadBatchProgress&) {
    if (!m_installing) return;
    m_statusLbl->setText(statusText);
    m_progress->setRange(0, 100);
    m_progress->setValue(percent);
}

void ModpackInstallDialog::onInstallFinished(const ModpackInstallResult& result) {
    if (!m_installing) return;
    m_installing = false;
    m_progress->setVisible(false);

    if (result.ok) {
        m_createdProfileId = result.createdProfileId;
        if (m_selectHomeChk->isChecked() && m_state && !m_createdProfileId.isEmpty()) {
            m_state->setSelectedTarget(m_createdProfileId);
        }
        emit m_state->toastRequested(
            "Modpack Installed",
            QString("Created independent profile '%1' (%2 files, %3 overrides). Press Play on Home to launch.")
                .arg(result.profileName).arg(result.downloadedFilesCount).arg(result.extractedOverridesCount));
        accept();
        return;
    }

    m_installBtn->setEnabled(true);
    m_profileNameEdit->setEnabled(true);
    m_releaseCombo->setEnabled(true);
    if (result.cancelled) {
        m_statusLbl->setText("Installation cancelled — staged files removed.");
        reject();
        return;
    }

    m_bannerLbl->setText(QString::fromUtf8("✕ Installation failed (rolled back safely): ") + result.errorMessage);
    m_bannerLbl->setStyleSheet("color: #ef4444; font-weight: 600;");
    m_bannerLbl->setVisible(true);
    m_statusLbl->setText("Existing profiles untouched.");
}

} // namespace hiko
