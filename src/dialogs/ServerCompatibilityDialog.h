#pragma once

#include "../core/AppState.h"
#include "../core/ServerCompatibilityService.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>

namespace hiko {

// Native Qt Widgets dialog for analyzing an existing dedicated server's mod compatibility
// and executing a user-confirmed transactional repair plan (Milestone 4.1C, §14).
class ServerCompatibilityDialog : public QDialog {
    Q_OBJECT
public:
    explicit ServerCompatibilityDialog(AppState* state,
                                       const QString& serverId,
                                       QWidget* parent = nullptr);

    bool isAnalysisReady() const { return m_ready; }
    bool changesApplied() const { return m_changesApplied; }
    const ExistingServerAuditReport& auditReport() const { return m_audit; }

private:
    void startAudit();
    void populateUiFromAudit();
    void applyConfirmedRepairs();

    AppState* m_state = nullptr;
    QString m_serverId;
    bool m_ready = false;
    bool m_changesApplied = false;

    QLabel* m_summaryLbl = nullptr;
    QLabel* m_lockWarnLbl = nullptr;
    QProgressBar* m_progBar = nullptr;
    QLabel* m_progLbl = nullptr;
    QTableWidget* m_modsTable = nullptr;
    QListWidget* m_repairsList = nullptr;
    QLabel* m_unresolvedLbl = nullptr;
    QPushButton* m_reanalyzeBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;

    ServerModClassificationCoordinator* m_coord = nullptr;
    MissingDependencyCoordinator* m_depCoord = nullptr;
    ProfileClassificationReport m_clsReport;
    MissingDependencyPlan m_depPlan;
    ExistingServerAuditReport m_audit;
};

// Native Qt Widgets advisory diagnostic dialog comparing a client profile vs a local dedicated server (§15).
class ClientServerCompatDialog : public QDialog {
    Q_OBJECT
public:
    explicit ClientServerCompatDialog(AppState* state,
                                      const QString& serverId,
                                      const QString& initialProfileId = QString(),
                                      QWidget* parent = nullptr);

    bool isReady() const { return m_ready; }
    const ClientServerCompatReport& report() const { return m_report; }

private:
    void runComparison();
    void populateComparison();

    AppState* m_state = nullptr;
    QString m_serverId;
    bool m_ready = false;

    QComboBox* m_profileCombo = nullptr;
    QLabel* m_disclaimerLbl = nullptr;
    QLabel* m_summaryLbl = nullptr;
    QProgressBar* m_progBar = nullptr;
    QTableWidget* m_table = nullptr;
    QPushButton* m_refreshBtn = nullptr;

    ServerModClassificationCoordinator* m_clientCoord = nullptr;
    ServerModClassificationCoordinator* m_serverCoord = nullptr;
    ProfileClassificationReport m_clientCls;
    ProfileClassificationReport m_serverCls;
    bool m_clientDone = false;
    bool m_serverDone = false;
    ClientServerCompatReport m_report;
};

} // namespace hiko
