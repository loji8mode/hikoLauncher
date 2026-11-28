#pragma once

#include "../core/AppState.h"
#include "../widgets/LogViewerWidget.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>

namespace hiko {

// §31 & §32 Dedicated Local Minecraft Server Management Dialog (10 sections)
class ServerManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit ServerManagerDialog(AppState* state,
                                 const QString& serverId,
                                 int initialTab = 0,
                                 QWidget* parent = nullptr);

private slots:
    void refreshFromState();
    void sendConsoleCommand();

private:
    AppState* m_state = nullptr;
    QString m_serverId;
    QTabWidget* m_tabs = nullptr;

    QLabel* m_statusBadgeLbl = nullptr;
    QLabel* m_metricsLbl = nullptr;
    QLabel* m_addrLbl = nullptr;

    // Console
    QLineEdit* m_consoleSearch = nullptr;
    QCheckBox* m_consoleAutoScroll = nullptr;
    QPlainTextEdit* m_consoleOut = nullptr;
    QLineEdit* m_consoleCmd = nullptr;

    // Players
    QTableWidget* m_playersTable = nullptr;

    // Mods/Plugins
    QTableWidget* m_modsTable = nullptr;

    // Server properties
    QLineEdit* m_motdEdit = nullptr;
    QComboBox* m_diffCombo = nullptr;
    QComboBox* m_gmCombo = nullptr;
    QSpinBox* m_maxPlSpin = nullptr;
    QSpinBox* m_viewDistSpin = nullptr;
    QSpinBox* m_simDistSpin = nullptr;
    QCheckBox* m_onlineModeChk = nullptr;
    QCheckBox* m_whitelistChk = nullptr;
    QCheckBox* m_pvpChk = nullptr;
    QCheckBox* m_flightChk = nullptr;

    // Network (§32)
    QComboBox* m_netModeCombo = nullptr;
    QSpinBox* m_portSpin = nullptr;
    QLineEdit* m_ztNetEdit = nullptr;
    QLabel* m_connAddrDisplay = nullptr;
    QLabel* m_ztStatusLbl = nullptr;

    // Logs
    LogViewerWidget* m_logViewer = nullptr;
};

} // namespace hiko
