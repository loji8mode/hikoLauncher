#pragma once

#include "../core/AppState.h"
#include "../core/DependencyResolver.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

// Browse Page: Top control panel (Destination Profile + Presets) + Real Unified Online Content Browser
// + Right Independent Real Installed Content Manager (backed by InstalledContentService).
class ContentBrowserPage : public QWidget {
    Q_OBJECT
public:
    explicit ContentBrowserPage(AppState* state, QWidget* parent = nullptr);

    // Public helpers for navigation / automated verification
    void triggerSearchNow(bool bypassCache = false, bool appendPage = false);
    void setSearchTextAndRun(const QString& text, bool bypassCache = false);
    void selectBrowseCategory(ContentType type);
    const UnifiedSearchResult& lastSearchResult() const { return m_lastSearchResult; }
    bool isSearchInFlight() const { return m_searchInFlight; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* event) override;

private slots:
    void rebuildProfileSelector();
    void rebuildPresetSelector();
    void scheduleDebouncedSearch();
    void onUnifiedSearchFinished(const UnifiedSearchResult& result);
    void onMediaReady(const QString& url, const QString& localFilePath);
    void renderAvailableCards();
    void rebuildInstalledWorldSelector();
    void rebuildInstalledPanel();

private:
    LaunchTarget* targetProfile() const;
    LocalContentType installedLocalType() const;
    void setBrowseCategory(ContentType type);
    void setInstalledCategory(ContentType type);
    void installProject(const RemoteProjectSummary& proj, bool isReinstall = false);
    void onDirectInstallResolutionFinished(const DependencyResolutionResult& result);
    void onDirectInstallTransactionFinished(const ContentTransactionResult& result);
    void openProjectDetails(const RemoteProjectSummary& proj);
    void openRepoOrUrlDialog();
    void openInstallMissingDependenciesDialog(const QString& singleModRelativePath = QString());
    void updateMissingDependenciesButtonState(const ProfileContentSnapshot& snap);
    void showInstalledItemMenu(const QString& itemId, const QPoint& globalPos);
    void showInstalledItemDetails(const InstalledContentItem& item);
    void showInstalledWorldDetails(const InstalledWorldItem& world);
    void handleAddLocalContent();
    void handleDroppedPaths(const QStringList& localPaths);
    void handleRemoveSelectedInstalled();
    void handleCopySelectedInstalled();
    void updateAdvancedFilterMenu();
    void updateBannerNotice();
    ProviderSearchQuery buildCurrentQuery(int offset, bool bypassCache) const;

    AppState* m_state = nullptr;
    QString m_targetProfileId;
    bool m_initialSearchTriggered = false;
    bool m_searchInFlight = false;
    bool m_appendingPage = false;
    quint64 m_expectedRequestId = 0;

    QTimer m_debounceTimer;
    UnifiedSearchResult m_lastSearchResult;
    QVector<RemoteProjectSummary> m_loadedItems;
    QHash<QString, QVector<QPointer<QLabel>>> m_iconLabelsByUrl;

    // Top Control Panel
    QComboBox* m_profileCombo = nullptr;
    QLabel* m_profileCompatBadge = nullptr;
    QComboBox* m_presetCombo = nullptr;
    QPushButton* m_applyPresetBtn = nullptr;

    // Central Browse Categories & Filters
    ContentType m_browseCategory = ContentType::Mod;
    QButtonGroup* m_catGroup = nullptr;
    QPushButton* m_moreCatBtn = nullptr;
    QPushButton* m_repoUrlBtn = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QPushButton* m_compatToggleBtn = nullptr;
    QPushButton* m_filtersBtn = nullptr;
    QPushButton* m_curseForgeBtn = nullptr;
    QPushButton* m_refreshSearchBtn = nullptr;
    QString m_filterMcVer = "Profile Default";
    QString m_filterLoader = "Profile Default";
    QString m_filterTag = "All Categories";
    QLabel* m_statusLabel = nullptr;
    QFrame* m_bannerFrame = nullptr;
    QLabel* m_bannerLabel = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;

    // Direct one-click installation coordinator (v0.5.2 §6 — no redundant confirmation dialog)
    DependencyResolutionCoordinator* m_directInstallResolver = nullptr;
    RemoteProjectSummary m_directInstallProject;
    QString m_directInstallProfileId;
    QString m_directInstallTaskId;
    QString m_activeDirectInstallKey;

    // Right Installed Content Panel (independent category, real InstalledContentService)
    ContentType m_installedCategory = ContentType::Mod;
    QLabel* m_installedTitleLbl = nullptr;
    QLabel* m_installedLockLbl = nullptr;
    QButtonGroup* m_instCatGroup = nullptr;
    QPushButton* m_instMoreBtn = nullptr;
    QLineEdit* m_instSearch = nullptr;
    QWidget* m_instWorldRow = nullptr;
    QComboBox* m_instWorldCombo = nullptr;
    QPushButton* m_instAddBtn = nullptr;
    QPushButton* m_instRefreshBtn = nullptr;
    QPushButton* m_instOpenDirBtn = nullptr;
    QPushButton* m_checkUpdatesBtn = nullptr;
    QPushButton* m_updateAllBtn = nullptr;
    QPushButton* m_installMissingDepsBtn = nullptr;
    QListWidget* m_installedList = nullptr;
    ProfileUpdateReport m_lastUpdateReport;
};

} // namespace hiko
