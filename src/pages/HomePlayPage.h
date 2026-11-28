#pragma once

#include "../core/AppState.h"
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

class HomePlayPage : public QWidget {
    Q_OBJECT
public:
    explicit HomePlayPage(AppState* state, QWidget* parent = nullptr);

signals:
    void navigateRequested(int pageIndex);
    void openServerManagerRequested(const QString& serverId, int tabIndex);
    void openDiagnosticsRequested();
    void openAccountsRequested();

public slots:
    void refreshAll();

private:
    AppState* m_state = nullptr;

    // Selected target hero
    QLabel* m_heroIcon = nullptr;
    QLabel* m_heroTitle = nullptr;
    QLabel* m_heroMeta = nullptr;
    QLabel* m_heroSpecs = nullptr;
    QLabel* m_heroStatusBadge = nullptr;
    QLabel* m_heroTypeBadge = nullptr;

    // Status / Launch feedback strip
    QFrame* m_launchStrip = nullptr;
    QLabel* m_launchMsg = nullptr;
    QProgressBar* m_launchBar = nullptr;
    QPushButton* m_cancelLaunchBtn = nullptr;
    QPushButton* m_stopGameBtn = nullptr;
    QPushButton* m_viewLogsInlineBtn = nullptr;

    // Dashboard containers
    QVBoxLayout* m_quickTargetsLay = nullptr;
    QVBoxLayout* m_serversSnapLay = nullptr;
    QLabel* m_sysSnapLbl = nullptr;
    QProgressBar* m_ramSnapBar = nullptr;

    // Bottom Launch Dock (TLauncher-inspired workflow)
    QComboBox* m_accountCombo = nullptr;
    QPushButton* m_selectorBtn = nullptr;
    QPushButton* m_editDockBtn = nullptr;
    QPushButton* m_playBtn = nullptr;
};

} // namespace hiko
