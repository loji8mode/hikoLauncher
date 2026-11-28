#pragma once

#include "../core/AppState.h"
#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

namespace hiko {

class TrayManager : public QObject {
    Q_OBJECT
public:
    explicit TrayManager(AppState* state, QObject* parent = nullptr);
    bool isAvailable() const;
    void show();
    void showBackgroundNotice();

signals:
    void openLauncherRequested();
    void openServersPageRequested();
    void openServerManagerRequested(const QString& serverId);
    void exitRequested();

private slots:
    void rebuildMenu();

private:
    AppState* m_state = nullptr;
    QSystemTrayIcon* m_tray = nullptr;
    QMenu* m_menu = nullptr;
};

} // namespace hiko
