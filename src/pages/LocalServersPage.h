#pragma once

#include "../core/AppState.h"
#include "../widgets/ServerResourceGraphWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QWidget>

namespace hiko {

// Real Local Dedicated Minecraft Servers Management Page (Milestone 4.0C, §§14-22).
// Preserves the approved 4-tab layout with a clean master-detail server workspace.
class LocalServersPage : public QWidget {
    Q_OBJECT
public:
    explicit LocalServersPage(AppState* state, QWidget* parent = nullptr);

    QString selectedServerId() const { return m_selectedServerId; }
    void selectServer(const QString& serverId);
    void selectDetailTab(int tabIndex);
    ServerResourceGraphWidget* cpuGraphWidget() const { return m_monCpuGraph; }
    ServerResourceGraphWidget* ramGraphWidget() const { return m_monRamGraph; }
    ServerResourceGraphWidget* tpsGraphWidget() const { return m_monTpsGraph; }
    ServerResourceGraphWidget* msptGraphWidget() const { return m_monMsptGraph; }

signals:
    void openServerPolicySettingsRequested();

public slots:
    void rebuildView();
    void openServerManager(const QString& serverId, int initialTab = 0);

private:
    void showServerContextMenu(const QString& serverId, const QPoint& globalPos);
    void refreshSelectedServerDetail();
    void refreshConsoleForSelected();
    void appendConsoleEntryToView(const ServerConsoleLine& line);
    void loadPropertiesIntoForm(const DedicatedServerRecord& srv);
    void savePropertiesFromForm();
    void refreshNetworkInterfacePicker(const DedicatedServerRecord* srv = nullptr);
    void updateNetworkBindingPreview();
    void loadJavaIntoForm(const DedicatedServerRecord& srv);
    void saveJavaFromForm();
    void refreshWorldsTable(const DedicatedServerRecord& srv);
    void refreshModsTable(const DedicatedServerRecord& srv);
    void refreshDiskLogs(const DedicatedServerRecord& srv);
    void refreshMonitoringPanel(const DedicatedServerRecord& srv);

    bool ensureEulaAcceptedInteractively(const QString& serverId);
    void startSelectedServer();
    void stopSelectedServer();
    void restartSelectedServer();
    void forceStopSelectedServer();
    void deleteServerInteractive(const QString& serverId);
    void renameServerInteractive(const QString& serverId);
    void installModrinthModForServer(const DedicatedServerRecord& srv);
    void installMissingDepsForServer(const DedicatedServerRecord& srv);

    AppState* m_state = nullptr;
    QString m_selectedServerId;

    // Left Server List
    QPushButton* m_createBtn = nullptr;
    QPushButton* m_stopAllBtn = nullptr;
    QListWidget* m_serverList = nullptr;

    // Right Detail Workspace
    QWidget* m_emptyStateWidget = nullptr;
    QWidget* m_detailContainer = nullptr;
    QLabel* m_srvTitleLbl = nullptr;
    QLabel* m_srvMetaLbl = nullptr;
    QLabel* m_srvStatusBadge = nullptr;
    QLabel* m_srvAddrLbl = nullptr;
    QPushButton* m_copyAddrBtn = nullptr;
    QPushButton* m_shareInviteBtn = nullptr;
    QPushButton* m_connectBtn = nullptr;

    QPushButton* m_installBtn = nullptr;
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QPushButton* m_restartBtn = nullptr;
    QPushButton* m_forceStopBtn = nullptr;
    QPushButton* m_openFolderBtn = nullptr;
    QPushButton* m_renameBtn = nullptr;
    QPushButton* m_dupBtn = nullptr;
    QPushButton* m_deleteBtn = nullptr;

    QWidget* m_installBarWrap = nullptr;
    QProgressBar* m_installBar = nullptr;
    QLabel* m_installLbl = nullptr;
    QPushButton* m_cancelInstallBtn = nullptr;

    QWidget* m_bannerWrap = nullptr;
    QLabel* m_bannerLbl = nullptr;
    QPushButton* m_bannerEulaBtn = nullptr;
    QPushButton* m_bannerDiagActionBtn = nullptr;
    int m_bannerDiagTab = -1;
    QString m_bannerDiagAction;

    QTabWidget* m_tabs = nullptr;

    // Tab 0: Console
    QPlainTextEdit* m_consoleOut = nullptr;
    QLineEdit* m_consoleInput = nullptr;
    QPushButton* m_consoleSendBtn = nullptr;
    QCheckBox* m_autoScrollChk = nullptr;

