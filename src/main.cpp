#include "core/AppState.h"
#include "dialogs/CreateInstanceDialog.h"
#include "dialogs/InstanceVersionEditorDialog.h"
#include "dialogs/ServerManagerDialog.h"
#include "dialogs/ServerModAnalysisDialog.h"
#include "dialogs/SystemDialogs.h"
#include "mainwindow/MainWindow.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"
#include "widgets/VersionSelectorWidget.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QTimer>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("hikoLauncher");
    app.setApplicationVersion("0.1.0-gui");
    app.setOrganizationName("hikoLauncher-dev");
    app.setDesktopFileName("org.hikolauncher.hikoLauncher");

    QCommandLineParser parser;
    parser.setApplicationDescription("hikoLauncher — Native Linux-first Minecraft Launcher (GUI Foundation)");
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

    // §37 Startup update flow preview (asks before opening full main GUI, then continues seamlessly)
    if (parser.isSet(startupUpdateOpt)) {
        hiko::UpdateDialog upd(true);
        upd.exec();
    }

    hiko::MainWindow win(&state, &themeManager);
    win.show();

    // Automated real-window visual verification tour for Milestone 1 inspection
    if (parser.isSet(tourDirOpt)) {
        const QString outDir = parser.value(tourDirOpt);
        QDir().mkpath(outDir);

        QTimer::singleShot(350, [&]() {
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };

            // Default Dark Theme at 1366x768 (different from constructor size so X11 applies resize cleanly)
            win.resize(1366, 768);
            QApplication::processEvents();
            win.navigateTo(0); snap("01_home_dark.png");
            win.navigateTo(1); snap("02_versions_dark.png");
            win.navigateTo(2); snap("03_instances_dark.png");
            win.navigateTo(3); snap("04_content_browser_dark.png");
            win.navigateTo(4); snap("05_templates_dark.png");
            win.navigateTo(5); snap("06_local_servers_dark.png");
            win.navigateTo(6); snap("07_downloads_tasks_dark.png");
            win.navigateTo(7); snap("08_backups_dark.png");
            win.navigateTo(8);
            win.settingsPage()->selectCategory(5); // Content Sources
            snap("09_settings_providers_dark.png");
            win.settingsPage()->selectCategory(3); // Java & Performance
            snap("10_settings_java_dark.png");

            // Secondary Dialogs (real rendered widgets)
            {
                hiko::VersionSelectorPopup pop(&state, &win);
                pop.show();
                snap("11_dialog_version_selector.png", &pop);
                pop.close();
            }
            {
                hiko::InstanceVersionEditorDialog ed(&state, state.selectedTargetId(), 1, &win); // Mods tab
                ed.show();
                snap("12_dialog_instance_editor_mods.png", &ed);
                ed.close();
            }
            {
                if (!state.servers().isEmpty()) {
                    hiko::ServerManagerDialog sm(&state, state.servers().first().id, 1, &win); // Console tab
                    sm.show();
                    snap("13_dialog_server_manager_console.png", &sm);
                    sm.close();
                }
            }
            {
                hiko::ServerModAnalysisDialog ma("Sakura Survival 1.21.4", &win);
                ma.show();
                snap("14_dialog_server_mod_analysis.png", &ma);
                ma.close();
            }

            // Light Theme Verification
            const auto origMode = state.settings().themeMode;
            state.settings().themeMode = hiko::ThemeMode::Light;
            state.notifySettingsChanged();
            win.navigateTo(0);
            snap("15_home_light.png");
            win.navigateTo(5);
            snap("16_servers_light.png");

            // Restore Dark Theme & test responsive resolutions (§43: 1280x720, 1366x768, 1600x900, 1920x1080)
            state.settings().themeMode = origMode;
            state.notifySettingsChanged();
            win.navigateTo(0);
            win.resize(1280, 720); snap("17_responsive_1280x720.png");
            win.resize(1366, 768); snap("18_responsive_1366x768.png");
            win.resize(1600, 900); snap("19_responsive_1600x900.png");
            win.resize(1920, 1080); snap("20_responsive_1920x1080.png");

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    return app.exec();
}
