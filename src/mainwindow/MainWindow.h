#pragma once

#include "../core/AppState.h"
#include "../theme/ThemeManager.h"
#include "../widgets/TrayManager.h"

#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QVector>

namespace hiko {

class HomePlayPage;
class ContentBrowserPage;
class LocalServersPage;
class SettingsPage;
class DownloadsManagerDialog;

// Milestone 1.1 Main Window (§4):
// 1. Permanent Left Sidebar (ONLY 4 tabs: Home / Play, Browse, Local Servers, Settings)
// 2. Central Content Stack (those 4 pages)
// 3. Persistent Compact Bottom Launch Panel (Clickable Account -> Settings->Accounts,
//    Selected Profile + Launch Status, Downloads Indicator, Play Button)
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum NavPage {
        PageHome = 0,
        PageBrowse = 1,
        PageLocalServers = 2,
        PageSettings = 3
    };

    explicit MainWindow(AppState* state, ThemeManager* themeManager, QWidget* parent = nullptr);

    void navigateTo(int index);
    void navigateToSettingsCategory(int categoryIndex);
    SettingsPage* settingsPage();
    ContentBrowserPage* browsePage();
    LocalServersPage* localServersPage();
    TrayManager* trayManager() const { return m_tray; }
    TrayVisibilityPolicy& trayPolicy() { return m_trayPolicy; }
    const TrayVisibilityPolicy& trayPolicy() const { return m_trayPolicy; }

    void openDownloadsManager();
    void openBackupManager();
    void openDiagnostics();
    void openUpdatePreview(bool startupMode = false);
    void setSuppressModalPopups(bool suppress) { m_suppressModalPopups = suppress; }
    void forceCloseWithoutPrompt();
    void hideToTray(bool autoHiddenByGame, const QString& profileName = QString());
    void restoreFromTray(bool activate = true);
    void requestQuitWithConfirmation();

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;

private slots:
    void refreshChrome();
    void refreshNavIcons();
    void syncTraySettings();

private:
    bool confirmShutdownIfActive(const QString& actionTitle,
                                 bool allowHideToTrayOption,
                                 bool* choseHideToTray = nullptr,
                                 bool* keepBackgroundServersOut = nullptr);

    AppState* m_state = nullptr;
    ThemeManager* m_theme = nullptr;
    TrayManager* m_tray = nullptr;
    TrayVisibilityPolicy m_trayPolicy;
    bool m_forceExit = false;
    bool m_chromeDirtyWhileHidden = false;
    bool m_ignoreNextMinimizeEvent = false;
    QByteArray m_savedGeometry;
    bool m_wasMaximized = false;

    // Left Sidebar (4 permanent items only)
    QVector<QPushButton*> m_navButtons;
    QStringList m_navKeys;

    // Central Pages
    QStackedWidget* m_stack = nullptr;
    HomePlayPage* m_homePage = nullptr;
    ContentBrowserPage* m_browsePage = nullptr;
    LocalServersPage* m_serversPage = nullptr;
    SettingsPage* m_settingsPage = nullptr;

    // Bottom Launch Panel
    QPushButton* m_accountBtn = nullptr;
    QLabel* m_profileIconLbl = nullptr;
    QLabel* m_profileNameLbl = nullptr;
    QLabel* m_profileMetaLbl = nullptr;
    QProgressBar* m_launchBar = nullptr;
    QPushButton* m_cancelLaunchBtn = nullptr;
    QPushButton* m_downloadsBtn = nullptr;
    QPushButton* m_playBtn = nullptr;
    QPointer<DownloadsManagerDialog> m_downloadsDialog;
    bool m_suppressModalPopups = false;
};

} // namespace hiko
