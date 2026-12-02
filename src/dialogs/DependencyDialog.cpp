#include "DependencyDialog.h"
#include "ContentDetailDialog.h"

#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QUrl>
#include <QVBoxLayout>

namespace hiko {

DependencyDialog::DependencyDialog(const RemoteProjectSummary& project,
                                   AppState* state,
                                   const QString& targetProfileId,
                                   QWidget* parent)
    : QDialog(parent),
      m_project(project),
      m_state(state),
      m_targetProfileId(targetProfileId) {
    setWindowTitle(QString("Install %1").arg(project.name));
    resize(560, 440);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    const auto* prof = m_state ? m_state->findTarget(m_targetProfileId) : nullptr;
    auto* hdr = new QLabel(
        QString("<b>%1</b> (%2 · %3)<br>Destination: <b>%4</b>")
            .arg(project.name.toHtmlEscaped(),
                 providerDisplayName(project.providerId),
                 contentTypeName(project.contentType),
                 prof ? QString("%1 (%2 · %3)").arg(prof->name, prof->mcVersion, loaderName(prof->loader)).toHtmlEscaped()
                      : QString("None")),
        this);
    hdr->setWordWrap(true);
    root->addWidget(hdr);

    auto* verRow = new QHBoxLayout();
    verRow->addWidget(new QLabel("Release:", this));
    m_versionCombo = new QComboBox(this);
    m_versionCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    verRow->addWidget(m_versionCombo, 1);
    root->addLayout(verRow);

    m_worldRow = new QWidget(this);
    auto* wl = new QHBoxLayout(m_worldRow);
    wl->setContentsMargins(0, 0, 0, 0);
    wl->addWidget(new QLabel("World:", m_worldRow));
    m_worldCombo = new QComboBox(m_worldRow);
    wl->addWidget(m_worldCombo, 1);
    m_worldRow->setVisible(project.contentType == ContentType::DataPack);
    if (m_state && project.contentType == ContentType::DataPack) {
        const auto snap = m_state->installedContentService().snapshot(m_targetProfileId);
        for (const auto& w : snap.worlds) {
            m_worldCombo->addItem(QString("%1 (%2)").arg(w.displayName, w.folderName), w.folderName);
        }
        if (m_worldCombo->count() == 0) {
            m_worldCombo->addItem("No worlds found in this profile", QString());
        }
    }
    root->addWidget(m_worldRow);

    m_summaryLabel = new QLabel("Fetching compatible releases...", this);
    m_summaryLabel->setWordWrap(true);
    root->addWidget(m_summaryLabel);

    auto* depHdr = new QLabel("Declared Dependencies (Milestone 3.0 reports dependencies honestly; automatic solver arrives in Milestone 3.1):", this);
    depHdr->setObjectName("MutedLabel");
    depHdr->setWordWrap(true);
    root->addWidget(depHdr);

    m_depList = new QListWidget(this);
    m_depList->setMinimumHeight(110);
    root->addWidget(m_depList, 1);

    m_replaceCheck = new QCheckBox("Replace existing file with the same name", this);
    m_replaceCheck->setVisible(false);
    root->addWidget(m_replaceCheck);

    m_overrideCompatCheck = new QCheckBox("Install anyway despite Minecraft version / loader mismatch", this);
    m_overrideCompatCheck->setVisible(false);
    root->addWidget(m_overrideCompatCheck);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setVisible(false);
    root->addWidget(m_progress);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName("MutedLabel");
    m_statusLabel->setVisible(false);
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    auto* foot = new QHBoxLayout();
    auto* detailsBtn = new QPushButton("Full Details...", this);
    foot->addWidget(detailsBtn);
    foot->addStretch();

    m_officialBtn = new QPushButton("Open Official Page", this);
    m_officialBtn->setVisible(false);
    m_installBtn = new QPushButton("Download && Install", this);
    m_installBtn->setObjectName("PrimaryBtn");
    m_installBtn->setEnabled(false);
    m_cancelBtn = new QPushButton("Cancel", this);

    foot->addWidget(m_officialBtn);
    foot->addWidget(m_installBtn);
    foot->addWidget(m_cancelBtn);
    root->addLayout(foot);

    connect(m_versionCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &DependencyDialog::onVersionChanged);
    connect(m_worldCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() { refreshPreview(); });
    connect(m_replaceCheck, &QCheckBox::toggled, this, [this]() { refreshPreview(); });
    connect(m_overrideCompatCheck, &QCheckBox::toggled, this, [this]() { refreshPreview(); });
    connect(m_installBtn, &QPushButton::clicked, this, &DependencyDialog::onInstallClicked);
    connect(m_officialBtn, &QPushButton::clicked, this, [this]() {
        const int idx = m_versionCombo->currentIndex();
        QString url = (idx >= 0 && idx < m_versions.size() && !m_versions[idx].officialPageUrl.isEmpty())
                          ? m_versions[idx].officialPageUrl
                          : m_project.websiteUrl;
        const QUrl u(url.trimmed());
        if (u.isValid() && u.scheme().toLower() == "https") QDesktopServices::openUrl(u);
    });
    connect(detailsBtn, &QPushButton::clicked, this, [this]() {
        ContentDetailDialog dlg(m_project, m_state, m_targetProfileId, this);
        dlg.exec();
    });
    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_installing && m_state) {
            m_state->contentInstallService().cancelInstall();
        } else {
            reject();
        }
    });

    if (m_state) {
        auto& mgr = m_state->contentBrowserManager();
        connect(&mgr, &ContentBrowserManager::versionsFinished, this, &DependencyDialog::onVersionsFinished);
        connect(&mgr.installService(), &ContentInstallService::installProgress, this, &DependencyDialog::onInstallProgress);
        connect(&mgr.installService(), &ContentInstallService::installFinished, this, &DependencyDialog::onInstallFinished);
        mgr.fetchVersions(m_project.providerId, m_project.projectId);
    }
}

