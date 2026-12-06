#pragma once

#include "../core/AppState.h"
#include "../widgets/LogViewerWidget.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>

namespace hiko {

// Unified Profile Editor for standard versions, custom profiles, and modpacks.
// All installed content tabs are backed by the unified InstalledContentService.
class InstanceVersionEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit InstanceVersionEditorDialog(AppState* state,
                                         const QString& targetId,
                                         int initialSection = 0,
                                         QWidget* parent = nullptr);
    ~InstanceVersionEditorDialog() override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void refreshAllContentViews();
    void rebuildModsTable();
    void rebuildWorldsTable();
    void rebuildPackTable(LocalContentType type);
    void rebuildDataPacksWorldSelector();
    void rebuildDataPacksTable();
    void rebuildMpServersTable();

private:
    QWidget* buildOverviewPage();
    QWidget* buildModsPage();
    QWidget* buildWorldsPage();
    QWidget* buildPacksPage(LocalContentType type, const QString& title, const QString& note);
    QWidget* buildDataPacksPage();
    QWidget* buildMpServersPage();
    QWidget* buildJavaMemoryPage();
    QWidget* buildLaunchSettingsPage();
    QWidget* buildBackupsPage();
    QWidget* buildLogsPage();

    void showContentItemDetails(const InstalledContentItem& item);
    void showWorldDetails(const InstalledWorldItem& world);
    void importDroppedFiles(LocalContentType type, const QStringList& paths);
    QStringList selectedRelativePaths(QTableWidget* table, int pathColumn) const;
    QTableWidget* tableForPackType(LocalContentType type) const;
    QLineEdit* searchForPackType(LocalContentType type) const;

    void refreshEffectiveConfigPreview();
    void refreshEditorLoaderVersions(bool forceRefresh = false);
    void applyEditorLoaderQueryResult(LoaderType loader, const QString& mcVersion, const LoaderVersionQueryResult& result);
    bool commitTargetChanges();

    AppState* m_state = nullptr;
    QString m_targetId;
    LaunchTarget m_working;
    QString m_origMcVersion;
    LoaderType m_origLoader = LoaderType::Vanilla;
    QString m_origLoaderVersion;

    QListWidget* m_sectionList = nullptr;
    QStackedWidget* m_stack = nullptr;

    // General
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_iconCombo = nullptr;
    QLineEdit* m_iconPathEdit = nullptr;
    QLabel* m_headerIconLbl = nullptr;
    QComboBox* m_coverCombo = nullptr;
    QLineEdit* m_coverPathEdit = nullptr;
    QLabel* m_coverPreviewLbl = nullptr;
    QComboBox* m_mcVerCombo = nullptr;
    QComboBox* m_loaderCombo = nullptr;
    QComboBox* m_loaderVerCombo = nullptr;
    QPushButton* m_refreshLoaderBtn = nullptr;
    QLabel* m_loaderStatusLbl = nullptr;
    QLabel* m_diskSummaryLbl = nullptr;

    // Mods
    QLineEdit* m_modSearch = nullptr;
    QComboBox* m_modFilter = nullptr;
    QComboBox* m_modSort = nullptr;
    QPushButton* m_checkModUpdatesBtn = nullptr;
    QPushButton* m_updateAllModsBtn = nullptr;
    QTableWidget* m_modsTable = nullptr;
    ProfileUpdateReport m_lastUpdateReport;

    // Worlds
    QTableWidget* m_worldsTable = nullptr;

    // Packs
    QLineEdit* m_rpSearch = nullptr;
    QTableWidget* m_rpTable = nullptr;
    QLineEdit* m_spSearch = nullptr;
    QTableWidget* m_spTable = nullptr;
    QComboBox* m_dpWorldCombo = nullptr;
    QLineEdit* m_dpSearch = nullptr;
    QLabel* m_dpNbtInfoLbl = nullptr;
    QTableWidget* m_dpTable = nullptr;
    QLineEdit* m_tpSearch = nullptr;
    QTableWidget* m_tpTable = nullptr;

    // Multiplayer Servers
    QTableWidget* m_mpTable = nullptr;

    // Java & Memory / Launch Settings
    QComboBox* m_javaModeCombo = nullptr;
    QComboBox* m_javaCombo = nullptr;
    QLineEdit* m_javaManualEdit = nullptr;
    QPushButton* m_javaBrowseBtn = nullptr;
    QLabel* m_javaReqLbl = nullptr;
    QLabel* m_javaEffLbl = nullptr;
    QCheckBox* m_useGlobalMem = nullptr;
    QSpinBox* m_minRamSpin = nullptr;
    QSpinBox* m_maxRamSpin = nullptr;
    QLabel* m_memWarnLbl = nullptr;
    QCheckBox* m_useGlobalPerf = nullptr;
    QCheckBox* m_gameModeChk = nullptr;
    QCheckBox* m_mangoHudChk = nullptr;
    QCheckBox* m_useGlobalJvm = nullptr;
    QLineEdit* m_jvmArgsEdit = nullptr;
    QCheckBox* m_useGlobalWin = nullptr;
    QLineEdit* m_winWEdit = nullptr;
    QLineEdit* m_winHEdit = nullptr;
    QCheckBox* m_startMaxChk = nullptr;
    QCheckBox* m_fullscreenChk = nullptr;
    QComboBox* m_accountOverrideCombo = nullptr;
    QComboBox* m_customSkinModeCombo = nullptr;
    QLabel* m_customSkinStatusLbl = nullptr;
    QPushButton* m_installSkinModBtn = nullptr;
    QLabel* m_effSummaryLbl = nullptr;

    LogViewerWidget* m_logsWidget = nullptr;
};

} // namespace hiko
