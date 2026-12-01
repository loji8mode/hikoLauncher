#include "core/AppState.h"
#include "dialogs/CreateInstanceDialog.h"
#include "dialogs/CreateServerWizard.h"
#include "dialogs/InstanceVersionEditorDialog.h"
#include "dialogs/JavaInstallDialog.h"
#include "dialogs/SystemDialogs.h"
#include "mainwindow/MainWindow.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"
#include "widgets/ProfileMediaManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QEventLoop>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QTimer>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("hikoLauncher");
    app.setApplicationVersion("0.2.1");
    app.setOrganizationName("hikoLauncher-dev");
    app.setDesktopFileName("org.hikolauncher.hikoLauncher");

    QCommandLineParser parser;
    parser.setApplicationDescription("hikoLauncher — Native Linux-first Minecraft Launcher (Milestone 2.1)");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption dataDirOpt("data-dir",
                                  "Override isolated data directory root (database, profiles, cache, media).",
                                  "dir");
    QCommandLineOption startupUpdateOpt("preview-startup-update",
                                        "Preview the startup update dialog before opening the main window.");
    QCommandLineOption tourDirOpt("screenshot-tour",
                                  "Capture Milestone 2.1 real workflow screenshots into directory.",
                                  "dir");
    parser.addOption(dataDirOpt);
    parser.addOption(startupUpdateOpt);
    parser.addOption(tourDirOpt);
    parser.process(app);

    const QString customDataDir = parser.isSet(dataDirOpt) ? parser.value(dataDirOpt) : QString();
    hiko::AppState state(customDataDir, true);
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

        QTimer::singleShot(450, [&]() {
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };

            win.resize(1366, 768);
            QApplication::processEvents();

            // Wait for background Java discovery & live Mojang manifest fetch (up to 6s)
            if (state.javaService().isScanning() || state.versionService().versions().isEmpty()) {
                QEventLoop waitLoop;
                auto checkDone = [&]() {
                    if (!state.javaService().isScanning() && !state.versionService().versions().isEmpty()) {
                        waitLoop.quit();
                    }
                };
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &waitLoop, [&](int, int) { checkDone(); });
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &waitLoop, checkDone);
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::stateChanged, &waitLoop, [&](hiko::MetadataFetchState st) {
                    if (st != hiko::MetadataFetchState::Loading && !state.javaService().isScanning()) waitLoop.quit();
                });
                QTimer::singleShot(6000, &waitLoop, &QEventLoop::quit);
                waitLoop.exec();
            }

            // 1. Clean empty Accounts state (no fictional accounts seeded) + empty bottom account dock
            win.navigateToSettingsCategory(hiko::SettingsPage::CatAccounts);
            snap("01_m21_accounts_empty.png");

            // 2. Create real persistent local accounts
            const QString acc1 = state.addLocalAccount("Nelyvant", "#72D6A0");
            const QString acc2 = state.addLocalAccount("SakuraBuilder", "#E99ABB");
            state.setActiveAccount(acc1);
            win.navigateToSettingsCategory(hiko::SettingsPage::CatAccounts);
            snap("02_m21_accounts_real.png");

            // 3. Settings -> Java & Performance showing REAL detected Linux Java runtimes + global memory config
            win.navigateToSettingsCategory(hiko::SettingsPage::CatJavaPerf);
            snap("03_m21_java_and_memory_real.png");

            // 4. Verified Eclipse Adoptium Java Install Dialog (shows real queried release metadata & explicit confirmation)
            {
                hiko::JavaInstallDialog jDlg(&state, 17, &win);
                jDlg.show();
                QEventLoop offerLoop;
                QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerReady, &offerLoop, [&](const hiko::JavaInstallOffer&) { offerLoop.quit(); });
                QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerFailed, &offerLoop, [&](const QString&) { offerLoop.quit(); });
                QTimer::singleShot(4500, &offerLoop, &QEventLoop::quit);
                offerLoop.exec();
                snap("04_m21_java_install_dialog.png", &jDlg);
                jDlg.close();
            }

            // 5. Create real profiles (modern release + 1.21.4 + legacy 1.12.2) to demonstrate real Java compatibility
            const QString latestRel = state.versionService().latestRelease().isEmpty()
                                          ? QString("1.21.4")
                                          : state.versionService().latestRelease();

            hiko::GameProfile p1;
            p1.name = "Vanilla " + latestRel;
            p1.mcVersion = latestRel;
            p1.origin = hiko::ProfileOrigin::StandardVersion;
            p1.loader = hiko::LoaderType::Vanilla;
            p1.iconKey = "vanilla";
            p1.coverKey = "vanilla_plains";
            p1.sourceMetadata = "Mojang Official Metadata";
            p1.useGlobalMemory = false;
            p1.minRamMb = 2048;
            p1.maxRamMb = 4096;
            p1.accountOverrideId = acc2;
            const QString id1 = state.addProfile(p1, true);

            hiko::GameProfile p2;
            p2.name = "Classic 1.12.2";
            p2.mcVersion = "1.12.2";
            p2.origin = hiko::ProfileOrigin::CustomProfile;
            p2.loader = hiko::LoaderType::Forge;
            p2.iconKey = "forge";
            p2.coverKey = "classic_forge";
            p2.sourceMetadata = "Custom Profile";
            const QString id2 = state.addProfile(p2, false);

            // Wait briefly for per-version Mojang javaVersion package metadata to cache
            state.versionService().ensureVersionJavaMetadata(latestRel, false);
            {
                QEventLoop pkgLoop;
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionJavaRequirementUpdated,
                                 &pkgLoop, [&](const QString&) { pkgLoop.quit(); });
                QTimer::singleShot(3000, &pkgLoop, &QEventLoop::quit);
                pkgLoop.exec();
            }

            // 6. Home / Play with real active account in bottom dock + real profiles
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("05_m21_home_with_real_account.png");

            // 7. Profile Editor -> Java & Memory tab (section 7) showing real Mojang Java requirement & effective compatible runtime
            {
                hiko::InstanceVersionEditorDialog ed(&state, id1, 7, &win);
                ed.show();
                snap("06_m21_profile_java_memory.png", &ed);
                ed.close();
            }

            // 8. Profile Editor -> Launch Arguments tab (section 8) showing account override & Effective Launch Configuration Summary
            {
                hiko::InstanceVersionEditorDialog ed(&state, id1, 8, &win);
                ed.show();
                snap("07_m21_profile_launch_config.png", &ed);
                ed.close();
            }

            // 9. Settings -> Storage showing SQLite Schema v2 (Healthy)
            win.navigateToSettingsCategory(hiko::SettingsPage::CatStorage);
            snap("08_m21_settings_storage_v2.png");

            // 10. Light Theme verification on Settings -> Java & Performance
            const auto origMode = state.settings().themeMode;
            state.settings().themeMode = hiko::ThemeMode::Light;
            state.notifySettingsChanged();
            win.navigateToSettingsCategory(hiko::SettingsPage::CatJavaPerf);
            snap("09_m21_java_perf_light.png");

            state.settings().themeMode = origMode;
            state.notifySettingsChanged();
            Q_UNUSED(id2);

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    return app.exec();
}