void DependencyDialog::onVersionsFinished(ProviderId pid,
                                          const QString& projectId,
                                          const QVector<RemoteVersionInfo>& versions,
                                          bool /*fromCache*/,
                                          bool /*cacheExpired*/,
                                          const QString& errorMessage) {
    if (pid != m_project.providerId || projectId.compare(m_project.projectId, Qt::CaseInsensitive) != 0) return;

    m_versions = versions;
    m_versionCombo->blockSignals(true);
    m_versionCombo->clear();

    if (!errorMessage.isEmpty()) {
        m_summaryLabel->setText(QString("Failed to load releases: %1").arg(errorMessage));
        m_versionCombo->blockSignals(false);
        return;
    }
    if (m_versions.isEmpty()) {
        m_summaryLabel->setText("No downloadable releases were found for this project.");
        m_versionCombo->blockSignals(false);
        return;
    }

    for (const auto& v : m_versions) {
        QString label = QString("%1 [%2]").arg(v.versionNumber.isEmpty() ? v.name : v.versionNumber,
                                               remoteReleaseChannelName(v.channel));
        if (!v.mcVersions.isEmpty()) label += " · MC " + v.mcVersions.mid(0, 3).join(", ");
        if (!v.loaders.isEmpty()) label += " · " + v.loaders.join("/");
        if (!v.allowsDirectDownload) label += " · External Only";
        m_versionCombo->addItem(label);
    }

    const GameProfile* prof = m_state ? m_state->findTarget(m_targetProfileId) : nullptr;
    const int bestIdx = ContentBrowserManager::selectBestVersionIndex(m_versions, prof, m_project.contentType);
    m_versionCombo->setCurrentIndex(qBound(0, bestIdx, m_versions.size() - 1));
    m_versionCombo->blockSignals(false);
    refreshPreview();
}

void DependencyDialog::onVersionChanged(int /*idx*/) {
    refreshPreview();
}

