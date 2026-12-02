#pragma once

#include "../core/AppState.h"

#include <QComboBox>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QTextBrowser>

namespace hiko {

// Native Qt Widgets Project Details, Releases, Dependencies & Direct Install Dialog (zero web views).
class ContentDetailDialog : public QDialog {
    Q_OBJECT
public:
    explicit ContentDetailDialog(const RemoteProjectSummary& summary,
                                 AppState* state,
                                 const QString& targetProfileId = QString(),
                                 QWidget* parent = nullptr);
    ~ContentDetailDialog() override;

    // Optional hook for automated verification / screenshots
    bool isDetailsLoaded() const { return m_detailsLoaded; }
    bool isVersionsLoaded() const { return m_versionsLoaded; }
    int versionCount() const { return m_versions.size(); }

private slots:
    void onSourceChanged(int index);
    void onProjectDetailsFinished(ProviderId pid,
                                  const QString& projectId,
                                  const RemoteProjectDetails& details,
                                  const QString& errorMessage);
    void onVersionsFinished(ProviderId pid,
                            const QString& projectId,
                            const QVector<RemoteVersionInfo>& versions,
                            bool fromCache,
                            bool cacheExpired,
                            const QString& errorMessage);
    void onMediaReady(const QString& url, const QString& localFilePath);
    void onVersionSelectionChanged(int index);
    void onInstallClicked();
    void onOpenOfficialPageClicked();
    void onInstallProgress(const QString& fileName, const DownloadBatchProgress& prog);
    void onInstallFinished(const ContentInstallResult& result);

private:
    void requestActiveSource(bool bypassCache = false);
    void populateHeaderFromSummary(const RemoteProjectSummary& sum);
    void populateGallery(const QVector<RemoteGalleryImage>& gallery);
    void rebuildWorldSelector();
    void updateSelectedVersionDetails();
    void openSafeHttpsUrl(const QString& rawUrl);

    RemoteProjectSummary m_summary;
    RemoteProjectDetails m_details;
    QVector<RemoteVersionInfo> m_versions;
    AppState* m_state = nullptr;
    QString m_targetProfileId;

    ProviderId m_activeProvider = ProviderId::Modrinth;
    QString m_activeProjectId;
    bool m_detailsLoaded = false;
    bool m_versionsLoaded = false;
    bool m_installingHere = false;

    // Header widgets
    QLabel* m_iconLbl = nullptr;
    QLabel* m_titleLbl = nullptr;
    QLabel* m_metaLbl = nullptr;
    QLabel* m_statsLbl = nullptr;
    QComboBox* m_sourceCombo = nullptr;
    QPushButton* m_refreshBtn = nullptr;

    // Overview widgets
    QLabel* m_statusBanner = nullptr;
    QTextBrowser* m_descBrowser = nullptr;
    QHBoxLayout* m_linksLay = nullptr;
    QWidget* m_galleryContainer = nullptr;
    QHBoxLayout* m_galleryLay = nullptr;
    QHash<QString, QPushButton*> m_galleryButtons;
    QHash<QString, QString> m_galleryTitles;

    // Versions & dependencies widgets
    QComboBox* m_versionCombo = nullptr;
    QLabel* m_versionMetaLbl = nullptr;
    QLabel* m_compatWarningLbl = nullptr;
    QTextBrowser* m_changelogBrowser = nullptr;
    QListWidget* m_depList = nullptr;

    // Footer widgets
    QWidget* m_worldRow = nullptr;
    QComboBox* m_worldCombo = nullptr;
    QProgressBar* m_installProg = nullptr;
    QLabel* m_installStatusLbl = nullptr;
    QPushButton* m_installBtn = nullptr;
    QPushButton* m_officialBtn = nullptr;
    QPushButton* m_cancelInstallBtn = nullptr;
};

} // namespace hiko
