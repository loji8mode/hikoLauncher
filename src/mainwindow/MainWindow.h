#pragma once

#include "../core/AppState.h"
#include "../theme/ThemeManager.h"
#include "../widgets/TrayManager.h"

#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QStackedWidget>
#include <QVector>

namespace hiko {

class HomePlayPage;
class VersionsPage;
class InstancesPage;
class ContentBrowserPage;
class TemplatesPage;
class LocalServersPage;
class DownloadsTasksPage;
class BackupsPage;
class SettingsPage;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(AppState* state, ThemeManager* themeManager, QWidget* parent = nullptr);

    void navigateTo(int index);
    SettingsPage* settingsPage() const { return m_settingsPage; }
    LocalServersPage* localServersPage() const { return m_serversPage; }

    void openAccountManager();
    void openDiagnostics();
    void openUpdatePreview(bool startupMode = false);
    void forceCloseWithoutPrompt();

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void refreshTopAndSidebar();
    void refreshNavIcons();

private:
    AppState* m_state = nullptr;
    ThemeManager* m_theme = nullptr;
    TrayManager* m_tray = nullptr;
    bool m_forceExit = false;

    QLabel* m_pageTitleLbl = nullptr;
    QLabel* m_pageSubtitleLbl = nullptr;
    QPushButton* m_offlineBtn = nullptr;
    QPushButton* m_serversPillBtn = nullptr;
    QPushButton* m_tasksPillBtn = nullptr;
    QPushButton* m_themeToggleBtn = nullptr;

    QVector<QPushButton*> m_navButtons;
    QStringList m_navKeys;
    QStringList m_pageTitles;
    QStringList m_pageSubtitles;

    QPushButton* m_sidebarAccountBtn = nullptr;
    QStackedWidget* m_stack = nullptr;

    HomePlayPage* m_homePage = nullptr;
    VersionsPage* m_versionsPage = nullptr;
    InstancesPage* m_instancesPage = nullptr;
    ContentBrowserPage* m_contentPage = nullptr;
    TemplatesPage* m_templatesPage = nullptr;
    LocalServersPage* m_serversPage = nullptr;
    DownloadsTasksPage* m_downloadsPage = nullptr;
    BackupsPage* m_backupsPage = nullptr;
    SettingsPage* m_settingsPage = nullptr;
};

} // namespace hiko