void DependencyDialog::refreshPreview() {
    const int idx = m_versionCombo->currentIndex();
    if (idx < 0 || idx >= m_versions.size() || !m_state) {
        m_installBtn->setEnabled(false);
        return;
    }

    const auto& v = m_versions[idx];
    const QString worldFolder = (m_project.contentType == ContentType::DataPack)
                                    ? m_worldCombo->currentData().toString()
                                    : QString();
    const auto prev = m_state->contentInstallService().buildInstallPreview(m_targetProfileId, m_project, v, worldFolder);

    if (prev.warnings.isEmpty()) {
        m_summaryLabel->setText(QString::fromUtf8("✓ Ready to install '%1' into %2.")
                                    .arg(prev.selectedFile.fileName, prev.targetDirectory));
        m_summaryLabel->setStyleSheet("color: #22c55e; font-weight: 500;");
    } else {
        m_summaryLabel->setText(QString::fromUtf8("⚠ ") + prev.warnings.join("\n⚠ "));
        m_summaryLabel->setStyleSheet("color: #f59e0b; font-weight: 500;");
    }

    m_replaceCheck->setVisible(prev.filenameCollision);
    const bool needsCompatOverride = (!prev.matchesProfileMcVersion || !prev.matchesProfileLoader) && !prev.compatibilityUnknown;
    m_overrideCompatCheck->setVisible(needsCompatOverride);
    m_officialBtn->setVisible(!prev.directDownloadAllowed);

    m_depList->clear();
    if (prev.dependencyChecks.isEmpty()) {
        m_depList->addItem("No declared dependencies.");
    } else {
        for (const auto& dc : prev.dependencyChecks) {
            QString tag;
            switch (dc.state) {
                case DependencyCheckState::Satisfied:           tag = "[Satisfied] "; break;
                case DependencyCheckState::MissingRequired:     tag = "[MISSING REQUIRED] "; break;
                case DependencyCheckState::MissingOptional:     tag = "[Optional] "; break;
                case DependencyCheckState::IncompatiblePresent: tag = "[INCOMPATIBLE] "; break;
                case DependencyCheckState::Embedded:            tag = "[Embedded] "; break;
                case DependencyCheckState::Unknown:             tag = "[Unknown] "; break;
            }
            const QString name = dc.dep.displayName.isEmpty() ? dc.dep.projectId : dc.dep.displayName;
            m_depList->addItem(tag + name + " — " + dc.explanation);
        }
    }

    const bool ready = !m_installing
                       && m_project.contentType != ContentType::Modpack
                       && prev.directDownloadAllowed
                       && !prev.profileRunning
                       && !prev.targetFilePath.isEmpty()
                       && (!prev.filenameCollision || m_replaceCheck->isChecked())
                       && (!needsCompatOverride || m_overrideCompatCheck->isChecked());
    m_installBtn->setEnabled(ready);
}

void DependencyDialog::onInstallClicked() {
    const int idx = m_versionCombo->currentIndex();
    if (idx < 0 || idx >= m_versions.size() || !m_state) return;

    const QString worldFolder = (m_project.contentType == ContentType::DataPack)
                                    ? m_worldCombo->currentData().toString()
                                    : QString();
    const auto prev = m_state->contentInstallService().buildInstallPreview(m_targetProfileId, m_project, m_versions[idx], worldFolder);

    QString err;
    m_installing = true;
    m_installBtn->setEnabled(false);
    m_versionCombo->setEnabled(false);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    m_statusLabel->setVisible(true);
    m_statusLabel->setText(QString("Downloading %1...").arg(prev.selectedFile.fileName));

    if (!m_state->contentInstallService().startInstall(prev,
                                                       m_replaceCheck->isChecked(),
                                                       m_state->isOfflineMode(),
                                                       {},
                                                       &err)) {
        m_installing = false;
        m_versionCombo->setEnabled(true);
        m_progress->setVisible(false);
        m_statusLabel->setText(err);
        refreshPreview();
        QMessageBox::warning(this, "Cannot Install", err);
    }
}

void DependencyDialog::onInstallProgress(const QString& fileName, const DownloadBatchProgress& prog) {
    if (!m_installing) return;
    const int pct = prog.totalBytes > 0
                        ? qBound(0, static_cast<int>((prog.downloadedBytes * 100) / prog.totalBytes), 99)
                        : 0;
    m_progress->setValue(pct);
    m_statusLabel->setText(QString("Downloading %1 (%2%)...").arg(fileName).arg(pct));
}

void DependencyDialog::onInstallFinished(const ContentInstallResult& result) {
    if (!m_installing) return;
    m_installing = false;
    m_versionCombo->setEnabled(true);

    if (result.ok) {
        m_progress->setValue(100);
        m_statusLabel->setText(QString::fromUtf8("✓ Installed %1.").arg(result.fileName));
        if (m_state) {
            emit m_state->toastRequested("Content Installed",
                                         QString("Installed %1 into profile.").arg(result.fileName));
        }
        accept();
    } else if (result.cancelled) {
        m_progress->setVisible(false);
        m_statusLabel->setText("Download cancelled.");
        refreshPreview();
    } else {
        m_progress->setVisible(false);
        m_statusLabel->setText(QString("Install failed: %1").arg(result.errorMessage));
        refreshPreview();
        QMessageBox::warning(this, "Installation Failed", result.errorMessage);
    }
}

} // namespace hiko
