#pragma once

#include "../core/AppState.h"

#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>
#include <QTimer>

namespace hiko {

// Native Linux / KohikoDE system tray integration using QSystemTrayIcon (Milestone 4.0A, §§4-8, §25).
class TrayManager : public QObject {
    Q_OBJECT
public:
    explicit TrayManager(AppState* state, QObject* parent = nullptr);
    ~TrayManager() override;

    // True if the desktop environment currently exposes a usable system tray.
    bool isSystemTrayAvailable() const;
    // True if tray integration is enabled in settings AND a desktop tray is available AND icon is active.
    bool isActive() const;
    // Backward-compatible alias used by existing callers.
    bool isAvailable() const { return isActive(); }

    QString diagnosticStatusText() const;
    QMenu* contextMenu() const { return m_menu; }

    void setMainWindowVisible(bool visible);
    void applyPreferences(const TrayPreferences& prefs);
    void refreshState();
    void showAutoHideNotice(const QString& profileName);
    void showBackgroundNotice();

signals:
    void openLauncherRequested();
    void hideToTrayRequested();
    void openServersPageRequested();
    void openServerManagerRequested(const QString& serverId);
    void openDownloadsRequested();
    void openGameLogsRequested(const QString& profileId);
    void availabilityChanged(bool available);
    void quitRequested();

private slots:
    void rebuildMenu();
    void updateToolTip();
    void checkAvailability();

private:
    void ensureTrayCreated();
    void destroyTray();

    AppState* m_state = nullptr;
    QSystemTrayIcon* m_tray = nullptr;
    QMenu* m_menu = nullptr;
    QTimer m_availabilityTimer;
    bool m_enabled = true;
    bool m_lastKnownAvailable = false;
    bool m_mainWindowVisible = true;
    int m_availabilityRetries = 0;
};

} // namespace hiko
