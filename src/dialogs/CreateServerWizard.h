#pragma once

#include "../core/AppState.h"
#include "../core/ServerCompatibilityService.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>

namespace hiko {

// Real 3-Mode Dedicated Minecraft Server Creation Wizard (Milestone 4.0C + 4.1C, §§9-13, §§17-20).
// Supports:
//   Mode 0: Create New Server from Scratch (Vanilla, Fabric, Forge, NeoForge)
//   Mode 1: Create from Existing Client Profile (automatic evidence-based mod classification,
//           filters, dependency resolution, manual overrides & full plan confirmation)
//   Mode 2: Create from Existing World (profile world, local directory, or .zip archive)
class CreateServerWizard : public QDialog {
    Q_OBJECT
public:
    explicit CreateServerWizard(AppState* state,
                                int initialSourceIndex = 0,
                                const QString& presetInstanceOrWorld = QString(),
                                QWidget* parent = nullptr);

    QString createdServerId() const { return m_createdId; }
    bool autoInstallRequested() const { return m_autoInstall; }

    // Programmatic hooks for automated visual & workflow verification
    void setCurrentStep(int step);
    void selectCreationMode(ServerCreationMode mode);
    void selectProfileById(const QString& profileId);
    bool isAnalysisReady() const { return m_analysisReady; }
    const ServerInstallPlan& currentPlan() const { return m_currentPlan; }
    void triggerResolveMissingDependencies();

private slots:
    void onModeChanged(int comboIndex);
    void onProfileSelectionChanged(int comboIndex);
    void onWorldSourceChanged();
    void onVersionOrLoaderChanged();
    void onLoaderMetadataUpdated(LoaderType loader, const QString& mcVersion, const LoaderVersionQueryResult& res);
    void updateRamAndPortHints();
    void updateStepUi();
    void updateSummary();
    void createAndFinish();

    // Stage 4.1C automatic mod analysis & filter slots
    void startProfileModAnalysis(bool bypassCache = false);
    void rebuildPlanAndTable();
    void applyModTableFilter();
    void onModTableItemChanged(QTableWidgetItem* item);

private:
    void populateMinecraftVersions();
    void populateProfiles();
    void populateProfileWorlds();
    void populateJavaRuntimes();
    void refreshLoaderVersions();
    void populateProfileConfigs(const QString& profileGameDir);
    void inspectSelectedWorld();
    QStringList checkedConfigRelPaths() const;

    AppState* m_state = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_stepTitle = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;

    // Step 1: Creation Mode, Version, Loader & Profile/World Source
    QComboBox* m_modeCombo = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QWidget* m_profilePanel = nullptr;
    QComboBox* m_profileCombo = nullptr;
    QLabel* m_profileCopyNotice = nullptr;

    // Stage 4.1C Automatic Mod Analysis Workspace (§12)
    QWidget* m_analysisProgWrap = nullptr;
    QProgressBar* m_analysisProgBar = nullptr;
    QLabel* m_analysisProgLbl = nullptr;
    QPushButton* m_analysisCancelBtn = nullptr;
    QLabel* m_analysisSummaryLbl = nullptr;
    QComboBox* m_filterCombo = nullptr;
    QPushButton* m_btnSelectRec = nullptr;
    QPushButton* m_btnExcludeClient = nullptr;
    QPushButton* m_btnReviewUnknown = nullptr;
    QPushButton* m_btnResolveDeps = nullptr;
    QPushButton* m_btnReanalyze = nullptr;
    QTableWidget* m_modsTable = nullptr;
    QListWidget* m_profileConfigsList = nullptr;

    QWidget* m_worldPanel = nullptr;
    QComboBox* m_profileWorldCombo = nullptr;
    QLineEdit* m_worldPathEdit = nullptr;
    QLabel* m_worldInspectLbl = nullptr;
    QCheckBox* m_confirmDowngradeChk = nullptr;

    QComboBox* m_mcVersionCombo = nullptr;
    QComboBox* m_loaderCombo = nullptr;
    QComboBox* m_loaderVerCombo = nullptr;
    QLabel* m_loaderStatusLbl = nullptr;

    // Step 2: Java, Memory, Networking & Initial Gameplay Properties
    QComboBox* m_javaCombo = nullptr;
    QLineEdit* m_manualJavaEdit = nullptr;
    QPushButton* m_browseJavaBtn = nullptr;
    QSpinBox* m_minRamSpin = nullptr;
    QSpinBox* m_maxRamSpin = nullptr;
    QLineEdit* m_jvmArgsEdit = nullptr;
    QLabel* m_ramHintLbl = nullptr;

    QComboBox* m_bindCombo = nullptr;
    QLineEdit* m_customBindEdit = nullptr;
    QSpinBox* m_portSpin = nullptr;
    QLabel* m_portStatusLbl = nullptr;

    QLineEdit* m_motdEdit = nullptr;
    QSpinBox* m_maxPlayersSpin = nullptr;
    QComboBox* m_difficultyCombo = nullptr;
    QComboBox* m_gameModeCombo = nullptr;
    QCheckBox* m_hardcoreChk = nullptr;
    QCheckBox* m_pvpChk = nullptr;
    QSpinBox* m_viewDistSpin = nullptr;
    QSpinBox* m_simDistSpin = nullptr;
    QCheckBox* m_onlineModeChk = nullptr;
    QLabel* m_offlineWarnLbl = nullptr;
    QCheckBox* m_skinSyncChk = nullptr;
    QCheckBox* m_whitelistChk = nullptr;

    // Step 3: Explicit Minecraft EULA & Full Installation Plan Confirmation (§13)
    QCheckBox* m_eulaAcceptChk = nullptr;
    QCheckBox* m_startInstallNowChk = nullptr;
    QLabel* m_summaryLbl = nullptr;
    QPlainTextEdit* m_planDetailsView = nullptr;
    QLabel* m_planBlockLbl = nullptr;

    // State for automatic classification & planning
    ServerModClassificationCoordinator* m_clsCoord = nullptr;
    MissingDependencyCoordinator* m_depCoord = nullptr;
    ProfileClassificationReport m_clsReport;
    MissingDependencyPlan m_resolvedDepPlan;
    bool m_hasResolvedDepPlan = false;
    bool m_analysisReady = false;
    bool m_updatingTable = false;
    QHash<QString, bool> m_manualOverrides; // relativePath -> include
    ServerInstallPlan m_currentPlan;

    ServerWorldInspection m_worldInspection;
    QString m_createdId;
    bool m_autoInstall = true;
};

} // namespace hiko
