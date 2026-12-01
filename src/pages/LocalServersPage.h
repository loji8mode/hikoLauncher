#pragma once

#include "../core/AppState.h"
#include "../widgets/ServerResourceGraphWidget.h"

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

// Milestone 1.1 Local Servers Page (§16–§18):
// Top creation controls + Minecraft Server Resource Usage Graph (green CPU, pink RAM)
// + Compact main server list with Start/Stop/Restart/Edit and secondary context menu.
class LocalServersPage : public QWidget {
    Q_OBJECT
public:
    explicit LocalServersPage(AppState* state, QWidget* parent = nullptr);

signals:
    void openServerPolicySettingsRequested();

public slots:
    void rebuildView();
    void openServerManager(const QString& serverId, int initialTab = 0);

private:
    void showServerContextMenu(const QString& serverId, const QPoint& globalPos);

    AppState* m_state = nullptr;
    QLabel* m_policyBadge = nullptr;
    QPushButton* m_stopAllBtn = nullptr;
    ServerResourceGraphWidget* m_graphWidget = nullptr;
    QVBoxLayout* m_listLay = nullptr;
};

} // namespace hiko
