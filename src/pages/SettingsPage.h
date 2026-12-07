#pragma once

#include "../core/AppState.h"
#include <QLabel>
#include <QListWidget>
#include <QStackedWidget>
#include <QTableWidget>
#include <QWidget>

namespace hiko {

// Milestone 1.1 Two-Pane Global Settings Page (§19): 15 categories including inline Accounts
class SettingsPage : public QWidget {
    Q_OBJECT
public:
    enum Category {
        CatGeneral = 0,
        CatAppearance,
        CatLanguage,
        CatAccounts,
        CatMinecraft,
        CatJavaPerf,
        CatContentSources,
        CatDownloads,
        CatLocalServers,
        CatNetwork,
        CatStorage,
        CatBackups,
        CatUpdates,
        CatAdvanced,
        CatAbout
    };

    explicit SettingsPage(AppState* state, QWidget* parent = nullptr);
    void selectCategory(int index);

signals:
    void openDownloadsRequested();
    void openBackupsRequested();
    void openDiagnosticsRequested();
    void openUpdateDialogRequested();

private:
    QWidget* wrapScroll(QWidget* inner);
    void ensureCategoryBuilt(int index);
    QWidget* buildGeneralPage();
    QWidget* buildAppearancePage();
    QWidget* buildLanguagePage();
    QWidget* buildAccountsPage();
    QWidget* buildMinecraftPage();
    QWidget* buildJavaPerfPage();
    QWidget* buildContentSourcesPage();
    QWidget* buildDownloadsPage();
    QWidget* buildLocalServersPage();
    QWidget* buildNetworkPage();
    QWidget* buildStoragePage();
    QWidget* buildBackupsPage();
    QWidget* buildUpdatesPage();
    QWidget* buildAdvancedPage();
    QWidget* buildAboutPage();

    void openAddLocalAccountDialog();
    void openEditLocalAccountDialog(const QString& accountId);
    void rebuildAccountsList();
    void rebuildJavaTable();
    void rebuildProvidersTable();

    AppState* m_state = nullptr;
    QListWidget* m_catList = nullptr;
    QStackedWidget* m_stack = nullptr;
    QStackedWidget* m_accountsStack = nullptr;
    QListWidget* m_accountsList = nullptr;
    QLabel* m_javaStatusLbl = nullptr;
    QTableWidget* m_javaTable = nullptr;
    QTableWidget* m_providersTable = nullptr;
    QVector<bool> m_categoryBuilt;
};

} // namespace hiko
