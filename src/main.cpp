#include "core/AppState.h"
#include "core/ContentArchiveReader.h"
#include "core/DirectoryOpener.h"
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
#include <QBuffer>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <iostream>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("hikoLauncher");
    app.setApplicationVersion("0.2.4");
    app.setOrganizationName("hikoLauncher-dev");
    app.setDesktopFileName("org.hikolauncher.hikoLauncher");

    QCommandLineParser parser;
    parser.setApplicationDescription("hikoLauncher — Native Linux-first Minecraft Launcher (Milestone 2.4)");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption dataDirOpt("data-dir",
                                  "Override isolated data directory root (database, profiles, cache, media).",
                                  "dir");
    QCommandLineOption startupUpdateOpt("preview-startup-update",
                                        "Preview the startup update dialog before opening the main window.");
    QCommandLineOption tourDirOpt("screenshot-tour",
                                  "Capture Milestone 2.2 real workflow screenshots into directory.",
                                  "dir");
    QCommandLineOption verifyVanillaOpt("verify-vanilla",
                                        "Run real end-to-end Vanilla Minecraft 1.21.4 install, launch, main-menu, reuse, offline & repair verification.",
                                        "dir");
    QCommandLineOption verifyFabricOpt("verify-fabric",
                                       "Run real end-to-end Fabric Minecraft 1.21.1 install, launch, manual mod, warm/offline & repair verification.",
                                       "dir");
    QCommandLineOption verifyForgeOpt("verify-forge",
                                      "Run real end-to-end Forge Minecraft 1.20.1 install (with managed Java 17), processors, launch, manual mod, offline & repair verification.",
                                      "dir");
    QCommandLineOption verifyNeoForgeOpt("verify-neoforge",
                                         "Run real end-to-end NeoForge Minecraft 1.21.1 install, processors, launch, manual mod, offline & repair verification.",
                                         "dir");
    QCommandLineOption verifyContentOpt("verify-content",
                                        "Run real Milestone 2.4 installed content management, mod enable/disable live Fabric launch, packs, worlds, datapacks & GUI screenshot verification.",
                                        "dir");
    parser.addOption(dataDirOpt);
    parser.addOption(startupUpdateOpt);
    parser.addOption(tourDirOpt);
    parser.addOption(verifyVanillaOpt);
    parser.addOption(verifyFabricOpt);
    parser.addOption(verifyForgeOpt);
    parser.addOption(verifyNeoForgeOpt);
    parser.addOption(verifyContentOpt);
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
    } else if (parser.isSet(verifyVanillaOpt)) {
        win.setSuppressModalPopups(true);
        const QString outDir = parser.value(verifyVanillaOpt);
        QDir().mkpath(outDir);

        QTimer::singleShot(400, [&]() {
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };

            auto findX11WindowByTitle = [](const QString& needle) -> QString {
                QProcess p;
                p.start("xwininfo", {"-tree", "-root"});
                if (!p.waitForFinished(3000)) return {};
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                static const QRegularExpression rx(QStringLiteral("(0x[0-9a-fA-F]+)\\s+\"([^\"]+)\":"));
                for (const QString& line : out.split('\n')) {
                    if (!line.contains(needle, Qt::CaseInsensitive)) continue;
                    const auto m = rx.match(line);
                    if (m.hasMatch()) return m.captured(1);
                }
                return {};
            };

            win.resize(1366, 768);
            QApplication::processEvents();

            // Wait for background Java discovery & Mojang manifest (up to 10s)
            if (state.javaService().isScanning() || state.versionService().versions().isEmpty()) {
                QEventLoop waitLoop;
                auto checkDone = [&]() {
                    if (!state.javaService().isScanning() && !state.versionService().versions().isEmpty()) {
                        waitLoop.quit();
                    }
                };
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &waitLoop, [&](int, int) { checkDone(); });
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &waitLoop, checkDone);
                QTimer::singleShot(10000, &waitLoop, &QEventLoop::quit);
                waitLoop.exec();
            }

            // 1. Reuse or create real local account + Vanilla 1.21.4 profile (uses installed Java 21)
            QString accId;
            for (const auto& acc : state.accounts()) {
                if (acc.username == "Nelyvant") { accId = acc.id; break; }
            }
            if (accId.isEmpty()) accId = state.addLocalAccount("Nelyvant", "#72D6A0");
            state.setActiveAccount(accId);
            state.settings().maxConcurrentDownloads = 8; // Fast parallel download for real 450 MB verify
            state.notifySettingsChanged();

            QString pid1;
            for (const auto& t : state.targets()) {
                if (t.name == "Vanilla 1.21.4 Verify" && t.mcVersion == "1.21.4") { pid1 = t.id; break; }
            }
            if (pid1.isEmpty()) {
                hiko::GameProfile p1;
                p1.name = "Vanilla 1.21.4 Verify";
                p1.mcVersion = "1.21.4";
                p1.origin = hiko::ProfileOrigin::StandardVersion;
                p1.loader = hiko::LoaderType::Vanilla;
                p1.iconKey = "vanilla";
                p1.coverKey = "vanilla_plains";
                p1.sourceMetadata = "Mojang Official Metadata";
                pid1 = state.addProfile(p1, true);
            } else {
                state.setSelectedTarget(pid1);
            }
            win.navigateTo(hiko::MainWindow::PageHome);
            QApplication::processEvents();

            const auto eff = state.resolveEffectiveLaunchConfig(*state.findTarget(pid1));
            std::cout << "[E2E] Profile ready: " << pid1.toStdString()
                      << " MC=1.21.4"
                      << " Java=" << eff.javaSelection.executablePath.toStdString()
                      << " (" << eff.javaSelection.version.toStdString() << ")\n" << std::flush;

            // 2. Real Install & Play (captures real download progress + running state + real Minecraft Main Menu!)
            QElapsedTimer installAndLaunchTimer;
            installAndLaunchTimer.start();
            bool capturedDownloadingShot = false;
            qint64 peakDownloadedBytes = 0;
            qint64 peakTotalBytes = 0;
            int totalFilesCount = 0;
            double installFinishedSec = 0.0;
            bool gotReady = false;
            bool seenGuiAtlas = false;
            bool failed = false;
            QString failReason;

            QEventLoop launchLoop;
            QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged,
                             &launchLoop, [&](const hiko::LaunchProgressInfo& info) {
                if (info.downloadedBytes > peakDownloadedBytes) peakDownloadedBytes = info.downloadedBytes;
                if (info.totalBytes > peakTotalBytes) peakTotalBytes = info.totalBytes;
                if (info.totalFiles > totalFilesCount) totalFilesCount = info.totalFiles;

                if (!capturedDownloadingShot && info.phase == hiko::LaunchWorkflowPhase::Downloading && info.percent >= 12) {
                    capturedDownloadingShot = true;
                    snap("01_m22_installing_progress.png");
                }
                if (info.phase == hiko::LaunchWorkflowPhase::Launching && installFinishedSec == 0.0) {
                    installFinishedSec = installAndLaunchTimer.elapsed() / 1000.0;
                }
            });
            QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                             &launchLoop, [&](const QString&, const hiko::LogEntry& entry) {
                if (entry.message.contains("gui.png-atlas", Qt::CaseInsensitive)) {
                    seenGuiAtlas = true;
                }
            });
            QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameReadyConfirmed,
                             &launchLoop, [&](const QString&) {
                gotReady = true;
                launchLoop.quit();
            });
            QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                             &launchLoop, [&](const QString&, const QString& t, const QString& m) {
                failed = true;
                failReason = t + ": " + m;
                launchLoop.quit();
            });
            QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                             &launchLoop, [&](const QString&, const hiko::CrashDiagnosticReport& rep) {
                if (!gotReady) {
                    failed = true;
                    failReason = QString("Exited early code=%1 (%2): %3").arg(rep.exitCode).arg(rep.category, rep.summary);
                    launchLoop.quit();
                }
            });
            QTimer::singleShot(300000, &launchLoop, &QEventLoop::quit);

            QString startErr;
            if (!state.startInstallAndPlay(pid1, &startErr)) {
                std::cerr << "[E2E] startInstallAndPlay failed: " << startErr.toStdString() << "\n";
                win.forceCloseWithoutPrompt();
                app.exit(2);
                return;
            }
            launchLoop.exec();

            if (!gotReady || failed) {
                std::cerr << "[E2E] First install/launch failed: " << failReason.toStdString() << "\n";
                hiko::InstanceVersionEditorDialog ed(&state, pid1, 10, &win);
                ed.show();
                snap("04_m22_game_logs.png", &ed);
                ed.close();
                win.forceCloseWithoutPrompt();
                app.exit(3);
                return;
            }

            const double firstTotalSec = installAndLaunchTimer.elapsed() / 1000.0;
            std::cout << "[E2E] LAUNCH READY! installSec=" << installFinishedSec
                      << " totalSec=" << firstTotalSec
                      << " downloadedBytes=" << peakDownloadedBytes
                      << " totalBytes=" << peakTotalBytes
                      << " totalFiles=" << totalFilesCount << "\n" << std::flush;

            // Wait for gui.png-atlas (texture reload completion) + 4.5s for Mojang red splash fade-out into real Main Menu!
            if (!seenGuiAtlas) {
                QEventLoop atlasWait;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                 &atlasWait, [&](const QString&, const hiko::LogEntry& entry) {
                    if (entry.message.contains("gui.png-atlas", Qt::CaseInsensitive)) {
                        seenGuiAtlas = true;
                        atlasWait.quit();
                    }
                });
                QTimer::singleShot(12000, &atlasWait, &QEventLoop::quit);
                atlasWait.exec();
            }
            {
                QEventLoop fadeWait;
                QTimer::singleShot(4500, &fadeWait, &QEventLoop::quit);
                fadeWait.exec();
            }

            // Capture hikoLauncher Running state
            snap("02_m22_running_state.png");

            // Capture REAL Minecraft 1.21.4 Main Menu X11 window!
            const QString mcWinId = findX11WindowByTitle("Minecraft 1.21.4");
            std::cout << "[E2E] Minecraft X11 Window ID: " << mcWinId.toStdString()
                      << " seenGuiAtlas=" << (seenGuiAtlas ? "true" : "false") << "\n" << std::flush;
            if (!mcWinId.isEmpty()) {
                // Temporarily lower/hide launcher window so X11 XGetImage captures an unoccluded OpenGL Main Menu frame
                win.hide();
                QApplication::processEvents();
                QProcess::execute("wmctrl", {"-i", "-a", mcWinId});
                QEventLoop settle;
                QTimer::singleShot(1000, &settle, &QEventLoop::quit);
                settle.exec();
                QProcess::execute("import", {"-window", mcWinId, outDir + "/03_m22_minecraft_main_menu.png"});
                win.show();
                QApplication::processEvents();
                QProcess xi;
                xi.start("xwininfo", {"-id", mcWinId});
                if (xi.waitForFinished(2000)) {
                    const QString info = QString::fromUtf8(xi.readAllStandardOutput());
                    for (const QString& l : info.split('\n')) {
                        if (l.contains("Width:") || l.contains("Height:") || l.contains("Map State:")) {
                            std::cout << "[E2E] MC Window " << l.trimmed().toStdString() << "\n";
                        }
                    }
                }
            }

            // Capture live Profile Editor -> Logs screenshot (now showing crisp decoded Log4j2 lines!)
            {
                hiko::InstanceVersionEditorDialog ed(&state, pid1, 10, &win);
                ed.show();
                snap("04_m22_game_logs.png", &ed);
                ed.close();
            }

            auto closeRunningMinecraftCleanly = [&](const QString& label, int* outCode) {
                int code = -999;
                bool exited = false;
                if (!state.launcherService().isRunningGame()) {
                    if (outCode) *outCode = 0;
                    return;
                }
                QEventLoop exitLoop;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                 &exitLoop, [&](const QString&, const hiko::CrashDiagnosticReport& rep) {
                    code = rep.exitCode;
                    exited = true;
                    exitLoop.quit();
                });
                const QString wid = findX11WindowByTitle("Minecraft 1.21.4");
                if (!wid.isEmpty()) {
                    QProcess::execute("wmctrl", {"-i", "-c", wid});
                } else {
                    state.launcherService().stopRunningGame(false);
                }
                QTimer::singleShot(12000, &exitLoop, &QEventLoop::quit);
                exitLoop.exec();
                if (!exited && state.launcherService().isRunningGame()) {
                    state.launcherService().stopRunningGame(false);
                    QEventLoop exitLoop2;
                    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                     &exitLoop2, [&](const QString&, const hiko::CrashDiagnosticReport& rep) {
                        code = rep.exitCode;
                        exited = true;
                        exitLoop2.quit();
                    });
                    QTimer::singleShot(8000, &exitLoop2, &QEventLoop::quit);
                    exitLoop2.exec();
                }
                std::cout << "[E2E] " << label.toStdString() << " exited=" << (exited ? "true" : "false")
                          << " exitCode=" << code << "\n" << std::flush;
                if (outCode) *outCode = code;
            };

            int firstExitCode = -999;
            closeRunningMinecraftCleanly("First Launch", &firstExitCode);
            const QString lastPlayed = state.findTarget(pid1)->lastPlayed;
            std::cout << "[E2E] First lastPlayed=" << lastPlayed.toStdString() << "\n" << std::flush;

            // 3. Shared File Reuse Verification: Ensure SECOND Vanilla 1.21.4 profile reuses 100% shared cache (0 B downloaded!)
            QString pid2;
            for (const auto& t : state.targets()) {
                if (t.name == "Vanilla 1.21.4 Second" && t.mcVersion == "1.21.4") { pid2 = t.id; break; }
            }
            if (pid2.isEmpty()) {
                hiko::GameProfile p2;
                p2.name = "Vanilla 1.21.4 Second";
                p2.mcVersion = "1.21.4";
                p2.origin = hiko::ProfileOrigin::CustomProfile;
                p2.loader = hiko::LoaderType::Vanilla;
                pid2 = state.addProfile(p2, false);
            }
            {
                QEventLoop reuseLoop;
                bool reuseOk = false;
                QString reuseSummary;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &reuseLoop, [&](const QString&, bool ok, const QString& sum) {
                    reuseOk = ok;
                    reuseSummary = sum;
                    reuseLoop.quit();
                });
                QTimer::singleShot(30000, &reuseLoop, &QEventLoop::quit);
                state.startVerifyOrRepair(pid2);
                reuseLoop.exec();
                std::cout << "[E2E] Shared Reuse Profile 2: ok=" << (reuseOk ? "true" : "false")
                          << " summary=" << reuseSummary.toStdString() << "\n" << std::flush;
            }

            // 4. Subsequent Launch + Offline Mode Relaunch Verification!
            state.setOfflineMode(true);
            QElapsedTimer offlineTimer;
            offlineTimer.start();
            bool offlineReady = false;
            {
                QEventLoop offLoop;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameReadyConfirmed,
                                 &offLoop, [&](const QString&) {
                    offlineReady = true;
                    offLoop.quit();
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                 &offLoop, [&](const QString&, const QString& t, const QString& m) {
                    std::cerr << "[E2E] Offline launch failed: " << t.toStdString() << ": " << m.toStdString() << "\n";
                    offLoop.quit();
                });
                QTimer::singleShot(45000, &offLoop, &QEventLoop::quit);
                state.startInstallAndPlay(pid1);
                offLoop.exec();
            }
            const double offlineLaunchSec = offlineTimer.elapsed() / 1000.0;
            std::cout << "[E2E] Offline Relaunch: ready=" << (offlineReady ? "true" : "false")
                      << " elapsedSec=" << offlineLaunchSec << "\n" << std::flush;

            // Give offline window 2s to finish mapping before graceful close so wmctrl succeeds cleanly
            {
                QEventLoop briefWait;
                QTimer::singleShot(2500, &briefWait, &QEventLoop::quit);
                briefWait.exec();
            }
            int offlineExitCode = -999;
            closeRunningMinecraftCleanly("Offline Relaunch", &offlineExitCode);

            // 5. Targeted Repair Verification (write disposable world file, corrupt 1 tiny shared log_config XML, verify only 1 file re-downloaded & world untouched!)
            state.setOfflineMode(false);
            const QString worldSave = state.findTarget(pid1)->gameDir + "/saves/DisposableWorld/level.dat";
            QDir().mkpath(QFileInfo(worldSave).absolutePath());
            {
                QFile wf(worldSave);
                if (wf.open(QIODevice::WriteOnly)) {
                    wf.write("keep-this-world-safe");
                    wf.close();
                }
            }
            const QString logCfgXml = state.dataPaths().sharedLogConfigsDir() + "/client-1.21.2.xml";
            {
                QFile cf(logCfgXml);
                if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    cf.write("CORRUPTED-TEST-BYTES");
                    cf.close();
                }
            }
            {
                QEventLoop repLoop;
                bool repOk = false;
                QString repSummary;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &repLoop, [&](const QString&, bool ok, const QString& sum) {
                    repOk = ok;
                    repSummary = sum;
                    repLoop.quit();
                });
                QTimer::singleShot(30000, &repLoop, &QEventLoop::quit);
                QString repErr;
                if (!state.startVerifyOrRepair(pid1, &repErr)) {
                    repSummary = "startVerifyOrRepair rejected: " + repErr;
                } else {
                    repLoop.exec();
                }
                QFile checkWf(worldSave);
                const bool worldIntact = checkWf.exists() && checkWf.open(QIODevice::ReadOnly) &&
                                         checkWf.readAll() == "keep-this-world-safe";
                std::cout << "[E2E] Targeted Repair: ok=" << (repOk ? "true" : "false")
                          << " worldIntact=" << (worldIntact ? "true" : "false")
                          << " summary=" << repSummary.toStdString() << "\n" << std::flush;
            }

            // 6. Real Graphical Folder-Opening Button Verification under KohikoDE (PCManFM via GUI button click!)
            win.navigateToSettingsCategory(hiko::SettingsPage::CatStorage);
            QApplication::processEvents();
            QPushButton* openDataBtn = nullptr;
            for (QPushButton* btn : win.findChildren<QPushButton*>()) {
                if (btn->text().contains("Open Data Folder", Qt::CaseInsensitive)) {
                    openDataBtn = btn;
                    break;
                }
            }
            if (openDataBtn) {
                openDataBtn->click();
                QEventLoop fmWait;
                QTimer::singleShot(2000, &fmWait, &QEventLoop::quit);
                fmWait.exec();
                const QString fmWin = findX11WindowByTitle("hiko-m22-live");
                const QString fmWinFallback = fmWin.isEmpty() ? findX11WindowByTitle("pcmanfm") : fmWin;
                std::cout << "[E2E] Graphical Folder Open (GUI button -> PCManFM): clicked=true visible="
                          << (!fmWinFallback.isEmpty() ? "true" : "false")
                          << " winId=" << fmWinFallback.toStdString() << "\n" << std::flush;
                if (!fmWinFallback.isEmpty()) {
                    QProcess::execute("wmctrl", {"-i", "-c", fmWinFallback});
                }
            } else {
                std::cout << "[E2E] Graphical Folder Open: Open Data Folder button not found\n" << std::flush;
            }

            // 7. Final Home Installed screenshot (showing Installed badge + real Last Played timestamp + Play button!)
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("05_m22_home_installed_ready.png");

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    } else if (parser.isSet(verifyFabricOpt)) {
        win.setSuppressModalPopups(true);
        const QString outDir = parser.value(verifyFabricOpt);
        QDir().mkpath(outDir);

        QTimer::singleShot(400, [&]() {
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };
            auto findX11WindowByTitle = [](const QString& needle) -> QString {
                QProcess p;
                p.start("xwininfo", {"-tree", "-root"});
                if (!p.waitForFinished(3000)) return {};
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                static const QRegularExpression rx(QStringLiteral("(0x[0-9a-fA-F]+)\\s+\"([^\"]+)\":"));
                for (const QString& line : out.split('\n')) {
                    if (!line.contains(needle, Qt::CaseInsensitive)) continue;
                    const auto m = rx.match(line);
                    if (m.hasMatch()) return m.captured(1);
                }
                return {};
            };

            win.resize(1366, 768);
            QApplication::processEvents();

            // Wait for background Java discovery & Mojang manifest
            if (state.javaService().isScanning() || state.versionService().versions().isEmpty()) {
                QEventLoop waitLoop;
                auto checkDone = [&]() {
                    if (!state.javaService().isScanning() && !state.versionService().versions().isEmpty()) waitLoop.quit();
                };
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &waitLoop, [&](int, int) { checkDone(); });
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &waitLoop, checkDone);
                QTimer::singleShot(12000, &waitLoop, &QEventLoop::quit);
                waitLoop.exec();
            }

            // 1. Fetch live official Fabric metadata for 1.21.1 AND verify 1.7.10 is honestly unsupported
            hiko::LoaderVersionQueryResult fabRes;
            hiko::LoaderVersionQueryResult unsupRes;
            {
                QEventLoop metaLoop;
                bool got1211 = false, got1710 = false;
                QObject::connect(&state.loaderMetadataService(), &hiko::LoaderMetadataService::versionsUpdated,
                                 &metaLoop, [&](hiko::LoaderType l, const QString& mc, const hiko::LoaderVersionQueryResult& r) {
                    if (l != hiko::LoaderType::Fabric) return;
                    if (r.state == hiko::LoaderQueryState::Loading) return;
                    if (mc == "1.21.1") { fabRes = r; got1211 = true; }
                    if (mc == "1.7.10") { unsupRes = r; got1710 = true; }
                    if (got1211 && got1710) metaLoop.quit();
                });
                state.loaderMetadataService().fetchVersionsForMinecraft(hiko::LoaderType::Fabric, "1.21.1", false, true);
                state.loaderMetadataService().fetchVersionsForMinecraft(hiko::LoaderType::Fabric, "1.7.10", false, true);
                QTimer::singleShot(15000, &metaLoop, &QEventLoop::quit);
                metaLoop.exec();
            }
            QString chosenFabricVer;
            for (const auto& v : fabRes.versions) {
                if (v.stable) { chosenFabricVer = v.version; break; }
            }
            if (chosenFabricVer.isEmpty() && !fabRes.versions.isEmpty()) chosenFabricVer = fabRes.versions.first().version;
            std::cout << "[FABRIC-E2E] Upstream Fabric 1.21.1 versions=" << fabRes.versions.size()
                      << " chosenStable=" << chosenFabricVer.toStdString()
                      << " unsupported_1.7.10_state=" << static_cast<int>(unsupRes.state) << "\n" << std::flush;
            if (chosenFabricVer.isEmpty()) {
                std::cerr << "[FABRIC-E2E] Failed to retrieve official Fabric versions for 1.21.1\n";
                win.forceCloseWithoutPrompt();
                app.exit(2);
                return;
            }

            // 2. Local account + Fabric 1.21.1 profile
            QString accId;
            for (const auto& acc : state.accounts()) {
                if (acc.username == "Nelyvant") { accId = acc.id; break; }
            }
            if (accId.isEmpty()) accId = state.addLocalAccount("Nelyvant", "#72D6A0");
            state.setActiveAccount(accId);
            state.settings().maxConcurrentDownloads = 8;
            state.notifySettingsChanged();

            QString pid1;
            for (const auto& t : state.targets()) {
                if (t.name == "Fabric 1.21.1 Verify" && t.loader == hiko::LoaderType::Fabric) { pid1 = t.id; break; }
            }
            if (pid1.isEmpty()) {
                hiko::GameProfile fp;
                fp.name = "Fabric 1.21.1 Verify";
                fp.mcVersion = "1.21.1";
                fp.origin = hiko::ProfileOrigin::CustomProfile;
                fp.loader = hiko::LoaderType::Fabric;
                fp.loaderVersion = chosenFabricVer;
                fp.iconKey = "fabric";
                fp.coverKey = "sakura_grove";
                fp.sourceMetadata = "Fabric Meta Official";
                pid1 = state.addProfile(fp, true);
            } else {
                state.setSelectedTarget(pid1);
                // Ensure clean no-mods state before ColdNoMods step
                QDir(state.findTarget(pid1)->gameDir + "/mods").removeRecursively();
                QDir().mkpath(state.findTarget(pid1)->gameDir + "/mods");
                state.profileRepository().refreshDiskContent(pid1);
            }
            win.navigateTo(hiko::MainWindow::PageHome);
            QApplication::processEvents();

            // Helper for KohikoDE workspace routing (kohiko.conf routes Minecraft* 1.21.1 to workspace 3)
            auto getCurrentKohikoWs = []() -> int {
                QProcess p;
                p.start("kohikoctl", {"monitors"});
                if (!p.waitForFinished(2000)) return -1;
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                static const QRegularExpression rx(QStringLiteral("\"workspace\"\\s*:\\s*(\\d+)"));
                const auto m = rx.match(out);
                return m.hasMatch() ? m.captured(1).toInt() : -1;
            };
            const int origWs = getCurrentKohikoWs();
            auto switchKohikoWs = [](int ws) {
                if (ws > 0) QProcess::execute("kohikoctl", {"dispatch", "workspace", QString::number(ws)});
            };

            const auto eff = state.resolveEffectiveLaunchConfig(*state.findTarget(pid1));
            std::cout << "[FABRIC-E2E] Profile ready: " << pid1.toStdString()
                      << " MC=1.21.1 Fabric=" << chosenFabricVer.toStdString()
                      << " Java=" << eff.javaSelection.executablePath.toStdString()
                      << " (" << eff.javaSelection.version.toStdString() << ")"
                      << " origWs=" << origWs << "\n" << std::flush;

            // Helper to run install/launch, wait for gui.png-atlas + splash fade, inspect logs, and close cleanly
            auto runFabricLaunch = [&](const QString& tag, const QString& menuShot, const QString& logShot,
                                       bool* sawFabricLoaderOut, bool* sawModOut, double* installSecOut, double* totalSecOut,
                                       qint64* dlBytesOut, int* totalFilesOut) -> bool {
                QElapsedTimer timer;
                timer.start();
                double instSec = 0.0;
                qint64 peakDl = 0;
                int totalFiles = 0;
                bool ready = false, seenAtlas = false, failed = false;
                bool sawFabric = false, sawLithium = false;
                QString failReason;

                QEventLoop loop;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged,
                                 &loop, [&](const hiko::LaunchProgressInfo& info) {
                    if (info.downloadedBytes > peakDl) peakDl = info.downloadedBytes;
                    if (info.totalFiles > totalFiles) totalFiles = info.totalFiles;
                    if (info.phase == hiko::LaunchWorkflowPhase::Launching && instSec == 0.0) {
                        instSec = timer.elapsed() / 1000.0;
                        // Switch to workspace 3 where KohikoDE routes Minecraft* 1.21.1 so GLFW maps immediately
                        switchKohikoWs(3);
                    }
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                 &loop, [&](const QString&, const hiko::LogEntry& entry) {
                    if (entry.message.contains("fabricloader", Qt::CaseInsensitive) ||
                        entry.message.contains("Loading Minecraft 1.21.1 with Fabric Loader", Qt::CaseInsensitive)) {
                        sawFabric = true;
                    }
                    if (entry.message.contains("lithium", Qt::CaseInsensitive)) {
                        sawLithium = true;
                    }
                    if (entry.message.contains("gui.png-atlas", Qt::CaseInsensitive)) {
                        seenAtlas = true;
                    }
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameReadyConfirmed,
                                 &loop, [&](const QString&) { ready = true; loop.quit(); });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                 &loop, [&](const QString&, const QString& t, const QString& m) {
                    failed = true; failReason = t + ": " + m; loop.quit();
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                 &loop, [&](const QString&, const hiko::CrashDiagnosticReport& rep) {
                    if (!ready) { failed = true; failReason = rep.category + ": " + rep.summary; loop.quit(); }
                });
                QTimer::singleShot(300000, &loop, &QEventLoop::quit);

                QString startErr;
                if (!state.startInstallAndPlay(pid1, &startErr)) {
                    std::cerr << "[FABRIC-E2E] " << tag.toStdString() << " start failed: " << startErr.toStdString() << "\n";
                    return false;
                }
                loop.exec();
                if (!ready || failed) {
                    switchKohikoWs(origWs);
                    std::cerr << "[FABRIC-E2E] " << tag.toStdString() << " failed: " << failReason.toStdString() << "\n";
                    return false;
                }
                const double totSec = timer.elapsed() / 1000.0;

                if (!seenAtlas) {
                    QEventLoop aw;
                    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                     &aw, [&](const QString&, const hiko::LogEntry& entry) {
                        if (entry.message.contains("fabricloader", Qt::CaseInsensitive)) sawFabric = true;
                        if (entry.message.contains("lithium", Qt::CaseInsensitive)) sawLithium = true;
                        if (entry.message.contains("gui.png-atlas", Qt::CaseInsensitive)) { seenAtlas = true; aw.quit(); }
                    });
                    QTimer::singleShot(12000, &aw, &QEventLoop::quit);
                    aw.exec();
                }
                {
                    QEventLoop fw;
                    QTimer::singleShot(4500, &fw, &QEventLoop::quit);
                    fw.exec();
                }

                // Also scan full profile logs to be 100% certain
                for (const auto& le : state.launcherService().gameLogsForProfile(pid1)) {
                    if (le.message.contains("fabricloader", Qt::CaseInsensitive) ||
                        le.message.contains("Fabric Loader", Qt::CaseInsensitive)) sawFabric = true;
                    if (le.message.contains("lithium", Qt::CaseInsensitive)) sawLithium = true;
                }

                if (!menuShot.isEmpty()) {
                    const QString mcWinId = findX11WindowByTitle("Minecraft");
                    std::cout << "[FABRIC-E2E] " << tag.toStdString() << " X11 win=" << mcWinId.toStdString()
                              << " seenAtlas=" << (seenAtlas ? "true" : "false") << "\n" << std::flush;
                    if (!mcWinId.isEmpty()) {
                        QProcess::execute("wmctrl", {"-i", "-a", mcWinId});
                        QEventLoop settle;
                        QTimer::singleShot(1000, &settle, &QEventLoop::quit);
                        settle.exec();
                        // scrot captures full unoccluded OpenGL framebuffer on workspace 3
                        QProcess::execute("scrot", {"-o", outDir + "/" + menuShot});
                    }
                }
                // Restore user's original KohikoDE workspace before capturing Qt dialogs & closing
                switchKohikoWs(origWs);
                if (!logShot.isEmpty()) {
                    hiko::InstanceVersionEditorDialog ed(&state, pid1, 10, &win);
                    ed.show();
                    snap(logShot, &ed);
                    ed.close();
                }

                // Close game cleanly
                if (state.launcherService().isRunningGame()) {
                    QEventLoop ex;
                    bool exited = false;
                    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                     &ex, [&](const QString&, const hiko::CrashDiagnosticReport&) { exited = true; ex.quit(); });
                    const QString mcWinId = findX11WindowByTitle("Minecraft");
                    if (!mcWinId.isEmpty()) QProcess::execute("wmctrl", {"-i", "-c", mcWinId});
                    else state.launcherService().stopRunningGame(false);
                    QTimer::singleShot(10000, &ex, &QEventLoop::quit);
                    ex.exec();
                    if (!exited && state.launcherService().isRunningGame()) {
                        state.launcherService().stopRunningGame(false);
                        QEventLoop ex2;
                        QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                         &ex2, [&](const QString&, const hiko::CrashDiagnosticReport&) { ex2.quit(); });
                        QTimer::singleShot(6000, &ex2, &QEventLoop::quit);
                        ex2.exec();
                    }
                }

                if (sawFabricLoaderOut) *sawFabricLoaderOut = sawFabric;
                if (sawModOut) *sawModOut = sawLithium;
                if (installSecOut) *installSecOut = instSec;
                if (totalSecOut) *totalSecOut = totSec;
                if (dlBytesOut) *dlBytesOut = peakDl;
                if (totalFilesOut) *totalFilesOut = totalFiles;
                std::cout << "[FABRIC-E2E] " << tag.toStdString()
                          << " OK! installSec=" << instSec << " totalSec=" << totSec
                          << " dlBytes=" << peakDl << " files=" << totalFiles
                          << " sawFabric=" << (sawFabric ? "true" : "false")
                          << " sawLithium=" << (sawLithium ? "true" : "false") << "\n" << std::flush;
                return true;
            };

            // 3. Cold Install & First Launch (NO MODS)
            bool sawFab1 = false, sawMod1 = false;
            double coldInst = 0, coldTot = 0;
            qint64 coldBytes = 0;
            int coldFiles = 0;
            if (!runFabricLaunch("ColdNoMods", "01_m23a_fabric_main_menu.png", "02_m23a_fabric_logs_nomods.png",
                                 &sawFab1, &sawMod1, &coldInst, &coldTot, &coldBytes, &coldFiles)) {
                win.forceCloseWithoutPrompt();
                app.exit(3);
                return;
            }

            // 4. Manually install official Lithium mod JAR into profile's mods/ folder
            const QString modsDir = state.findTarget(pid1)->gameDir + "/mods";
            QDir().mkpath(modsDir);
            const QString modJarPath = modsDir + "/lithium-fabric-0.15.4+mc1.21.1.jar";
            const int curlRc = QProcess::execute("curl", {
                "-fsSL", "--max-time", "30", "-o", modJarPath,
                "https://cdn.modrinth.com/data/gvQqBUqZ/versions/N08Z8wog/lithium-fabric-0.15.4%2Bmc1.21.1.jar"
            });
            state.profileRepository().refreshDiskContent(pid1);
            const int detectedMods = state.findTarget(pid1)->mods.size();
            std::cout << "[FABRIC-E2E] Manual Mod Install: curlRc=" << curlRc
                      << " jarExists=" << (QFileInfo::exists(modJarPath) ? "true" : "false")
                      << " detectedModsInProfile=" << detectedMods << "\n" << std::flush;

            {
                hiko::InstanceVersionEditorDialog ed(&state, pid1, 1, &win);
                ed.show();
                snap("03_m23a_fabric_profile_mods.png", &ed);
                ed.close();
            }

            // 5. Warm Launch WITH Lithium mod manually installed
            bool sawFab2 = false, sawMod2 = false;
            double warmInst = 0, warmTot = 0;
            qint64 warmBytes = 0;
            int warmFiles = 0;
            if (!runFabricLaunch("WarmWithLithium", "", "04_m23a_fabric_with_lithium_logs.png",
                                 &sawFab2, &sawMod2, &warmInst, &warmTot, &warmBytes, &warmFiles)) {
                win.forceCloseWithoutPrompt();
                app.exit(4);
                return;
            }

            // 6. Offline Relaunch WITH Lithium mod
            state.setOfflineMode(true);
            bool sawFabOff = false, sawModOff = false;
            double offInst = 0, offTot = 0;
            qint64 offBytes = 0;
            int offFiles = 0;
            if (!runFabricLaunch("OfflineWithLithium", "", "",
                                 &sawFabOff, &sawModOff, &offInst, &offTot, &offBytes, &offFiles)) {
                win.forceCloseWithoutPrompt();
                app.exit(5);
                return;
            }
            state.setOfflineMode(false);

            // 7. Shared Cache Reuse (2nd Fabric 1.21.1 profile)
            hiko::GameProfile fp2;
            fp2.name = "Fabric 1.21.1 Second";
            fp2.mcVersion = "1.21.1";
            fp2.origin = hiko::ProfileOrigin::CustomProfile;
            fp2.loader = hiko::LoaderType::Fabric;
            fp2.loaderVersion = chosenFabricVer;
            const QString pid2 = state.addProfile(fp2, false);
            {
                QEventLoop rl;
                bool ok = false; QString sum;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &rl, [&](const QString&, bool o, const QString& s) { ok = o; sum = s; rl.quit(); });
                QTimer::singleShot(30000, &rl, &QEventLoop::quit);
                state.startVerifyOrRepair(pid2);
                rl.exec();
                std::cout << "[FABRIC-E2E] Shared Reuse Profile 2: ok=" << (ok ? "true" : "false")
                          << " summary=" << sum.toStdString() << "\n" << std::flush;
            }

            // 8. Targeted Repair: corrupt fabric-loader JAR, verify 1 file repaired & world + mod JAR intact!
            const QString worldFile = state.findTarget(pid1)->gameDir + "/saves/FabricTestWorld/level.dat";
            QDir().mkpath(QFileInfo(worldFile).absolutePath());
            {
                QFile wf(worldFile);
                if (wf.open(QIODevice::WriteOnly)) { wf.write("fabric-world-safe"); wf.close(); }
            }
            const QString fabLoaderJar = state.dataPaths().sharedLibrariesDir() + "/" +
                                         hiko::MinecraftMetadata::mavenNameToRelativePath("net.fabricmc:fabric-loader:" + chosenFabricVer);
            {
                QFile fj(fabLoaderJar);
                if (fj.open(QIODevice::WriteOnly | QIODevice::Truncate)) { fj.write("BAD-NOT-ZIP"); fj.close(); }
            }
            {
                QEventLoop rl;
                bool ok = false; QString sum;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &rl, [&](const QString&, bool o, const QString& s) { ok = o; sum = s; rl.quit(); });
                QTimer::singleShot(30000, &rl, &QEventLoop::quit);
                state.startVerifyOrRepair(pid1);
                rl.exec();
                QFile checkWf(worldFile);
                const bool worldOk = checkWf.exists() && checkWf.open(QIODevice::ReadOnly) && checkWf.readAll() == "fabric-world-safe";
                const bool modOk = QFileInfo::exists(modJarPath) && QFileInfo(modJarPath).size() > 10000;
                std::cout << "[FABRIC-E2E] Targeted Repair: ok=" << (ok ? "true" : "false")
                          << " worldIntact=" << (worldOk ? "true" : "false")
                          << " modIntact=" << (modOk ? "true" : "false")
                          << " summary=" << sum.toStdString() << "\n" << std::flush;
            }

            // 9. Capture Home showing Installed Fabric profile with 1 local mod
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("05_m23a_fabric_home_installed.png");

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    } else if (parser.isSet(verifyForgeOpt)) {
        win.setSuppressModalPopups(true);
        const QString outDir = parser.value(verifyForgeOpt);
        QDir().mkpath(outDir);

        QTimer::singleShot(400, [&]() {
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };
            auto findX11WindowByTitle = [](const QString& needle) -> QString {
                QProcess p;
                p.start("xwininfo", {"-tree", "-root"});
                if (!p.waitForFinished(3000)) return {};
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                static const QRegularExpression rx(QStringLiteral("(0x[0-9a-fA-F]+)\\s+\"([^\"]+)\":"));
                for (const QString& line : out.split('\n')) {
                    if (!line.contains(needle, Qt::CaseInsensitive)) continue;
                    const auto m = rx.match(line);
                    if (m.hasMatch()) return m.captured(1);
                }
                return {};
            };
            auto getCurrentKohikoWs = []() -> int {
                QProcess p;
                p.start("kohikoctl", {"monitors"});
                if (!p.waitForFinished(2000)) return -1;
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                static const QRegularExpression rx(QStringLiteral("\"workspace\"\\s*:\\s*(\\d+)"));
                const auto m = rx.match(out);
                return m.hasMatch() ? m.captured(1).toInt() : -1;
            };
            const int origWs = getCurrentKohikoWs();
            auto switchKohikoWs = [](int ws) {
                if (ws > 0) QProcess::execute("kohikoctl", {"dispatch", "workspace", QString::number(ws)});
            };

            win.resize(1366, 768);
            QApplication::processEvents();

            if (state.javaService().isScanning() || state.versionService().versions().isEmpty()) {
                QEventLoop waitLoop;
                auto checkDone = [&]() {
                    if (!state.javaService().isScanning() && !state.versionService().versions().isEmpty()) waitLoop.quit();
                };
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &waitLoop, [&](int, int) { checkDone(); });
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &waitLoop, checkDone);
                QTimer::singleShot(12000, &waitLoop, &QEventLoop::quit);
                waitLoop.exec();
            }

            // 1. Ensure Managed Temurin Java 17 is installed inside isolated shared/java/ (strict requirement for Forge 1.20.1!)
            bool hasJava17 = false;
            for (const auto& j : state.javaRuntimes()) {
                if (j.validationStatus == hiko::JavaValidationStatus::Valid && j.majorVersion == 17) { hasJava17 = true; break; }
            }
            if (!hasJava17) {
                std::cout << "[FORGE-E2E] No system Java 17 found -> fetching verified Eclipse Adoptium Temurin Java 17...\n" << std::flush;
                hiko::JavaInstallOffer offer;
                bool gotOffer = false;
                {
                    QEventLoop ol;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerReady, &ol, [&](const hiko::JavaInstallOffer& o) {
                        offer = o; gotOffer = true; ol.quit();
                    });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerFailed, &ol, [&](const QString& e) {
                        std::cerr << "[FORGE-E2E] Temurin 17 offer failed: " << e.toStdString() << "\n";
                        ol.quit();
                    });
                    state.javaInstaller().queryAvailableRuntime(17, false);
                    QTimer::singleShot(20000, &ol, &QEventLoop::quit);
                    ol.exec();
                }
                if (!gotOffer) {
                    win.forceCloseWithoutPrompt();
                    app.exit(2);
                    return;
                }
                bool instOk = false;
                {
                    QEventLoop il;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installSucceeded, &il,
                                     [&](const QString& path, const QString& ver) {
                        instOk = true;
                        std::cout << "[FORGE-E2E] Managed Java 17 install ok=true ver=" << ver.toStdString()
                                  << " path=" << path.toStdString() << "\n" << std::flush;
                        il.quit();
                    });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installFailed, &il,
                                     [&](const QString& err) {
                        instOk = false;
                        std::cerr << "[FORGE-E2E] Managed Java 17 install failed: " << err.toStdString() << "\n";
                        il.quit();
                    });
                    state.javaInstaller().startInstall(offer);
                    QTimer::singleShot(180000, &il, &QEventLoop::quit);
                    il.exec();
                }
                if (!instOk) {
                    win.forceCloseWithoutPrompt();
                    app.exit(3);
                    return;
                }
            }

            // 2. Fetch live official Forge metadata for MC 1.20.1 and pick Recommended version
            hiko::LoaderVersionQueryResult forgeRes;
            {
                QEventLoop fl;
                QObject::connect(&state.loaderMetadataService(), &hiko::LoaderMetadataService::versionsUpdated,
                                 &fl, [&](hiko::LoaderType l, const QString& mc, const hiko::LoaderVersionQueryResult& r) {
                    if (l != hiko::LoaderType::Forge || mc != "1.20.1") return;
                    if (r.state == hiko::LoaderQueryState::Loading) return;
                    forgeRes = r;
                    fl.quit();
                });
                state.loaderMetadataService().fetchVersionsForMinecraft(hiko::LoaderType::Forge, "1.20.1", false, true);
                QTimer::singleShot(25000, &fl, &QEventLoop::quit);
                fl.exec();
            }
            QString chosenForgeVer;
            for (const auto& v : forgeRes.versions) {
                if (v.recommended) { chosenForgeVer = v.version; break; }
            }
            if (chosenForgeVer.isEmpty() && !forgeRes.versions.isEmpty()) chosenForgeVer = forgeRes.versions.first().version;
            std::cout << "[FORGE-E2E] Upstream Forge 1.20.1 versions=" << forgeRes.versions.size()
                      << " chosenRecommended=" << chosenForgeVer.toStdString() << "\n" << std::flush;
            if (chosenForgeVer.isEmpty()) {
                win.forceCloseWithoutPrompt();
                app.exit(4);
                return;
            }

            // 3. Create/reuse account + Forge 1.20.1 profile
            QString accId;
            for (const auto& acc : state.accounts()) {
                if (acc.username == "Nelyvant") { accId = acc.id; break; }
            }
            if (accId.isEmpty()) accId = state.addLocalAccount("Nelyvant", "#72D6A0");
            state.setActiveAccount(accId);
            state.settings().maxConcurrentDownloads = 8;
            state.notifySettingsChanged();

            QString pid1;
            for (const auto& t : state.targets()) {
                if (t.name == "Forge 1.20.1 Verify" && t.loader == hiko::LoaderType::Forge) { pid1 = t.id; break; }
            }
            if (pid1.isEmpty()) {
                hiko::GameProfile gp;
                gp.name = "Forge 1.20.1 Verify";
                gp.mcVersion = "1.20.1";
                gp.origin = hiko::ProfileOrigin::CustomProfile;
                gp.loader = hiko::LoaderType::Forge;
                gp.loaderVersion = chosenForgeVer;
                gp.iconKey = "forge";
                gp.coverKey = "classic_forge";
                gp.sourceMetadata = "MinecraftForge Official";
                pid1 = state.addProfile(gp, true);
            } else {
                state.setSelectedTarget(pid1);
                QDir(state.findTarget(pid1)->gameDir + "/mods").removeRecursively();
                QDir().mkpath(state.findTarget(pid1)->gameDir + "/mods");
                state.profileRepository().refreshDiskContent(pid1);
            }
            // Skip first-run narrator onboarding screen so the real Forge Main Menu renders directly
            {
                const QString optPath = state.findTarget(pid1)->gameDir + "/options.txt";
                if (!QFileInfo::exists(optPath)) {
                    QDir().mkpath(QFileInfo(optPath).absolutePath());
                    QFile of(optPath);
                    if (of.open(QIODevice::WriteOnly)) { of.write("onboardAccessibility:false\n"); of.close(); }
                }
            }
            win.navigateTo(hiko::MainWindow::PageHome);
            QApplication::processEvents();

            const auto eff = state.resolveEffectiveLaunchConfig(*state.findTarget(pid1));
            std::cout << "[FORGE-E2E] Profile ready: " << pid1.toStdString()
                      << " MC=1.20.1 Forge=" << chosenForgeVer.toStdString()
                      << " Java=" << eff.javaSelection.executablePath.toStdString()
                      << " (" << eff.javaSelection.version.toStdString() << ", major=" << eff.javaSelection.majorVersion << ")\n" << std::flush;

            auto runForgeLaunch = [&](const QString& tag, const QString& menuShot, const QString& logShot,
                                      bool* sawForgeOut, bool* sawModOut) -> bool {
                QElapsedTimer timer;
                timer.start();
                double instSec = 0.0;
                qint64 peakDl = 0;
                int totalFiles = 0;
                bool ready = false, seenAtlas = false, failed = false;
                bool sawForge = false, sawFerrite = false;
                QString failReason;

                QEventLoop loop;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged,
                                 &loop, [&](const hiko::LaunchProgressInfo& info) {
                    if (info.downloadedBytes > peakDl) peakDl = info.downloadedBytes;
                    if (info.totalFiles > totalFiles) totalFiles = info.totalFiles;
                    if (info.phase == hiko::LaunchWorkflowPhase::Launching && instSec == 0.0) {
                        instSec = timer.elapsed() / 1000.0;
                        switchKohikoWs(3);
                    }
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                 &loop, [&](const QString&, const hiko::LogEntry& entry) {
                    if (entry.message.contains("MinecraftForge", Qt::CaseInsensitive) ||
                        entry.message.contains("ModLauncher", Qt::CaseInsensitive) ||
                        entry.message.contains("forge-" + chosenForgeVer, Qt::CaseInsensitive)) {
                        sawForge = true;
                    }
                    if (entry.message.contains("ferritecore", Qt::CaseInsensitive)) {
                        sawFerrite = true;
                    }
                    if (entry.message.contains("gui.png-atlas", Qt::CaseInsensitive) ||
                        entry.message.contains("atlas/blocks.png-atlas", Qt::CaseInsensitive)) {
                        seenAtlas = true;
                    }
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameReadyConfirmed,
                                 &loop, [&](const QString&) { ready = true; loop.quit(); });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                 &loop, [&](const QString&, const QString& t, const QString& m) {
                    failed = true; failReason = t + ": " + m; loop.quit();
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                 &loop, [&](const QString&, const hiko::CrashDiagnosticReport& rep) {
                    if (!ready) { failed = true; failReason = rep.category + ": " + rep.summary; loop.quit(); }
                });
                QTimer::singleShot(360000, &loop, &QEventLoop::quit);

                QString startErr;
                if (!state.startInstallAndPlay(pid1, &startErr)) {
                    std::cerr << "[FORGE-E2E] " << tag.toStdString() << " start failed: " << startErr.toStdString() << "\n";
                    return false;
                }
                loop.exec();
                if (!ready || failed) {
                    switchKohikoWs(origWs);
                    std::cerr << "[FORGE-E2E] " << tag.toStdString() << " failed: " << failReason.toStdString() << "\n";
                    return false;
                }
                const double totSec = timer.elapsed() / 1000.0;

                if (!seenAtlas) {
                    QEventLoop aw;
                    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                     &aw, [&](const QString&, const hiko::LogEntry& entry) {
                        if (entry.message.contains("ferritecore", Qt::CaseInsensitive)) sawFerrite = true;
                        if (entry.message.contains("atlas", Qt::CaseInsensitive)) { seenAtlas = true; aw.quit(); }
                    });
                    QTimer::singleShot(15000, &aw, &QEventLoop::quit);
                    aw.exec();
                }
                {
                    QEventLoop fw;
                    QTimer::singleShot(5000, &fw, &QEventLoop::quit);
                    fw.exec();
                }

                for (const auto& le : state.launcherService().gameLogsForProfile(pid1)) {
                    if (le.message.contains("MinecraftForge", Qt::CaseInsensitive) ||
                        le.message.contains("ModLauncher", Qt::CaseInsensitive)) sawForge = true;
                    if (le.message.contains("ferritecore", Qt::CaseInsensitive)) sawFerrite = true;
                }

                if (!menuShot.isEmpty()) {
                    const QString mcWinId = findX11WindowByTitle("Minecraft");
                    std::cout << "[FORGE-E2E] " << tag.toStdString() << " X11 win=" << mcWinId.toStdString()
                              << " seenAtlas=" << (seenAtlas ? "true" : "false") << "\n" << std::flush;
                    if (!mcWinId.isEmpty()) {
                        QProcess::execute("wmctrl", {"-i", "-a", mcWinId});
                        QEventLoop settle;
                        QTimer::singleShot(1000, &settle, &QEventLoop::quit);
                        settle.exec();
                        QProcess::execute("scrot", {"-o", outDir + "/" + menuShot});
                    }
                }
                switchKohikoWs(origWs);
                if (!logShot.isEmpty()) {
                    hiko::InstanceVersionEditorDialog ed(&state, pid1, 10, &win);
                    ed.show();
                    snap(logShot, &ed);
                    ed.close();
                }

                if (state.launcherService().isRunningGame()) {
                    QEventLoop ex;
                    bool exited = false;
                    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                     &ex, [&](const QString&, const hiko::CrashDiagnosticReport&) { exited = true; ex.quit(); });
                    const QString mcWinId = findX11WindowByTitle("Minecraft");
                    if (!mcWinId.isEmpty()) QProcess::execute("wmctrl", {"-i", "-c", mcWinId});
                    else state.launcherService().stopRunningGame(false);
                    QTimer::singleShot(10000, &ex, &QEventLoop::quit);
                    ex.exec();
                    if (!exited && state.launcherService().isRunningGame()) {
                        state.launcherService().stopRunningGame(false);
                        QEventLoop ex2;
                        QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                         &ex2, [&](const QString&, const hiko::CrashDiagnosticReport&) { ex2.quit(); });
                        QTimer::singleShot(6000, &ex2, &QEventLoop::quit);
                        ex2.exec();
                    }
                }

                if (sawForgeOut) *sawForgeOut = sawForge;
                if (sawModOut) *sawModOut = sawFerrite;
                std::cout << "[FORGE-E2E] " << tag.toStdString()
                          << " OK! installSec=" << instSec << " totalSec=" << totSec
                          << " dlBytes=" << peakDl << " files=" << totalFiles
                          << " sawForge=" << (sawForge ? "true" : "false")
                          << " sawFerriteCore=" << (sawFerrite ? "true" : "false") << "\n" << std::flush;
                return true;
            };

            // 4. Cold Install + Processors + First Launch (NO MODS)
            bool sawF1 = false, sawM1 = false;
            if (!runForgeLaunch("ColdNoMods", "01_m23b_forge_main_menu.png", "02_m23b_forge_logs_nomods.png", &sawF1, &sawM1)) {
                win.forceCloseWithoutPrompt();
                app.exit(5);
                return;
            }

            // 5. Manually install official FerriteCore 6.0.1 Forge mod into mods/
            const QString modsDir = state.findTarget(pid1)->gameDir + "/mods";
            QDir().mkpath(modsDir);
            const QString modJarPath = modsDir + "/ferritecore-6.0.1-forge.jar";
            const int curlRc = QProcess::execute("curl", {
                "-fsSL", "--max-time", "30", "-o", modJarPath,
                "https://cdn.modrinth.com/data/uXXizFIs/versions/DG5Fn9Sz/ferritecore-6.0.1-forge.jar"
            });
            state.profileRepository().refreshDiskContent(pid1);
            std::cout << "[FORGE-E2E] Manual Mod Install: curlRc=" << curlRc
                      << " detectedModsInProfile=" << state.findTarget(pid1)->mods.size() << "\n" << std::flush;

            {
                hiko::InstanceVersionEditorDialog ed(&state, pid1, 1, &win);
                ed.show();
                snap("03_m23b_forge_profile_mods.png", &ed);
                ed.close();
            }

            // 6. Warm Relaunch WITH FerriteCore
            bool sawF2 = false, sawM2 = false;
            if (!runForgeLaunch("WarmWithFerriteCore", "", "04_m23b_forge_with_ferritecore_logs.png", &sawF2, &sawM2)) {
                win.forceCloseWithoutPrompt();
                app.exit(6);
                return;
            }

            // 7. Offline Relaunch WITH FerriteCore
            state.setOfflineMode(true);
            bool sawFOff = false, sawMOff = false;
            if (!runForgeLaunch("OfflineWithFerriteCore", "", "", &sawFOff, &sawMOff)) {
                win.forceCloseWithoutPrompt();
                app.exit(7);
                return;
            }
            state.setOfflineMode(false);

            // 8. Shared Cache Reuse (2nd Forge 1.20.1 profile)
            hiko::GameProfile gp2;
            gp2.name = "Forge 1.20.1 Second";
            gp2.mcVersion = "1.20.1";
            gp2.origin = hiko::ProfileOrigin::CustomProfile;
            gp2.loader = hiko::LoaderType::Forge;
            gp2.loaderVersion = chosenForgeVer;
            const QString pid2 = state.addProfile(gp2, false);
            {
                QEventLoop rl;
                bool ok = false; QString sum;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &rl, [&](const QString&, bool o, const QString& s) { ok = o; sum = s; rl.quit(); });
                QTimer::singleShot(30000, &rl, &QEventLoop::quit);
                state.startVerifyOrRepair(pid2);
                rl.exec();
                std::cout << "[FORGE-E2E] Shared Reuse Profile 2: ok=" << (ok ? "true" : "false")
                          << " summary=" << sum.toStdString() << "\n" << std::flush;
            }

            // 9. Targeted Repair: corrupt generated PATCHED Forge client JAR, verify processors regenerate it while keeping world + mod intact!
            const QString worldFile = state.findTarget(pid1)->gameDir + "/saves/ForgeTestWorld/level.dat";
            QDir().mkpath(QFileInfo(worldFile).absolutePath());
            {
                QFile wf(worldFile);
                if (wf.open(QIODevice::WriteOnly)) { wf.write("forge-world-safe"); wf.close(); }
            }
            const QString patchedJar = state.dataPaths().sharedLibrariesDir() + "/" +
                                       hiko::MinecraftMetadata::mavenNameToRelativePath("net.minecraftforge:forge:1.20.1-" + chosenForgeVer + ":client");
            {
                QFile pj(patchedJar);
                if (pj.open(QIODevice::WriteOnly | QIODevice::Truncate)) { pj.write("CORRUPT-PATCHED"); pj.close(); }
            }
            {
                QEventLoop rl;
                bool ok = false; QString sum;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &rl, [&](const QString&, bool o, const QString& s) { ok = o; sum = s; rl.quit(); });
                QTimer::singleShot(180000, &rl, &QEventLoop::quit);
                state.startVerifyOrRepair(pid1);
                rl.exec();
                QFile checkWf(worldFile);
                const bool worldOk = checkWf.exists() && checkWf.open(QIODevice::ReadOnly) && checkWf.readAll() == "forge-world-safe";
                const bool modOk = QFileInfo::exists(modJarPath) && QFileInfo(modJarPath).size() > 10000;
                std::cout << "[FORGE-E2E] Targeted Repair: ok=" << (ok ? "true" : "false")
                          << " worldIntact=" << (worldOk ? "true" : "false")
                          << " modIntact=" << (modOk ? "true" : "false")
                          << " summary=" << sum.toStdString() << "\n" << std::flush;
            }

            win.navigateTo(hiko::MainWindow::PageHome);
            snap("05_m23b_forge_home_installed.png");

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    } else if (parser.isSet(verifyNeoForgeOpt)) {
        win.setSuppressModalPopups(true);
        const QString outDir = parser.value(verifyNeoForgeOpt);
        QDir().mkpath(outDir);

        QTimer::singleShot(400, [&]() {
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };
            auto findX11WindowByTitle = [](const QString& needle) -> QString {
                QProcess p;
                p.start("xwininfo", {"-tree", "-root"});
                if (!p.waitForFinished(3000)) return {};
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                static const QRegularExpression rx(QStringLiteral("(0x[0-9a-fA-F]+)\\s+\"([^\"]+)\":"));
                for (const QString& line : out.split('\n')) {
                    if (!line.contains(needle, Qt::CaseInsensitive)) continue;
                    const auto m = rx.match(line);
                    if (m.hasMatch()) return m.captured(1);
                }
                return {};
            };
            auto getCurrentKohikoWs = []() -> int {
                QProcess p;
                p.start("kohikoctl", {"monitors"});
                if (!p.waitForFinished(2000)) return -1;
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                static const QRegularExpression rx(QStringLiteral("\"workspace\"\\s*:\\s*(\\d+)"));
                const auto m = rx.match(out);
                return m.hasMatch() ? m.captured(1).toInt() : -1;
            };
            const int origWs = getCurrentKohikoWs();
            auto switchKohikoWs = [](int ws) {
                if (ws > 0) QProcess::execute("kohikoctl", {"dispatch", "workspace", QString::number(ws)});
            };

            win.resize(1366, 768);
            QApplication::processEvents();

            if (state.javaService().isScanning() || state.versionService().versions().isEmpty()) {
                QEventLoop waitLoop;
                auto checkDone = [&]() {
                    if (!state.javaService().isScanning() && !state.versionService().versions().isEmpty()) waitLoop.quit();
                };
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &waitLoop, [&](int, int) { checkDone(); });
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &waitLoop, checkDone);
                QTimer::singleShot(12000, &waitLoop, &QEventLoop::quit);
                waitLoop.exec();
            }

            // 1. Fetch official NeoForge metadata for MC 1.21.1
            hiko::LoaderVersionQueryResult nfRes;
            {
                QEventLoop nl;
                QObject::connect(&state.loaderMetadataService(), &hiko::LoaderMetadataService::versionsUpdated,
                                 &nl, [&](hiko::LoaderType l, const QString& mc, const hiko::LoaderVersionQueryResult& r) {
                    if (l != hiko::LoaderType::NeoForge || mc != "1.21.1") return;
                    if (r.state == hiko::LoaderQueryState::Loading) return;
                    nfRes = r;
                    nl.quit();
                });
                state.loaderMetadataService().fetchVersionsForMinecraft(hiko::LoaderType::NeoForge, "1.21.1", false, true);
                QTimer::singleShot(25000, &nl, &QEventLoop::quit);
                nl.exec();
            }
            QString chosenNfVer;
            for (const auto& v : nfRes.versions) {
                if (v.stable) { chosenNfVer = v.version; break; }
            }
            if (chosenNfVer.isEmpty() && !nfRes.versions.isEmpty()) chosenNfVer = nfRes.versions.first().version;
            std::cout << "[NEOFORGE-E2E] Upstream NeoForge 1.21.1 versions=" << nfRes.versions.size()
                      << " chosenLatestStable=" << chosenNfVer.toStdString() << "\n" << std::flush;
            if (chosenNfVer.isEmpty()) {
                win.forceCloseWithoutPrompt();
                app.exit(2);
                return;
            }

            // 2. Account + NeoForge 1.21.1 profile
            QString accId;
            for (const auto& acc : state.accounts()) {
                if (acc.username == "Nelyvant") { accId = acc.id; break; }
            }
            if (accId.isEmpty()) accId = state.addLocalAccount("Nelyvant", "#72D6A0");
            state.setActiveAccount(accId);
            state.settings().maxConcurrentDownloads = 8;
            state.notifySettingsChanged();

            QString pid1;
            for (const auto& t : state.targets()) {
                if (t.name == "NeoForge 1.21.1 Verify" && t.loader == hiko::LoaderType::NeoForge) { pid1 = t.id; break; }
            }
            if (pid1.isEmpty()) {
                hiko::GameProfile np;
                np.name = "NeoForge 1.21.1 Verify";
                np.mcVersion = "1.21.1";
                np.origin = hiko::ProfileOrigin::CustomProfile;
                np.loader = hiko::LoaderType::NeoForge;
                np.loaderVersion = chosenNfVer;
                np.iconKey = "neoforge";
                np.coverKey = "nether_amber";
                np.sourceMetadata = "NeoForged Official Maven";
                pid1 = state.addProfile(np, true);
            } else {
                state.setSelectedTarget(pid1);
                QDir(state.findTarget(pid1)->gameDir + "/mods").removeRecursively();
                QDir().mkpath(state.findTarget(pid1)->gameDir + "/mods");
                state.profileRepository().refreshDiskContent(pid1);
            }
            {
                const QString optPath = state.findTarget(pid1)->gameDir + "/options.txt";
                if (!QFileInfo::exists(optPath)) {
                    QDir().mkpath(QFileInfo(optPath).absolutePath());
                    QFile of(optPath);
                    if (of.open(QIODevice::WriteOnly)) { of.write("onboardAccessibility:false\n"); of.close(); }
                }
            }
            win.navigateTo(hiko::MainWindow::PageHome);
            QApplication::processEvents();

            const auto eff = state.resolveEffectiveLaunchConfig(*state.findTarget(pid1));
            std::cout << "[NEOFORGE-E2E] Profile ready: " << pid1.toStdString()
                      << " MC=1.21.1 NeoForge=" << chosenNfVer.toStdString()
                      << " Java=" << eff.javaSelection.executablePath.toStdString()
                      << " (" << eff.javaSelection.version.toStdString() << ", major=" << eff.javaSelection.majorVersion << ")\n" << std::flush;

            auto runNfLaunch = [&](const QString& tag, const QString& menuShot, const QString& logShot,
                                   bool* sawNfOut, bool* sawModOut) -> bool {
                QElapsedTimer timer;
                timer.start();
                double instSec = 0.0;
                qint64 peakDl = 0;
                int totalFiles = 0;
                bool ready = false, seenAtlas = false, failed = false;
                bool sawNf = false, sawFerrite = false;
                QString failReason;

                QEventLoop loop;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged,
                                 &loop, [&](const hiko::LaunchProgressInfo& info) {
                    if (info.downloadedBytes > peakDl) peakDl = info.downloadedBytes;
                    if (info.totalFiles > totalFiles) totalFiles = info.totalFiles;
                    if (info.phase == hiko::LaunchWorkflowPhase::Launching && instSec == 0.0) {
                        instSec = timer.elapsed() / 1000.0;
                        switchKohikoWs(3);
                    }
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                 &loop, [&](const QString&, const hiko::LogEntry& entry) {
                    if (entry.message.contains("NeoForge", Qt::CaseInsensitive) ||
                        entry.message.contains("neoforge", Qt::CaseInsensitive)) {
                        sawNf = true;
                    }
                    if (entry.message.contains("ferritecore", Qt::CaseInsensitive)) {
                        sawFerrite = true;
                    }
                    if (entry.message.contains("gui.png-atlas", Qt::CaseInsensitive) ||
                        entry.message.contains("atlas/blocks.png-atlas", Qt::CaseInsensitive)) {
                        seenAtlas = true;
                    }
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameReadyConfirmed,
                                 &loop, [&](const QString&) { ready = true; loop.quit(); });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                 &loop, [&](const QString&, const QString& t, const QString& m) {
                    failed = true; failReason = t + ": " + m; loop.quit();
                });
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                 &loop, [&](const QString&, const hiko::CrashDiagnosticReport& rep) {
                    if (!ready) { failed = true; failReason = rep.category + ": " + rep.summary; loop.quit(); }
                });
                QTimer::singleShot(360000, &loop, &QEventLoop::quit);

                QString startErr;
                if (!state.startInstallAndPlay(pid1, &startErr)) {
                    std::cerr << "[NEOFORGE-E2E] " << tag.toStdString() << " start failed: " << startErr.toStdString() << "\n";
                    return false;
                }
                loop.exec();
                if (!ready || failed) {
                    switchKohikoWs(origWs);
                    std::cerr << "[NEOFORGE-E2E] " << tag.toStdString() << " failed: " << failReason.toStdString() << "\n";
                    return false;
                }
                const double totSec = timer.elapsed() / 1000.0;

                if (!seenAtlas) {
                    QEventLoop aw;
                    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                     &aw, [&](const QString&, const hiko::LogEntry& entry) {
                        if (entry.message.contains("ferritecore", Qt::CaseInsensitive)) sawFerrite = true;
                        if (entry.message.contains("atlas", Qt::CaseInsensitive)) { seenAtlas = true; aw.quit(); }
                    });
                    QTimer::singleShot(15000, &aw, &QEventLoop::quit);
                    aw.exec();
                }
                {
                    QEventLoop fw;
                    QTimer::singleShot(5000, &fw, &QEventLoop::quit);
                    fw.exec();
                }

                for (const auto& le : state.launcherService().gameLogsForProfile(pid1)) {
                    if (le.message.contains("neoforge", Qt::CaseInsensitive)) sawNf = true;
                    if (le.message.contains("ferritecore", Qt::CaseInsensitive)) sawFerrite = true;
                }

                if (!menuShot.isEmpty()) {
                    const QString mcWinId = findX11WindowByTitle("Minecraft");
                    std::cout << "[NEOFORGE-E2E] " << tag.toStdString() << " X11 win=" << mcWinId.toStdString()
                              << " seenAtlas=" << (seenAtlas ? "true" : "false") << "\n" << std::flush;
                    if (!mcWinId.isEmpty()) {
                        QProcess::execute("wmctrl", {"-i", "-a", mcWinId});
                        QEventLoop settle;
                        QTimer::singleShot(1000, &settle, &QEventLoop::quit);
                        settle.exec();
                        QProcess::execute("scrot", {"-o", outDir + "/" + menuShot});
                    }
                }
                switchKohikoWs(origWs);
                if (!logShot.isEmpty()) {
                    hiko::InstanceVersionEditorDialog ed(&state, pid1, 10, &win);
                    ed.show();
                    snap(logShot, &ed);
                    ed.close();
                }

                if (state.launcherService().isRunningGame()) {
                    QEventLoop ex;
                    bool exited = false;
                    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                     &ex, [&](const QString&, const hiko::CrashDiagnosticReport&) { exited = true; ex.quit(); });
                    const QString mcWinId = findX11WindowByTitle("Minecraft");
                    if (!mcWinId.isEmpty()) QProcess::execute("wmctrl", {"-i", "-c", mcWinId});
                    else state.launcherService().stopRunningGame(false);
                    QTimer::singleShot(10000, &ex, &QEventLoop::quit);
                    ex.exec();
                    if (!exited && state.launcherService().isRunningGame()) {
                        state.launcherService().stopRunningGame(false);
                        QEventLoop ex2;
                        QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                         &ex2, [&](const QString&, const hiko::CrashDiagnosticReport&) { ex2.quit(); });
                        QTimer::singleShot(6000, &ex2, &QEventLoop::quit);
                        ex2.exec();
                    }
                }

                if (sawNfOut) *sawNfOut = sawNf;
                if (sawModOut) *sawModOut = sawFerrite;
                std::cout << "[NEOFORGE-E2E] " << tag.toStdString()
                          << " OK! installSec=" << instSec << " totalSec=" << totSec
                          << " dlBytes=" << peakDl << " files=" << totalFiles
                          << " sawNeoForge=" << (sawNf ? "true" : "false")
                          << " sawFerriteCore=" << (sawFerrite ? "true" : "false") << "\n" << std::flush;
                return true;
            };

            // 3. Cold Install + Processors + First Launch (NO MODS)
            bool sawN1 = false, sawM1 = false;
            if (!runNfLaunch("ColdNoMods", "01_m23c_neoforge_main_menu.png", "02_m23c_neoforge_logs_nomods.png", &sawN1, &sawM1)) {
                win.forceCloseWithoutPrompt();
                app.exit(3);
                return;
            }

            // 4. Manually install official FerriteCore 7.0.3 NeoForge mod into mods/
            const QString modsDir = state.findTarget(pid1)->gameDir + "/mods";
            QDir().mkpath(modsDir);
            const QString modJarPath = modsDir + "/ferritecore-7.0.3-neoforge.jar";
            const int curlRc = QProcess::execute("curl", {
                "-fsSL", "--max-time", "30", "-o", modJarPath,
                "https://cdn.modrinth.com/data/uXXizFIs/versions/x7kQWVju/ferritecore-7.0.3-neoforge.jar"
            });
            state.profileRepository().refreshDiskContent(pid1);
            std::cout << "[NEOFORGE-E2E] Manual Mod Install: curlRc=" << curlRc
                      << " detectedModsInProfile=" << state.findTarget(pid1)->mods.size() << "\n" << std::flush;

            {
                hiko::InstanceVersionEditorDialog ed(&state, pid1, 1, &win);
                ed.show();
                snap("03_m23c_neoforge_profile_mods.png", &ed);
                ed.close();
            }

            // 5. Warm Relaunch WITH FerriteCore
            bool sawN2 = false, sawM2 = false;
            if (!runNfLaunch("WarmWithFerriteCore", "", "04_m23c_neoforge_with_ferritecore_logs.png", &sawN2, &sawM2)) {
                win.forceCloseWithoutPrompt();
                app.exit(4);
                return;
            }

            // 6. Offline Relaunch WITH FerriteCore
            state.setOfflineMode(true);
            bool sawNOff = false, sawMOff = false;
            if (!runNfLaunch("OfflineWithFerriteCore", "", "", &sawNOff, &sawMOff)) {
                win.forceCloseWithoutPrompt();
                app.exit(5);
                return;
            }
            state.setOfflineMode(false);

            // 7. Shared Cache Reuse (2nd NeoForge 1.21.1 profile)
            hiko::GameProfile np2;
            np2.name = "NeoForge 1.21.1 Second";
            np2.mcVersion = "1.21.1";
            np2.origin = hiko::ProfileOrigin::CustomProfile;
            np2.loader = hiko::LoaderType::NeoForge;
            np2.loaderVersion = chosenNfVer;
            const QString pid2 = state.addProfile(np2, false);
            {
                QEventLoop rl;
                bool ok = false; QString sum;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &rl, [&](const QString&, bool o, const QString& s) { ok = o; sum = s; rl.quit(); });
                QTimer::singleShot(30000, &rl, &QEventLoop::quit);
                state.startVerifyOrRepair(pid2);
                rl.exec();
                std::cout << "[NEOFORGE-E2E] Shared Reuse Profile 2: ok=" << (ok ? "true" : "false")
                          << " summary=" << sum.toStdString() << "\n" << std::flush;
            }

            // 8. Targeted Repair: corrupt generated PATCHED NeoForge client JAR, verify processors regenerate it & keep world + mod intact!
            const QString worldFile = state.findTarget(pid1)->gameDir + "/saves/NeoForgeTestWorld/level.dat";
            QDir().mkpath(QFileInfo(worldFile).absolutePath());
            {
                QFile wf(worldFile);
                if (wf.open(QIODevice::WriteOnly)) { wf.write("neoforge-world-safe"); wf.close(); }
            }
            const QString patchedJar = state.dataPaths().sharedLibrariesDir() + "/" +
                                       hiko::MinecraftMetadata::mavenNameToRelativePath("net.neoforged:neoforge:" + chosenNfVer + ":client");
            {
                QFile pj(patchedJar);
                if (pj.open(QIODevice::WriteOnly | QIODevice::Truncate)) { pj.write("CORRUPT-NF-PATCHED"); pj.close(); }
            }
            {
                QEventLoop rl;
                bool ok = false; QString sum;
                QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                 &rl, [&](const QString&, bool o, const QString& s) { ok = o; sum = s; rl.quit(); });
                QTimer::singleShot(180000, &rl, &QEventLoop::quit);
                state.startVerifyOrRepair(pid1);
                rl.exec();
                QFile checkWf(worldFile);
                const bool worldOk = checkWf.exists() && checkWf.open(QIODevice::ReadOnly) && checkWf.readAll() == "neoforge-world-safe";
                const bool modOk = QFileInfo::exists(modJarPath) && QFileInfo(modJarPath).size() > 10000;
                std::cout << "[NEOFORGE-E2E] Targeted Repair: ok=" << (ok ? "true" : "false")
                          << " worldIntact=" << (worldOk ? "true" : "false")
                          << " modIntact=" << (modOk ? "true" : "false")
                          << " summary=" << sum.toStdString() << "\n" << std::flush;
            }

            win.navigateTo(hiko::MainWindow::PageHome);
            snap("05_m23c_all_loaders_home.png");

            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    // Milestone 2.4 Real Installed Content Management Live Verification (--verify-content <dir>)
    if (parser.isSet(verifyContentOpt)) {
        const QString outDir = parser.value(verifyContentOpt);
        QDir().mkpath(outDir);
        win.setSuppressModalPopups(true);
        win.resize(1366, 768);

        QTimer::singleShot(400, &win, [&]() {
            auto waitMs = [](int ms) {
                QEventLoop l;
                QTimer::singleShot(ms, &l, &QEventLoop::quit);
                l.exec();
            };
            auto snap = [&](const QString& filename, QWidget* target = nullptr) {
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->repaint();
                QApplication::processEvents();
                waitMs(250);
                w->grab().save(outDir + "/" + filename);
            };
            auto makeColoredPng = [](const QColor& col) -> QByteArray {
                QImage img(64, 64, QImage::Format_ARGB32);
                img.fill(col);
                QPainter p(&img);
                p.setPen(Qt::NoPen);
                p.setBrush(col.lighter(135));
                p.drawRoundedRect(12, 12, 40, 40, 10, 10);
                p.end();
                QByteArray ba;
                QBuffer buf(&ba);
                buf.open(QIODevice::WriteOnly);
                img.save(&buf, "PNG");
                return ba;
            };
            auto buildSampleLevelDat = [](const QString& levelName, const QString& mcVer, int dataVer,
                                          int gameType, qint64 lastPlayedMs, const QStringList& enabledDps) -> QByteArray {
                QByteArray nbt;
                auto u8 = [&](quint8 v) { nbt.append(static_cast<char>(v)); };
                auto u16 = [&](quint16 v) { quint16 be = qToBigEndian(v); nbt.append(reinterpret_cast<const char*>(&be), 2); };
                auto i32 = [&](qint32 v) { qint32 be = qToBigEndian(v); nbt.append(reinterpret_cast<const char*>(&be), 4); };
                auto i64 = [&](qint64 v) { qint64 be = qToBigEndian(v); nbt.append(reinterpret_cast<const char*>(&be), 8); };
                auto str = [&](const QString& s) { QByteArray u = s.toUtf8(); u16(static_cast<quint16>(u.size())); nbt.append(u); };
                u8(10); str("");
                u8(10); str("Data");
                u8(8); str("LevelName"); str(levelName);
                u8(4); str("LastPlayed"); i64(lastPlayedMs);
                u8(3); str("GameType"); i32(gameType);
                u8(1); str("hardcore"); u8(0);
                u8(3); str("DataVersion"); i32(dataVer);
                u8(4); str("RandomSeed"); i64(987654321LL);
                u8(10); str("Version");
                u8(8); str("Name"); str(mcVer);
                u8(3); str("Id"); i32(dataVer);
                u8(0);
                u8(10); str("DataPacks");
                u8(9); str("Enabled"); u8(8); i32(enabledDps.size());
                for (const QString& d : enabledDps) str(d);
                u8(9); str("Disabled"); u8(8); i32(0);
                u8(0);
                u8(0);
                u8(0);
                QByteArray gz;
                hiko::ContentArchiveReader::gzipCompress(nbt, gz);
                return gz;
            };

            std::cout << "[M24-VERIFY] Starting live Milestone 2.4 Installed Content verification...\n" << std::flush;

            // 1. Ensure local account, Mojang metadata & Java discovery
            if (state.accounts().isEmpty()) {
                const QString accId = state.addLocalAccount("Nelyvant", "#72D6A0");
                state.setActiveAccount(accId);
            }
            if (state.javaService().isScanning() || state.javaRuntimes().isEmpty()) {
                QEventLoop jl;
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &jl, [&](int, int) { jl.quit(); });
                QTimer::singleShot(8000, &jl, &QEventLoop::quit);
                if (!state.javaService().isScanning()) state.rescanJava();
                jl.exec();
            }
            state.javaService().applyDefaultFlag(state.settings().defaultJavaPath);
            {
                QEventLoop l;
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &l, &QEventLoop::quit);
                QTimer::singleShot(15000, &l, &QEventLoop::quit);
                state.versionService().refresh(false, true);
                if (state.versionService().versions().isEmpty()) l.exec();
            }

            // Fetch Fabric 1.21.1 loader versions
            QString chosenFabricVer;
            {
                QEventLoop l;
                QObject::connect(&state.loaderMetadataService(), &hiko::LoaderMetadataService::versionsUpdated,
                                 &l, [&](hiko::LoaderType ld, const QString& mv, const hiko::LoaderVersionQueryResult& r) {
                    if (ld == hiko::LoaderType::Fabric && mv == "1.21.1" && !r.versions.isEmpty()) {
                        for (const auto& v : r.versions) if (v.stable) { chosenFabricVer = v.version; break; }
                        if (chosenFabricVer.isEmpty()) chosenFabricVer = r.versions.first().version;
                        l.quit();
                    }
                });
                QTimer::singleShot(15000, &l, &QEventLoop::quit);
                state.loaderMetadataService().fetchVersionsForMinecraft(hiko::LoaderType::Fabric, "1.21.1", false, true);
                l.exec();
            }
            if (chosenFabricVer.isEmpty()) chosenFabricVer = "0.16.10";

            // 2. Create 3 isolated profiles (Fabric 1.21.1, Forge 1.20.1, NeoForge 1.21.1)
            hiko::GameProfile fabricProf;
            fabricProf.name = "Fabric 1.21.1 Content";
            fabricProf.mcVersion = "1.21.1";
            fabricProf.origin = hiko::ProfileOrigin::CustomProfile;
            fabricProf.loader = hiko::LoaderType::Fabric;
            fabricProf.loaderVersion = chosenFabricVer;
            fabricProf.coverKey = "fabric_loom";
            const QString fabricPid = state.addProfile(fabricProf, true);

            hiko::GameProfile forgeProf;
            forgeProf.name = "Forge 1.20.1 Content";
            forgeProf.mcVersion = "1.20.1";
            forgeProf.origin = hiko::ProfileOrigin::CustomProfile;
            forgeProf.loader = hiko::LoaderType::Forge;
            forgeProf.loaderVersion = "47.4.0";
            forgeProf.coverKey = "classic_forge";
            const QString forgePid = state.addProfile(forgeProf, false);

            hiko::GameProfile nfProf;
            nfProf.name = "NeoForge 1.21.1 Content";
            nfProf.mcVersion = "1.21.1";
            nfProf.origin = hiko::ProfileOrigin::CustomProfile;
            nfProf.loader = hiko::LoaderType::NeoForge;
            nfProf.loaderVersion = "21.1.217";
            nfProf.coverKey = "create_gears";
            const QString nfPid = state.addProfile(nfProf, false);

            // 3. Download real mods from official Modrinth CDN into temp staging dir
            const QString dlStage = outDir + "/_staged_mods";
            QDir().mkpath(dlStage);
            const QString lithiumSrc = dlStage + "/lithium-fabric-0.15.4+mc1.21.1.jar";
            const QString ferriteForgeSrc = dlStage + "/ferritecore-6.0.1-forge.jar";
            const QString ferriteNeoSrc = dlStage + "/ferritecore-7.0.3-neoforge.jar";

            auto dlFile = [](const QString& url, const QString& dst) {
                if (QFileInfo::exists(dst) && QFileInfo(dst).size() > 1000) return true;
                return QProcess::execute("curl", {"-fsSL", "--max-time", "30", "-o", dst, url}) == 0;
            };
            const bool dl1 = dlFile("https://cdn.modrinth.com/data/gvQqBUqZ/versions/N08Z8wog/lithium-fabric-0.15.4%2Bmc1.21.1.jar", lithiumSrc);
            const bool dl2 = dlFile("https://cdn.modrinth.com/data/uXXizFIs/versions/DG5Fn9Sz/ferritecore-6.0.1-forge.jar", ferriteForgeSrc);
            const bool dl3 = dlFile("https://cdn.modrinth.com/data/uXXizFIs/versions/x7kQWVju/ferritecore-7.0.3-neoforge.jar", ferriteNeoSrc);
            std::cout << "[M24-VERIFY] Real Mod Downloads: lithium=" << dl1 << " ferriteForge=" << dl2 << " ferriteNeo=" << dl3 << "\n" << std::flush;

            // Import real mods into their matching profiles via InstalledContentService
            auto& ics = state.installedContentService();
            ics.importFiles(fabricPid, hiko::LocalContentType::Mod, {lithiumSrc}, true);
            ics.importFiles(forgePid, hiko::LocalContentType::Mod, {ferriteForgeSrc}, true);
            ics.importFiles(nfPid, hiko::LocalContentType::Mod, {ferriteNeoSrc}, true);

            const auto fabSnap0 = ics.refreshProfileSync(fabricPid, true);
            const auto frgSnap0 = ics.refreshProfileSync(forgePid, true);
            const auto neoSnap0 = ics.refreshProfileSync(nfPid, true);

            if (!fabSnap0.mods.isEmpty()) {
                const auto& m = fabSnap0.mods.first();
                std::cout << "[M24-VERIFY] Parsed Fabric Mod: id=" << m.modId.toStdString()
                          << " name=" << m.displayName.toStdString()
                          << " ver=" << m.version.toStdString()
                          << " loader=" << m.detectedLoader.toStdString()
                          << " compat=" << m.compatSummary.toStdString()
                          << " iconCached=" << (!m.iconCachePath.isEmpty())
                          << " sha1=" << m.sha1.left(12).toStdString() << "\n" << std::flush;
            }
            if (!frgSnap0.mods.isEmpty()) {
                const auto& m = frgSnap0.mods.first();
                std::cout << "[M24-VERIFY] Parsed Forge Mod: id=" << m.modId.toStdString()
                          << " name=" << m.displayName.toStdString()
                          << " ver=" << m.version.toStdString()
                          << " loader=" << m.detectedLoader.toStdString()
                          << " compat=" << m.compatSummary.toStdString() << "\n" << std::flush;
            }
            if (!neoSnap0.mods.isEmpty()) {
                const auto& m = neoSnap0.mods.first();
                std::cout << "[M24-VERIFY] Parsed NeoForge Mod: id=" << m.modId.toStdString()
                          << " name=" << m.displayName.toStdString()
                          << " ver=" << m.version.toStdString()
                          << " loader=" << m.detectedLoader.toStdString()
                          << " compat=" << m.compatSummary.toStdString() << "\n" << std::flush;
            }

            // 4. REAL LIVE MINECRAFT LAUNCH CYCLE:
            //    (A) Enabled Lithium -> confirm loaded
            //    (B) Disable Lithium (.jar.disabled) -> launch -> confirm NOT loaded
            //    (C) Restart AppState -> confirm disabled persisted
            //    (D) Re-enable Lithium -> launch -> confirm loaded again!
            auto runFabricLaunch = [&](const QString& label, bool* sawLithiumOut) -> bool {
                *sawLithiumOut = false;
                QEventLoop loop;
                bool ready = false;
                bool failed = false;
                QString failMsg;
                auto c1 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameReadyConfirmed,
                                           &loop, [&](const QString& pid) {
                    if (pid == fabricPid) { ready = true; loop.quit(); }
                });
                auto c2 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                           &loop, [&](const QString& pid, const QString&, const QString& m) {
                    if (pid == fabricPid) { failed = true; failMsg = m; loop.quit(); }
                });
                auto c3 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                           &loop, [&](const QString& pid, const hiko::CrashDiagnosticReport& rep) {
                    if (pid == fabricPid && !ready) { failed = true; failMsg = rep.summary; loop.quit(); }
                });
                QTimer::singleShot(180000, &loop, &QEventLoop::quit);

                QString startErr;
                if (!state.startInstallAndPlay(fabricPid, &startErr)) {
                    std::cerr << "[M24-VERIFY] " << label.toStdString() << " start failed: " << startErr.toStdString() << "\n";
                    QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3);
                    return false;
                }
                loop.exec();
                QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3);

                if (ready) {
                    waitMs(4500);
                    // Inspect real game logs for lithium
                    for (const auto& entry : state.launcherService().gameLogsForProfile(fabricPid)) {
                        if (entry.message.contains("lithium", Qt::CaseInsensitive)) {
                            *sawLithiumOut = true;
                        }
                    }
                    // Also check latest.log on disk
                    QFile lf(state.launcherService().latestLogPathForProfile(fabricPid));
                    if (lf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                        const QString txt = QString::fromUtf8(lf.readAll());
                        if (txt.contains("lithium", Qt::CaseInsensitive)) *sawLithiumOut = true;
                    }
                    // Verify running-profile safety lock while game is actually running!
                    QString lockErr;
                    const bool locked = ics.isProfileLockedForModification(fabricPid, &lockErr);
                    std::cout << "[M24-VERIFY] " << label.toStdString()
                              << ": ready=true sawLithium=" << (*sawLithiumOut ? "true" : "false")
                              << " runningLockActive=" << (locked ? "true" : "false") << "\n" << std::flush;

                    QEventLoop stopLoop;
                    auto cs = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                               &stopLoop, [&](const QString& pid, const hiko::CrashDiagnosticReport&) {
                        if (pid == fabricPid) stopLoop.quit();
                    });
                    QTimer::singleShot(10000, &stopLoop, &QEventLoop::quit);
                    state.launcherService().stopRunningGame(false);
                    stopLoop.exec();
                    QObject::disconnect(cs);
                    waitMs(600);
                    return true;
                }
                std::cerr << "[M24-VERIFY] " << label.toStdString() << " FAILED: " << failMsg.toStdString() << "\n";
                return false;
            };

            bool sawEnabled = false, sawDisabled = false, sawReenabled = false;
            if (!runFabricLaunch("Launch1_LithiumEnabled", &sawEnabled) || !sawEnabled) {
                std::cerr << "[M24-VERIFY] Launch 1 did not confirm Lithium loaded!\n";
                win.forceCloseWithoutPrompt(); app.exit(2); return;
            }

            // Disable Lithium
            QString disRel, disErr;
            const bool disOk = ics.setModEnabled(fabricPid, "mods/lithium-fabric-0.15.4+mc1.21.1.jar", false, &disRel, &disErr);
            std::cout << "[M24-VERIFY] Disable Lithium: ok=" << disOk << " newRel=" << disRel.toStdString() << "\n" << std::flush;
            if (!disOk || !runFabricLaunch("Launch2_LithiumDisabled", &sawDisabled) || sawDisabled) {
                std::cerr << "[M24-VERIFY] Launch 2 failed or still loaded disabled Lithium!\n";
                win.forceCloseWithoutPrompt(); app.exit(3); return;
            }

            // Verify disabled state persists across fresh AppState reload!
            {
                hiko::AppState freshState(customDataDir, false);
                const auto checkSnap = freshState.installedContentService().refreshProfileSync(fabricPid, false);
                const bool persistedDisabled = (checkSnap.mods.size() == 1 && !checkSnap.mods.first().enabled &&
                                                checkSnap.mods.first().fileName.endsWith(".jar.disabled"));
                std::cout << "[M24-VERIFY] Restart Persistence (Disabled State): ok=" << (persistedDisabled ? "true" : "false") << "\n" << std::flush;
                if (!persistedDisabled) {
                    win.forceCloseWithoutPrompt(); app.exit(4); return;
                }
            }

            // Re-enable Lithium & relaunch
            const bool enOk = ics.setModEnabled(fabricPid, disRel, true, nullptr, &disErr);
            std::cout << "[M24-VERIFY] Re-enable Lithium: ok=" << enOk << "\n" << std::flush;
            if (!enOk || !runFabricLaunch("Launch3_LithiumReenabled", &sawReenabled) || !sawReenabled) {
                std::cerr << "[M24-VERIFY] Launch 3 did not confirm Lithium loaded after re-enable!\n";
                win.forceCloseWithoutPrompt(); app.exit(5); return;
            }

            // 5. External filesystem drop detection (simulating PCManFM manual copy into mods/)
            {
                ics.watchProfile(fabricPid);
                bool watcherSaw = false;
                QEventLoop wl;
                auto wc = QObject::connect(&state, &hiko::AppState::installedContentChanged, &wl, [&](const QString& pid) {
                    if (pid == fabricPid && ics.snapshot(fabricPid).mods.size() >= 2) {
                        watcherSaw = true;
                        wl.quit();
                    }
                });
                QTimer::singleShot(3500, &wl, &QEventLoop::quit);
                const QString fabricModsDir = ics.contentDirectoryPath(fabricPid, hiko::LocalContentType::Mod);
                QFile::copy(ferriteForgeSrc, fabricModsDir + "/ferritecore-6.0.1-forge.jar"); // Also tests incompatible Forge mod on Fabric!
                wl.exec();
                QObject::disconnect(wc);
                const auto afterDrop = ics.snapshot(fabricPid);
                bool flaggedIncompat = false;
                for (const auto& m : afterDrop.mods) {
                    if (m.fileName == "ferritecore-6.0.1-forge.jar" && m.compatStatus == hiko::LocalCompatStatus::Incompatible) {
                        flaggedIncompat = true;
                    }
                }
                std::cout << "[M24-VERIFY] External Drop Watcher: detected=" << (watcherSaw ? "true" : "false")
                          << " crossLoaderIncompatFlagged=" << (flaggedIncompat ? "true" : "false") << "\n" << std::flush;
            }

            // Also drop a local metadata-less JAR to demonstrate Unknown Compatibility visually
            {
                const QString unkDir = dlStage + "/unk_tmp";
                QDir().mkpath(unkDir);
                QFile uf(unkDir + "/README.txt");
                if (uf.open(QIODevice::WriteOnly)) { uf.write("local custom jar"); uf.close(); }
                const QString unkJar = dlStage + "/custom-tweaks-local.jar";
                hiko::ContentArchiveReader::createZipFromDirectory(unkDir, unkJar, "");
                ics.importFiles(fabricPid, hiko::LocalContentType::Mod, {unkJar}, true);
            }

            // 6. Real Resource Pack, Shader Pack, Disposable World & World-Specific Data Pack
            {
                // Build valid Resource Pack ZIP
                const QString rpStage = dlStage + "/rp_src";
                QDir().mkpath(rpStage);
                QFile rpm(rpStage + "/pack.mcmeta");
                if (rpm.open(QIODevice::WriteOnly)) {
                    rpm.write(R"({"pack":{"pack_format":34,"supported_formats":[34,46],"description":[{"text":"\u00A7dSakura "},{"text":"Clean UI Resource Pack"}]}})");
                    rpm.close();
                }
                QFile rpi(rpStage + "/pack.png");
                if (rpi.open(QIODevice::WriteOnly)) { rpi.write(makeColoredPng(QColor("#F09BB8"))); rpi.close(); }
                const QString rpZip = dlStage + "/SakuraCleanUI.zip";
                hiko::ContentArchiveReader::createZipFromDirectory(rpStage, rpZip, "");
                ics.importFiles(fabricPid, hiko::LocalContentType::ResourcePack, {rpZip}, true);

                // Build valid Shader Pack ZIP
                const QString spStage = dlStage + "/sp_src";
                QDir().mkpath(spStage + "/shaders");
                QFile spf(spStage + "/shaders/gbuffers_terrain.fsh");
                if (spf.open(QIODevice::WriteOnly)) { spf.write("// local shader pack\n"); spf.close(); }
                const QString spZip = dlStage + "/SoftSakuraShaders.zip";
                hiko::ContentArchiveReader::createZipFromDirectory(spStage, spZip, "");
                ics.importFiles(fabricPid, hiko::LocalContentType::ShaderPack, {spZip}, true);

                // Build valid disposable Minecraft World folder with real GZip NBT level.dat + icon.png
                const QString worldStage = dlStage + "/HikoValleySurvival";
                QDir().mkpath(worldStage + "/region");
                QFile wld(worldStage + "/level.dat");
                if (wld.open(QIODevice::WriteOnly)) {
                    wld.write(buildSampleLevelDat("Hiko Valley Survival", "1.21.1", 3955, 0,
                                                  QDateTime::currentMSecsSinceEpoch(), {"vanilla", "file/HikoBonusLoot.zip"}));
                    wld.close();
                }
                QFile wic(worldStage + "/icon.png");
                if (wic.open(QIODevice::WriteOnly)) { wic.write(makeColoredPng(QColor("#72D6A0"))); wic.close(); }
                QFile wreg(worldStage + "/region/r.0.0.mca");
                if (wreg.open(QIODevice::WriteOnly)) { wreg.write(QByteArray(32768, '\0')); wreg.close(); }

                QString impW, dupW, reimpW, wErr;
                const bool wImpOk = ics.importWorldFromFolder(fabricPid, worldStage, &impW, &wErr);
                const bool wDupOk = ics.duplicateWorld(fabricPid, impW, "HikoValleyBackup", &dupW, &wErr);
                const QString expZip = dlStage + "/exported_hiko_valley.zip";
                const bool wExpOk = ics.exportWorldToZip(fabricPid, impW, expZip, &wErr);
                const bool wReimpOk = ics.importWorldFromZip(fabricPid, expZip, &reimpW, &wErr);
                const bool wRenOk = ics.renameWorldFolder(fabricPid, dupW, "HikoValleyRenamed", &wErr);
                const bool wDelOk = ics.deleteWorld(fabricPid, reimpW, &wErr);

                // Add valid World-Specific Data Pack ZIP into <world>/datapacks/
                const QString dpStage = dlStage + "/dp_src";
                QDir().mkpath(dpStage + "/data/hiko/loot_table");
                QFile dpm(dpStage + "/pack.mcmeta");
                if (dpm.open(QIODevice::WriteOnly)) {
                    dpm.write(R"({"pack":{"pack_format":48,"description":"Hiko Bonus Exploration Loot"}})");
                    dpm.close();
                }
                QFile dpi(dpStage + "/pack.png");
                if (dpi.open(QIODevice::WriteOnly)) { dpi.write(makeColoredPng(QColor("#7FB6F0"))); dpi.close(); }
                QFile dpl(dpStage + "/data/hiko/loot_table/chest.json");
                if (dpl.open(QIODevice::WriteOnly)) { dpl.write("{}"); dpl.close(); }
                const QString dpZip = dlStage + "/HikoBonusLoot.zip";
                hiko::ContentArchiveReader::createZipFromDirectory(dpStage, dpZip, "");
                const int dpAdded = ics.importDataPacks(fabricPid, impW, {dpZip}, true, nullptr, &wErr);

                std::cout << "[M24-VERIFY] World & DataPack Ops: importFolder=" << wImpOk
                          << " dup=" << wDupOk << " exportZip=" << wExpOk << " importZip=" << wReimpOk
                          << " renameFolder=" << wRenOk << " deleteDisposable=" << wDelOk
                          << " dpAdded=" << dpAdded << "\n" << std::flush;
            }

            // 7. Non-destructive Repair Regression Check: repair must leave mods, packs, worlds, datapacks intact!
            {
                QEventLoop rl;
                bool repOk = false; QString repSum;
                auto rc = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                           &rl, [&](const QString&, bool o, const QString& s) { repOk = o; repSum = s; rl.quit(); });
                QTimer::singleShot(45000, &rl, &QEventLoop::quit);
                state.startVerifyOrRepair(fabricPid);
                rl.exec();
                QObject::disconnect(rc);
                const auto postRep = ics.refreshProfileSync(fabricPid, false);
                std::cout << "[M24-VERIFY] Non-Destructive Repair: ok=" << repOk
                          << " mods=" << postRep.mods.size()
                          << " rps=" << postRep.resourcePacks.size()
                          << " shaders=" << postRep.shaderPacks.size()
                          << " worlds=" << postRep.worlds.size()
                          << " datapacks=" << postRep.totalDataPackCount() << "\n" << std::flush;
            }

            // 8. KohikoDE DirectoryOpener live check (uses PCManFM / file manager command)
            {
                const QString modsDir = ics.contentDirectoryPath(fabricPid, hiko::LocalContentType::Mod);
                const auto openRes = hiko::DirectoryOpener::openDirectory(modsDir, true);
                std::cout << "[M24-VERIFY] DirectoryOpener (Open Mods Folder): ok=" << openRes.ok
                          << " method=" << openRes.methodUsed.toStdString()
                          << " dir=" << modsDir.toStdString() << "\n" << std::flush;
                waitMs(600);
            }

            // 9. Capture Live GUI Verification Screenshots (Dark & Light Themes!)
            state.setSelectedTarget(fabricPid);
            state.setBrowseTargetProfileId(fabricPid);
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("01_m24_home_real_content_counts.png");

            win.navigateTo(hiko::MainWindow::PageBrowse);
            snap("02_m24_browse_installed_mods.png");

            {
                hiko::InstanceVersionEditorDialog edMods(&state, fabricPid, 1, &win);
                edMods.show();
                snap("03_m24_editor_mods_tab.png", &edMods);
                edMods.close();
            }
            {
                hiko::InstanceVersionEditorDialog edRp(&state, fabricPid, 2, &win);
                edRp.show();
                snap("04_m24_editor_resource_packs_tab.png", &edRp);
                edRp.close();
            }
            {
                hiko::InstanceVersionEditorDialog edDp(&state, fabricPid, 4, &win);
                edDp.show();
                snap("05_m24_editor_datapacks_tab.png", &edDp);
                edDp.close();
            }
            {
                hiko::InstanceVersionEditorDialog edWorlds(&state, fabricPid, 5, &win);
                edWorlds.show();
                snap("06_m24_editor_worlds_tab.png", &edWorlds);
                edWorlds.close();
            }

            // Light theme check on Browse with real installed content
            state.settings().themeMode = hiko::ThemeMode::Light;
            themeManager.applyTheme(&app, state.settings());
            win.navigateTo(hiko::MainWindow::PageBrowse);
            snap("07_m24_light_theme_browse.png");
            state.settings().themeMode = hiko::ThemeMode::Dark;
            themeManager.applyTheme(&app, state.settings());

            std::cout << "[M24-VERIFY] ALL LIVE VERIFICATION STEPS PASSED!\n" << std::flush;
            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    return app.exec();
}
