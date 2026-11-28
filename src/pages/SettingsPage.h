#pragma once

#include "../core/AppState.h"
#include <QListWidget>
#include <QStackedWidget>
#include <QTableWidget>
#include <QWidget>

namespace hiko {

// §20, §26, §27, §32, §33, §39 Complete 14-Category Global Settings Page
class SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(AppState* state, QWidget* parent = nullptr);
    void selectCategory(int index);

signals:
    void openAccountsRequested();
    void openDiagnosticsRequested();
    void openUpdateDialogRequested();

private:
    QWidget* wrapScroll(QWidget* inner);
    QWidget* buildGeneralPage();
    QWidget* buildAppearancePage();
    QWidget* buildMinecraftPage();
    QWidget* buildJavaPerfPage();
    QWidget* buildAccountsPage();
    QWidget* buildContentSourcesPage();
    QWidget* buildDownloadsPage();
    QWidget* buildLocalServersPage();
    QWidget* buildNetworkPage();
    QWidget* buildBackupsPage();
    QWidget* buildUpdatesPage();
    QWidget* buildStoragePage();
    QWidget* buildAdvancedPage();
    QWidget* buildAboutPage();

    void rebuildJavaTable();
    void rebuildProvidersTable();

    AppState* m_state = nullptr;
    QListWidget* m_catList = nullptr;
    QStackedWidget* m_stack = nullptr;
    QTableWidget* m_javaTable = nullptr;
    QTableWidget* m_providersTable = nullptr;
};

} // namespace hiko
