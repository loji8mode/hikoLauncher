#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTextEdit>

namespace hiko {

// Close-window dialog with local server impact notice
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

// Server Start Refusal / Insufficient Resources Dialog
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

// Global Logs & Diagnostics Dialog
class DiagnosticsDialog : public QDialog {
    Q_OBJECT
public:
    explicit DiagnosticsDialog(AppState* state, QWidget* parent = nullptr);
};

} // namespace hiko
