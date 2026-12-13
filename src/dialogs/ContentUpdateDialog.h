#pragma once

#include "../core/AppState.h"
#include "../core/DependencyResolver.h"

#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTextBrowser>
#include <QTreeWidget>

namespace hiko {

// Unified Individual & Bulk Compatible Content Update Preview Dialog (§14 & §15).
// Resolves all selected updates together through DependencyResolutionCoordinator
// and applies changes transactionally through ContentTransactionService.
class ContentUpdateDialog : public QDialog {
    Q_OBJECT
public:
    // If singleRelativePath is non-empty, opens focused on updating that single item;
    // otherwise opens in Bulk Update All mode for the entire profile report.
    explicit ContentUpdateDialog(AppState* state,
                                 const QString& profileId,
                                 const ProfileUpdateReport& report,
                                 const QString& singleRelativePath = QString(),
                                 QWidget* parent = nullptr);
    ~ContentUpdateDialog() override;

    bool isPlanResolved() const { return m_planResolved; }
    const DependencyResolutionResult& lastResolution() const { return m_lastResolution; }

private slots:
    void onItemCheckChanged(QTreeWidgetItem* item, int column);
    void onCurrentItemChanged(QTreeWidgetItem* current, QTreeWidgetItem* previous);
    void onRecalculateClicked();
    void onResolutionProgress(const QString& text);
    void onResolutionFinished(const DependencyResolutionResult& result);
    void onApplyClicked();
    void onTransactionProgress(const QString& label, const DownloadBatchProgress& prog);
    void onTransactionFinished(const ContentTransactionResult& result);

private:
    void populateUpdateTree();
    void recalculateCombinedPlan();
    QVector<ContentUpdateEntry> selectedEntries() const;

    AppState* m_state = nullptr;
    QString m_profileId;
    ProfileUpdateReport m_report;
    QString m_singleRelativePath;

    DependencyResolutionCoordinator* m_coordinator = nullptr;
    DependencyResolutionResult m_lastResolution;
    bool m_planResolved = false;
    bool m_applying = false;
    bool m_rebuilding = false;
    bool m_recalcScheduled = false;

    QSet<QString> m_selectedRelPaths;
    QHash<QString, ContentUpdateEntry> m_entryByRelPath;

    QLabel* m_summaryLbl = nullptr;
    QLabel* m_sizeLbl = nullptr;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_planSummaryLbl = nullptr;
    QTextBrowser* m_changelogView = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLbl = nullptr;
    QPushButton* m_recalcBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace hiko
