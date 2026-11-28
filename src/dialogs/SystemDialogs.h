#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTextEdit>
#include <QTimer>

namespace hiko {

// §37 Startup & Manual Update Visual Flow Dialog (Mock - no executable replacement)
class UpdateDialog : public QDialog {
    Q_OBJECT
public:
    explicit UpdateDialog(bool startupMode, QWidget* parent = nullptr);

private slots:
    void startMockUpdate();
    void simulateFailure();

private:
    bool m_startupMode = false;
    QLabel* m_stageLabel = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_updateBtn = nullptr;
    QPushButton* m_failTestBtn = nullptr;
    QPushButton* m_skipBtn = nullptr;
    QTimer m_timer;
    int m_step = 0;
};

// §34 Close-window dialog with local server impact notice
class CloseBehaviorDialog : public QDialog {
    Q_OBJECT
public:
    enum ResultChoice {
        CancelChoice = 0,
        KeepBackgroundChoice = 1,
        CloseCompletelyChoice = 2
    };

    explicit CloseBehaviorDialog(int runningServers, bool trayAvailable, QWidget* parent = nullptr);
    ResultChoice choice() const { return m_choice; }
    bool rememberChoice() const { return m_rememberCheck && m_rememberCheck->isChecked(); }

private:
    ResultChoice m_choice = CancelChoice;
    QCheckBox* m_rememberCheck = nullptr;
};

// §33 Server Start Refusal / Insufficient Resources Dialog
class ResourceRefusalDialog : public QDialog {
    Q_OBJECT
public:
    explicit ResourceRefusalDialog(const QString& serverName,
                                   const QString& reason,
                                   const SystemProbeInfo& sys,
                                   int runningServers,
                                   int runningRamMb,
                                   QWidget* parent = nullptr);
signals:
    void openPolicySettingsRequested();
};

// §36 Backup Restore Preview & Create Backup Dialogs
class BackupRestoreDialog : public QDialog {
    Q_OBJECT
public:
    explicit BackupRestoreDialog(const BackupItem& backup, QWidget* parent = nullptr);
};

class CreateBackupDialog : public QDialog {
    Q_OBJECT
public:
    explicit CreateBackupDialog(AppState* state, const QString& defaultTarget = QString(), QWidget* parent = nullptr);
    BackupItem createdBackup() const { return m_result; }

private:
    AppState* m_state = nullptr;
    QComboBox* m_typeCombo = nullptr;
    QComboBox* m_targetCombo = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_notesEdit = nullptr;
    BackupItem m_result;
};

// §38 Global Logs & Diagnostics Dialog
class DiagnosticsDialog : public QDialog {
    Q_OBJECT
public:
    explicit DiagnosticsDialog(AppState* state, QWidget* parent = nullptr);
};

} // namespace hiko
