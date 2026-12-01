#include "core/AppState.h"
#include "dialogs/ContentDetailDialog.h"
#include "dialogs/CreateInstanceDialog.h"
#include "dialogs/CreateServerWizard.h"
#include "dialogs/InstanceVersionEditorDialog.h"
#include "dialogs/SecondaryManagerDialogs.h"
#include "dialogs/ServerManagerDialog.h"
#include "dialogs/ServerModAnalysisDialog.h"
#include "dialogs/SystemDialogs.h"
#include "dialogs/TemplateEditorDialog.h"
#include "mainwindow/MainWindow.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QTimer>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("hikoLauncher");
    app.setApplicationVersion("0.1.1-gui");
    app.setOrganizationName("hikoLauncher-dev");
    app.setDesktopFileName("org.hikolauncher.hikoLauncher");

    QCommandLineParser parser;
    parser.setApplicationDescription("hikoLauncher — Native Linux-first Minecraft Launcher (Milestone 1.1 GUI Prototype)");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption startupUpdateOpt("preview-startup-update",
                                        "Preview the startup update dialog before opening the main window.");
    QCommandLineOption tourDirOpt("screenshot-tour",
                                  "Capture screenshots of main pages, light theme, dialogs, and responsive sizes into directory.",
                                  "dir");
    parser.addOption(startupUpdateOpt);
    parser.addOption(tourDirOpt);
    parser.process(app);

    hiko::AppState state;
    hiko::ThemeManager themeManager;
    themeManager.applyTheme(&app, state.settings());

    if (parser.isSet(startupUpdateOpt)) {
        hiko::UpdateDialog upd(true);
        upd.exec();
    }

    hiko::MainWindow win(&state, &themeManager);
    win.show();

    if (parser.isSet(tourDirOpt)) {
        const QString outDir = parser.value(tourDirOpt);
        QDir().mkpath(outDir);

        QTimer::singleShot(380, [&]() {
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };

            // 1. All 4 Main Pages in Dark Theme (1366x768)
            win.resize(1366, 768);
            QApplication::processEvents();

            win.navigateTo(hiko::MainWindow::PageHome);
            snap("01_home_dark.png");

            // Select second profile (Create: Engineering Lab) to verify live cover change
            if (state.targets().size() > 1) {
                state.setSelectedTarget(state.targets()[1].id);
                snap("02_home_cover_switch.png");
                state.setSelectedTarget(state.targets()[0].id);
            }

            win.navigateTo(hiko::MainWindow::PageBrowse);
            snap("03_browse_dark.png");

            win.navigateTo(hiko::MainWindow::PageLocalServers);
            snap("04_local_servers_dark.png");

            win.navigateToSettingsCategory(hiko::SettingsPage::CatAccounts);
            snap("05_settings_accounts_dark.png");

            win.navigateToSettingsCategory(hiko::SettingsPage::CatAppearance);
            snap("06_settings_appearance_dark.png");

            // 2. Important Secondary Dialogs
            {
                hiko::CreateInstanceDialog dlg(&state, "", &win);
                dlg.show();
                snap("07_dialog_create_profile.png", &dlg);
                dlg.close();
            }
            {
                hiko::InstanceVersionEditorDialog ed(&state, state.selectedTargetId(), 0, &win);
                ed.show();
                snap("08_dialog_profile_editor.png", &ed);
                ed.close();
            }
            {
                if (!state.contentProjects().isEmpty()) {
                    hiko::ContentDetailDialog cd(state.contentProjects().first(), &state, state.selectedTargetId(), &win);
                    cd.show();
                    snap("09_dialog_content_details.png", &cd);
                    cd.close();
                }
            }
            {
                if (!state.templates().isEmpty()) {
                    hiko::ApplyTemplatePreviewDialog pd(state.templates().first(), &state, state.selectedTargetId(), &win);
                    pd.show();
                    snap("10_dialog_preset_apply.png", &pd);
                    pd.close();
                }
            }
            {
                hiko::CreateServerWizard wiz(&state, 2, "Sakura Survival 1.21.4", &win);
                wiz.show();
                snap("11_dialog_create_server.png", &wiz);
                wiz.close();
            }
            {
                hiko::ServerModImportDialog imp(&state, hiko::ServerModImportDialog::FromProfile, state.selectedTargetId(), &win);
                imp.show();
                snap("12_dialog_server_mod_import.png", &imp);
                imp.close();
            }
            {
                if (!state.servers().isEmpty()) {
                    hiko::ServerManagerDialog sm(&state, state.servers().first().id, 3, &win); // Mods/Plugins tab
                    sm.show();
                    snap("13_dialog_server_editor.png", &sm);
                    sm.close();
                }
            }
            {
                hiko::DownloadsManagerDialog dl(&state, &win);
                dl.show();
                snap("14_dialog_downloads_manager.png", &dl);
                dl.close();
            }

            // 3. Light Theme Verification
            const auto origMode = state.settings().themeMode;
            state.settings().themeMode = hiko::ThemeMode::Light;
            state.notifySettingsChanged();
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("15_home_light.png");
            win.navigateTo(hiko::MainWindow::PageBrowse);
            snap("16_browse_light.png");
            win.navigateTo(hiko::MainWindow::PageLocalServers);
            snap("17_servers_light.png");

            // 4. Restore Dark Theme & Verify Responsive Resolutions
            state.settings().themeMode = origMode;
            state.notifySettingsChanged();
            win.navigateTo(hiko::MainWindow::PageHome);
            win.resize(1280, 720); snap("18_responsive_1280x720.png");
            win.resize(1600, 900); snap("19_responsive_1600x900.png");
            win.resize(1920, 1080); snap("20_responsive_1920x1080.png");

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    return app.exec();
}