    // Tab 1: server.properties
    QLabel* m_cfgRunningNotice = nullptr;
    QLineEdit* m_motdEdit = nullptr;
    QSpinBox* m_portSpin = nullptr;
    QComboBox* m_bindCombo = nullptr;
    QComboBox* m_netIfaceCombo = nullptr;
    QPushButton* m_netRefreshBtn = nullptr;
    QLineEdit* m_customBindEdit = nullptr;
    QLabel* m_netEffectiveLbl = nullptr;
    QSpinBox* m_maxPlayersSpin = nullptr;
    QComboBox* m_diffCombo = nullptr;
    QComboBox* m_gmCombo = nullptr;
    QCheckBox* m_hardcoreChk = nullptr;
    QCheckBox* m_pvpChk = nullptr;
    QSpinBox* m_spawnProtSpin = nullptr;
    QSpinBox* m_viewDistSpin = nullptr;
    QSpinBox* m_simDistSpin = nullptr;
    QCheckBox* m_whitelistChk = nullptr;
    QCheckBox* m_onlineModeChk = nullptr;
    QLabel* m_offlineWarnLbl = nullptr;
    QCheckBox* m_skinSyncChk = nullptr;
    QLabel* m_skinSyncInfoLbl = nullptr;
    QPushButton* m_copySkinExtraListBtn = nullptr;
    QLineEdit* m_levelNameEdit = nullptr;
    QLineEdit* m_levelSeedEdit = nullptr;
    QLineEdit* m_levelTypeEdit = nullptr;
    QCheckBox* m_allowFlightChk = nullptr;

    // Tab 2: Java & Memory
    QComboBox* m_javaCombo = nullptr;
    QLineEdit* m_manualJavaEdit = nullptr;
    QPushButton* m_browseJavaBtn = nullptr;
    QSpinBox* m_minRamSpin = nullptr;
    QSpinBox* m_maxRamSpin = nullptr;
    QLineEdit* m_jvmArgsEdit = nullptr;
    QLabel* m_ramWarnLbl = nullptr;
    QPushButton* m_saveJavaBtn = nullptr;

    // Tab 3: Worlds
    QTableWidget* m_worldsTable = nullptr;
    QPushButton* m_worldSetActiveBtn = nullptr;
    QPushButton* m_worldNewBtn = nullptr;
    QPushButton* m_worldImportBtn = nullptr;
    QPushButton* m_worldExportBtn = nullptr;
    QPushButton* m_worldOpenBtn = nullptr;
    QPushButton* m_worldDeleteBtn = nullptr;

    // Tab 4: Mods
    QLabel* m_modsNoticeLbl = nullptr;
    QTableWidget* m_modsTable = nullptr;
    QPushButton* m_modAddLocalBtn = nullptr;
    QPushButton* m_modInstallOnlineBtn = nullptr;
    QPushButton* m_modInstallDepsBtn = nullptr;
    QPushButton* m_modAnalyzeBtn = nullptr;
    QPushButton* m_modClientCompatBtn = nullptr;
    QPushButton* m_modToggleBtn = nullptr;
    QPushButton* m_modRemoveBtn = nullptr;
    QPushButton* m_modOpenDirBtn = nullptr;

    // Tab 5: Logs
    QPlainTextEdit* m_diskLogView = nullptr;
    QLabel* m_diskLogPathLbl = nullptr;

    // Tab 6: Real-Time Resource Monitoring (Milestone 4.2A, §§5-9)
    QComboBox* m_monRangeCombo = nullptr;
    QPushButton* m_monSampleTpsBtn = nullptr;
    QLabel* m_monStateCardLbl = nullptr;
    QLabel* m_monPlayersCardLbl = nullptr;
    QLabel* m_monCpuCardLbl = nullptr;
    QLabel* m_monRamCardLbl = nullptr;
    QLabel* m_monUptimeCardLbl = nullptr;
    QLabel* m_monTpsCardLbl = nullptr;
    QFrame* m_monWarnBanner = nullptr;
    QLabel* m_monWarnLbl = nullptr;
    ServerResourceGraphWidget* m_monCpuGraph = nullptr;
    ServerResourceGraphWidget* m_monRamGraph = nullptr;
    ServerResourceGraphWidget* m_monTpsGraph = nullptr;
    ServerResourceGraphWidget* m_monMsptGraph = nullptr;
};

} // namespace hiko
