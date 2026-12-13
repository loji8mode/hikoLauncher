#pragma once

#include "../core/AppState.h"
#include "../core/DependencyResolver.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTreeWidget>

namespace hiko {

// Real Dependency Resolution Preview & Transactional Multi-File Install Dialog (§9 & §10).
// Groups Main Content, New Required Dependencies, Dependencies Requiring Updates / Enabling,
// Optional Dependencies (individually selectable), Already Satisfied Dependencies, and
// Conflicts / Unresolved Relationships. Executes via ContentTransactionService.
class DependencyDialog : public QDialog {
    Q_OBJECT
public:
    explicit DependencyDialog(const RemoteProjectSummary& project,
                              AppState* state,
                              const QString& targetProfileId,
                              const QString& preselectedVersionId = QString(),
                              QWidget* parent = nullptr);
    ~DependencyDialog() override;

    bool isPlanResolved() const { return m_planResolved; }
    const DependencyResolutionResult& lastResolution() const { return m_lastResult; }

private slots:
    void onVersionsFinished(ProviderId pid,
                            const QString& projectId,
                            const QVector<RemoteVersionInfo>& versions,
                            bool fromCache,
                            bool cacheExpired,
                            const QString& errorMessage);
    void onVersionChanged(int idx);
    void onResolutionProgress(const QString& text);
    void onResolutionFinished(const DependencyResolutionResult& result);
    void onTreeItemChanged(QTreeWidgetItem* item, int column);
    void onRecalculateClicked();
    void onViewDetailsClicked();
    void onInstallClicked();
    void onTransactionProgress(const QString& label, const DownloadBatchProgress& prog);
    void onTransactionFinished(const ContentTransactionResult& result);

private:
    void startPlanResolution();
    void renderResolutionTree();
    QVector<ContentPinRecord> loadProfilePins() const;

    RemoteProjectSummary m_project;
    QString m_preselectedVersionId;
    QVector<RemoteVersionInfo> m_versions;
    AppState* m_state = nullptr;
    QString m_targetProfileId;

    DependencyResolutionCoordinator* m_coordinator = nullptr;
    DependencyResolutionResult m_lastResult;
    bool m_planResolved = false;
    bool m_installing = false;
    bool m_rebuildingTree = false;
    bool m_resolveScheduled = false;

    QSet<QString> m_selectedOptionalKeys;
    QSet<QString> m_allowEnableDisabledKeys;
    QSet<QString> m_allowOverridePinKeys;

    QComboBox* m_versionCombo = nullptr;
    QWidget* m_worldRow = nullptr;
    QComboBox* m_worldCombo = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QLabel* m_sizeLabel = nullptr;
    QTreeWidget* m_planTree = nullptr;
    QCheckBox* m_replaceCollisionCheck = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_detailsBtn = nullptr;
    QPushButton* m_recalcBtn = nullptr;
    QPushButton* m_officialBtn = nullptr;
    QPushButton* m_installBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace hiko
