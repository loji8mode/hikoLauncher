#pragma once

#include "../core/AppState.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

// Browse Page: Top control panel (Destination Profile + Presets) + Central Available Content Browser
// + Right Independent Real Installed Content Manager (backed by InstalledContentService).
class ContentBrowserPage : public QWidget {
    Q_OBJECT
public:
    explicit ContentBrowserPage(AppState* state, QWidget* parent = nullptr);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void rebuildProfileSelector();
    void rebuildPresetSelector();
    void rebuildAvailableList();
    void rebuildInstalledWorldSelector();
    void rebuildInstalledPanel();

private:
    LaunchTarget* targetProfile() const;
    LocalContentType installedLocalType() const;
    void setBrowseCategory(ContentType type);
    void setInstalledCategory(ContentType type);
    void installProject(const ContentProject& proj);
    void openProjectDetails(const ContentProject& proj);
    void showInstalledItemMenu(const QString& itemId, const QPoint& globalPos);
    void showInstalledItemDetails(const InstalledContentItem& item);
    void showInstalledWorldDetails(const InstalledWorldItem& world);
    void handleAddLocalContent();
    void handleDroppedPaths(const QStringList& localPaths);
    void handleRemoveSelectedInstalled();
    void handleCopySelectedInstalled();
    void updateAdvancedFilterMenu();

    AppState* m_state = nullptr;
    QString m_targetProfileId;

    // Top Control Panel
    QComboBox* m_profileCombo = nullptr;
    QLabel* m_profileCompatBadge = nullptr;
    QComboBox* m_presetCombo = nullptr;
    QPushButton* m_applyPresetBtn = nullptr;

    // Central Browse Categories & Filters
    ContentType m_browseCategory = ContentType::Mod;
    QButtonGroup* m_catGroup = nullptr;
    QPushButton* m_moreCatBtn = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_sourceCombo = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QPushButton* m_compatToggleBtn = nullptr;
    QPushButton* m_filtersBtn = nullptr;
    QString m_filterMcVer = "Profile Default";
    QString m_filterLoader = "Profile Default";
    QString m_filterTag = "All Categories";
    QLabel* m_statusLabel = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;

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
    QPushButton* m_updateAllBtn = nullptr;
    QListWidget* m_installedList = nullptr;
};

} // namespace hiko
