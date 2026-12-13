#pragma once

#include "../core/AppState.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>

namespace hiko {

// Real Reusable Content Preset Editor Dialog (§16-§18).
// Edits persistent ContentPreset items (Mods, Resource Packs, Shader Packs, Data Packs, optional Configs)
// with per-entry Compatible/Exact policy and Required/Optional flags. Never includes worlds or credentials.
class TemplateEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit TemplateEditorDialog(AppState* state,
                                  const ContentPreset* existing = nullptr,
                                  QWidget* parent = nullptr);

    ContentPreset resultPreset() const { return m_working; }

private slots:
    void rebuildEntriesTable();
    void onAddFromProfileClicked();
    void onAddModrinthProjectClicked();
    void onAddConfigFileClicked();
    void onRemoveSelectedClicked();
    void onSaveClicked();

private:
    AppState* m_state = nullptr;
    ContentPreset m_working;

    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_descEdit = nullptr;
    QComboBox* m_iconCombo = nullptr;
    QLineEdit* m_mcRestrictEdit = nullptr;
    QComboBox* m_loaderRestrictCombo = nullptr;
    QComboBox* m_defaultPolicyCombo = nullptr;
    QComboBox* m_defaultChannelCombo = nullptr;
    QTableWidget* m_entriesTable = nullptr;
};

// Real Multi-Profile Cross-Version Preset Application Preview & Transactional Execution Dialog (§19-§23).
// Independently resolves each selected destination profile's compatibility, dependencies, pins & config conflicts,
// and applies selected changes transactionally via ContentTransactionService without mutating unrelated content or worlds.
class ApplyTemplatePreviewDialog : public QDialog {
    Q_OBJECT
public:
    explicit ApplyTemplatePreviewDialog(const ContentPreset& preset,
                                        AppState* state,
                                        const QString& defaultProfileId = QString(),
                                        QWidget* parent = nullptr);
    ~ApplyTemplatePreviewDialog() override;

    bool isPlansReady() const { return m_plansReady; }
    bool isRecalculating() const;
    const QVector<PresetProfilePlan>& resolvedPlans() const { return m_plans; }
    const QVector<PresetApplyResult>& applyResults() const { return m_applyResults; }
    const QSet<QString>& excludedEntryIds() const { return m_excludedEntryIds; }
    QTreeWidget* previewTree() const { return m_tree; }
    QListWidget* profileList() const { return m_profileCheckList; }
    QPushButton* applyButton() const { return m_applyBtn; }

private slots:
    void onTargetListChanged(QListWidgetItem* item);
    void onPreviewTreeChanged(QTreeWidgetItem* item, int column);
    void onRecalculateClicked();
    void onResolutionProgress(const QString& text);
    void onAllPlansFinishedWithGeneration(quint64 generation, const QVector<PresetProfilePlan>& plans);
    void onApplyClicked();
    void onTransactionProgress(const QString& label, const DownloadBatchProgress& prog);
    void onTransactionFinished(const ContentTransactionResult& res);

private:
    void scheduleResolution();
    void startResolution();
    void renderPlansTree();
    void applyNextProfileInQueue();
    QStringList checkedProfileIds() const;

    ContentPreset m_preset;
    AppState* m_state = nullptr;
    PresetApplicationCoordinator* m_coordinator = nullptr;
    QTimer* m_recalcTimer = nullptr;

    bool m_plansReady = false;
    bool m_applying = false;
    bool m_rebuilding = false;
    quint64 m_expectedGeneration = 0;

    QSet<QString> m_excludedEntryIds;
    QSet<QString> m_selectedOptDepKeys;
    QVector<PresetProfilePlan> m_plans;

    // Sequential multi-profile transactional execution queue (§23)
    QVector<PresetProfilePlan> m_applyQueue;
    PresetProfilePlan m_activeApplyPlan;
    QVector<PresetApplyResult> m_applyResults;

    QListWidget* m_profileCheckList = nullptr;
    QLabel* m_summaryLbl = nullptr;
    QLabel* m_sizeLbl = nullptr;
    QTreeWidget* m_tree = nullptr;
    QCheckBox* m_overwriteCfgChk = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLbl = nullptr;
    QPushButton* m_recalcBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace hiko
