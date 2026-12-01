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

// §15, §16, §17 Unified Editor for BOTH Custom Instances AND Ordinary Installed MC Versions
class InstanceVersionEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit InstanceVersionEditorDialog(AppState* state,
                                         const QString& targetId,
                                         int initialSection = 0,
                                         QWidget* parent = nullptr);

private slots:
    void rebuildModsTable();
    void rebuildWorldsTable();
    void rebuildPackTable(QTableWidget* table, const QVector<PackItem>& packs);
    void rebuildMpServersTable();

private:
    QWidget* buildOverviewPage();
    QWidget* buildModsPage();
    QWidget* buildWorldsPage();
    QWidget* buildPacksPage(const QString& title, const QString& note, QVector<PackItem>* listPtr, QTableWidget** tableOut);
    QWidget* buildMpServersPage();
    QWidget* buildJavaMemoryPage();
    QWidget* buildLaunchSettingsPage();
    QWidget* buildBackupsPage();
    QWidget* buildLogsPage();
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

    // General (§8, §12, §14: Name, icon, cover, MC version, loader)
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

    // Mods (§17)
    QLineEdit* m_modSearch = nullptr;
    QComboBox* m_modFilter = nullptr;
    QComboBox* m_modSort = nullptr;
    QTableWidget* m_modsTable = nullptr;

    // Worlds (§16)
    QTableWidget* m_worldsTable = nullptr;

    // Packs
    QTableWidget* m_rpTable = nullptr;
    QTableWidget* m_spTable = nullptr;
    QTableWidget* m_dpTable = nullptr;
    QTableWidget* m_tpTable = nullptr;

    // Multiplayer Servers
    QTableWidget* m_mpTable = nullptr;

    // Java & Memory / Launch Settings (Milestone 2.1 real overrides + effective config)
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
    QLabel* m_effSummaryLbl = nullptr;

    LogViewerWidget* m_logsWidget = nullptr;
};

} // namespace hiko
