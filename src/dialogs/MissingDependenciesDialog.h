#pragma once

#include "../core/AppState.h"
#include "../core/MissingDependencyService.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTreeWidget>

namespace hiko {

// Native Qt Widgets Missing Dependencies Resolution & Transactional Install Dialog (v0.3.4).
// Reuses MissingDependencyCoordinator -> DependencyResolutionCoordinator -> ContentTransactionService.
// Displays requiring mods, missing dependency IDs/ranges, selected versions, providers, sizes,
// transitive deps, disabled mods to enable, incompatible mods to upgrade (respecting pins),
// optional dependencies (unchecked by default), and honest conflicts / unresolved entries.
class MissingDependenciesDialog : public QDialog {
    Q_OBJECT
public:
    explicit MissingDependenciesDialog(AppState* state,
                                       const QString& targetProfileId,
                                       const QString& singleModRelativePath = QString(),
                                       QWidget* parent = nullptr);
    ~MissingDependenciesDialog() override;

    bool isPlanReady() const { return m_planReady; }
    const MissingDependencyPlan& lastPlan() const { return m_lastPlan; }

private slots:
    void onProgressMessage(const QString& text);
    void onResolutionFinished(const MissingDependencyPlan& plan);
    void onTreeItemChanged(QTreeWidgetItem* item, int column);
    void onRecalculateClicked();
    void onInstallClicked();
    void onTransactionProgress(const QString& label, const DownloadBatchProgress& prog);
    void onTransactionFinished(const ContentTransactionResult& result);

private:
    void startResolution();
    void renderPlanTree();
    QVector<ContentPinRecord> loadProfilePins() const;

    AppState* m_state = nullptr;
    QString m_targetProfileId;
    QString m_singleModRelativePath;

    MissingDependencyCoordinator* m_coordinator = nullptr;
    MissingDependencyPlan m_lastPlan;
    bool m_planReady = false;
    bool m_installing = false;
    bool m_rebuildingTree = false;
    bool m_renderScheduled = false;
    bool m_resolveScheduled = false;

    QSet<QString> m_selectedOptionalKeys;
    QSet<QString> m_allowEnableDisabledKeys;
    QSet<QString> m_allowOverridePinKeys;
    QSet<QString> m_uncheckedLocalEnableRelPaths;

    QLabel* m_summaryLabel = nullptr;
    QLabel* m_sizeLabel = nullptr;
    QTreeWidget* m_planTree = nullptr;
    QCheckBox* m_replaceCollisionCheck = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_recalcBtn = nullptr;
    QPushButton* m_installBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace hiko
