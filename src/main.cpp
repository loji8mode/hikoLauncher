#include "core/AppState.h"
#include "dialogs/CreateInstanceDialog.h"
#include "dialogs/CreateServerWizard.h"
#include "dialogs/InstanceVersionEditorDialog.h"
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
    app.setApplicationVersion("0.2.0-m2");
    app.setOrganizationName("hikoLauncher-dev");
    app.setDesktopFileName("org.hikolauncher.hikoLauncher");

    QCommandLineParser parser;
    parser.setApplicationDescription("hikoLauncher — Native Linux-first Minecraft Launcher (Milestone 2.0)");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption dataDirOpt("data-dir",
                                  "Override isolated data directory root (database, profiles, cache, media).",
                                  "dir");
    QCommandLineOption startupUpdateOpt("preview-startup-update",
                                        "Preview the startup update dialog before opening the main window.");
    QCommandLineOption tourDirOpt("screenshot-tour",
                                  "Capture Milestone 2.0 real workflow screenshots into directory.",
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

            // 1. Clean empty first-startup state (when launched with fresh --data-dir)
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("01_m2_empty_first_start.png");

            // Wait briefly up to 5s for live Mojang version_manifest_v2 fetch to finish
            if (state.versionService().versions().isEmpty()) {
                QEventLoop waitLoop;
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &waitLoop, &QEventLoop::quit);
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::stateChanged, &waitLoop, [&](hiko::MetadataFetchState st) {
                    if (st != hiko::MetadataFetchState::Loading) waitLoop.quit();
                });
                QTimer::singleShot(5000, &waitLoop, &QEventLoop::quit);
                waitLoop.exec();
            }

            // 2. Create Profile dialog populated with REAL Mojang official version metadata
            {
                hiko::CreateInstanceDialog dlg(&state, "", true, &win);
                dlg.show();
                snap("02_m2_create_profile_real_versions.png", &dlg);
                dlg.close();
            }

            // 3. Create real persistent profiles (including 2 using same MC version + custom icon/cover)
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
            const QString id1 = state.addProfile(p1, true);

            hiko::GameProfile p2;
            p2.name = "Sakura Cozy Survival";
            p2.mcVersion = latestRel; // Intentionally same MC version!
            p2.origin = hiko::ProfileOrigin::CustomProfile;
            p2.loader = hiko::LoaderType::Fabric;
            p2.iconKey = "sakura";
            p2.coverKey = "sakura_valley";
            p2.sourceMetadata = "Custom Profile";
            const QString id2 = state.addProfile(p2, false);

            // Duplicate p2 -> verifies real independent duplicate
            const QString id3 = state.duplicateInstance(id2, "Sakura Test Copy");

            // Create a genuine local PNG cover & icon to verify managed media import in GUI
            QTemporaryDir imgTmp;
            if (imgTmp.isValid()) {
                QImage testCover(640, 360, QImage::Format_ARGB32);
                QPainter cp(&testCover);
                cp.fillRect(testCover.rect(), QColor("#1D2A24"));
                cp.setPen(Qt::NoPen);
                cp.setBrush(QColor("#72D6A0"));
                cp.drawRoundedRect(60, 70, 200, 140, 16, 16);
                cp.setBrush(QColor("#E99ABB"));
                cp.drawRoundedRect(290, 110, 260, 150, 16, 16);
                cp.end();
                const QString srcCover = imgTmp.filePath("custom_cover.png");
                testCover.save(srcCover, "PNG");
                const QString managed = hiko::ProfileMediaManager::importCoverImage(state.dataPaths(), id2, srcCover);
                if (!managed.isEmpty()) state.setTargetCover(id2, "", managed);
            }

            // Select p1 on Home, p2 as independent Browse destination!
            state.setSelectedTarget(id1);
            state.setBrowseTargetProfileId(id2);

            win.navigateTo(hiko::MainWindow::PageHome);
            snap("03_m2_home_real_profiles.png");

            // Switch to p2 to verify custom imported local cover image renders crisply
            state.setSelectedTarget(id2);
            snap("04_m2_home_custom_cover.png");

            // Restore p1 as Home launch target while Browse keeps p2 independently
            state.setSelectedTarget(id1);
            win.navigateTo(hiko::MainWindow::PageBrowse);
            snap("05_m2_browse_independent_target.png");

            // Profile Editor on real persistent profile
            {
                hiko::InstanceVersionEditorDialog ed(&state, id2, 0, &win);
                ed.show();
                snap("06_m2_profile_editor_real.png", &ed);
                ed.close();
            }

            // Server Creation Wizard reading real persistent profiles
            {
                hiko::CreateServerWizard wiz(&state, 2, "Sakura Cozy Survival", &win);
                wiz.show();
                snap("07_m2_server_wizard_real_profiles.png", &wiz);
                wiz.close();
            }

            // Settings -> Storage showing real SQLite DB & XDG paths
            win.navigateToSettingsCategory(hiko::SettingsPage::CatStorage);
            snap("08_m2_settings_storage_real.png");

            // Light theme check on Home with real profiles
            const auto origMode = state.settings().themeMode;
            state.settings().themeMode = hiko::ThemeMode::Light;
            state.notifySettingsChanged();
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("09_m2_home_light.png");

            // Restore theme & clean exit
            state.settings().themeMode = origMode;
            state.notifySettingsChanged();
            Q_UNUSED(id3);

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    return app.exec();
}
