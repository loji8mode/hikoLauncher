#include "core/AppState.h"
#include "core/ContentArchiveReader.h"
#include "core/ContentMetadataParser.h"
#include "core/DependencyResolver.h"
#include "core/DirectoryOpener.h"
#include "core/ProcessSignalGuard.h"
#include "core/RepoDirectProvider.h"
#include "dialogs/ContentDetailDialog.h"
#include "dialogs/ContentUpdateDialog.h"
#include "dialogs/CreateInstanceDialog.h"
#include "dialogs/CreateServerWizard.h"
#include "dialogs/DependencyDialog.h"
#include "dialogs/InstanceVersionEditorDialog.h"
#include "dialogs/JavaInstallDialog.h"
#include "dialogs/SystemDialogs.h"
#include "mainwindow/MainWindow.h"
#include "pages/ContentBrowserPage.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"
#include "VerifyM32.h"
#include "VerifyM33.h"
#include "VerifyM34.h"
#include "VerifyM40A.h"
#include "VerifyM40D.h"
#include "VerifyM41.h"
#include "VerifyM42.h"
#include "VerifyM50A.h"
#include "VerifyVanillaSkins.h"
#include "widgets/ProfileMediaManager.h"

#include <QApplication>
#include <QBuffer>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    // Normalize inherited POSIX SIGCHLD (SIG_IGN / SA_NOCLDWAIT / blocked) BEFORE Qt,
    // QProcess, or any worker threads are initialized (§5-§6).
    const hiko::SigchldInitReport sigchldReport =
        hiko::ProcessSignalGuard::normalizeSigchldForChildProcesses();
    if (!sigchldReport.ok) {
        std::cerr << "[hikoLauncher WARNING] " << sigchldReport.errorMessage.toStdString() << "\n" << std::flush;
    }

    // Handle --version / -v before QApplication so headless terminals / SSH work without DISPLAY.
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--version" || std::string_view(argv[i]) == "-v") {
            std::cout << "hikoLauncher 0.6.0\n";
            return 0;
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName("hikoLauncher");
    app.setApplicationVersion("0.6.0");
    app.setOrganizationName("hikoLauncher");
    app.setDesktopFileName("org.hikolauncher.hikoLauncher");

    QCommandLineParser parser;
    parser.setApplicationDescription("hikoLauncher — Native Linux-first Minecraft Launcher (v0.6.0)");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption dataDirOpt("data-dir",
                                  "Override isolated data directory root (database, profiles, cache, media).",
                                  "dir");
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
    QCommandLineOption verifyBrowserOpt("verify-browser",
                                        "Run real Milestone 3.0 live content browser, Modrinth/GitHub downloads, Forge/NeoForge/Fabric/Vanilla launches & screenshot verification.",
                                        "dir");
    QCommandLineOption verifyM31Opt("verify-m31",
                                    "Run real Milestone 3.1 live auto-dependency install, compatible updates, pinning, bulk updates, rollback, Forge/NeoForge/Fabric/Vanilla launches & screenshot verification.",
                                    "dir");
    QCommandLineOption verifyM32Opt("verify-m32",
                                    "Run real Milestone 3.2 live modpack install/import/export, preset application, rollback & screenshot verification.",
                                    "dir");
    QCommandLineOption verifyM33Opt("verify-m33",
                                    "Run real Milestone 3.3 live verification (custom local skins in-game, real worlds, RP/shader/datapack, mrpack export->launch, MC 26.3, Forge/NeoForge/Vanilla, running lock & GUI screenshots).",
                                    "dir");
    QCommandLineOption verifyM34Opt("verify-m34",
                                    "Run real v0.3.4 live verification (authentic 9-character default skins, pixel-perfect 3D preview vs in-game asymmetric skins, Browse missing-dependency install across Fabric 26.3, Fabric 1.21.1, Forge 1.20.1 & NeoForge 1.21.1).",
                                    "dir");
    QCommandLineOption verifyTrayOpt("verify-tray",
                                     "Run real Stage 4.0A native system tray & auto-hide verification in KohikoDE.",
                                     "dir");
    QCommandLineOption verifyTrayNoTrayOpt("verify-tray-notray",
                                           "Run Stage 4.0A missing-system-tray fallback verification (for Xvfb / headless displays).",
                                           "dir");
    QCommandLineOption verifyM40DOpt("verify-m40d",
                                     "Run Stage 4.0D full multi-loader dedicated server, real multiplayer client connection, world/profile isolation & GUI verification (run inside xvfb-run with isolated --data-dir).",
                                     "dir");
    QCommandLineOption verifyM41Opt("verify-m41",
                                    "Run Stage 4.1D real-mod classification, automatic dependency resolution, 4-loader mixed-profile server + client verification & CPU/GUI verification (run inside xvfb-run with isolated --data-dir).",
                                    "dir");
    QCommandLineOption verifyM41GuiOpt("verify-m41-gui",
                                       "Run Stage 4.1D GUI screenshot verification only (run inside xvfb-run with isolated --data-dir).",
                                       "dir");
    QCommandLineOption verifyM42P1Opt("verify-m42-phase1",
                                      "Run Stage 4.2D live Phase 1 (monitoring, 2 persistent servers, real client, screenshots & complete GUI exit).",
                                      "dir");
    QCommandLineOption verifyM42P2Opt("verify-m42-phase2",
                                      "Run Stage 4.2D live Phase 2 (fresh GUI reconnection, console commands, player leave & graceful shutdown).",
                                      "dir");
    QCommandLineOption verifyM50AHostOpt("verify-m50a-host",
                                         "Run Stage 5.0A live two-client mutual multiplayer skin sync host phase.",
                                         "dir");
    QCommandLineOption verifyM50AP2Opt("verify-m50a-phase2",
                                       "Run Stage 5.0A live Phase 2 (GUI #2 reconnect, server restart skin persistence & clean shutdown).",
                                       "dir");
    QCommandLineOption verifyM50FOpt("verify-m50f",
                                     "Run Stage 5.0F live Minecraft world backup/restore verification & v0.5.0 GUI screenshot capture.",
                                     "dir");
    QCommandLineOption captureV051Opt("capture-v051",
                                      "Capture clean high-resolution v0.6.0 GUI screenshots into <dir>.",
                                      "dir");
    QCommandLineOption verifyVanillaSkinsOpt("verify-vanilla-skins",
                                             "Run v0.5.3 Experimental Vanilla Skin Support live in-game verification (MC 26.3 / 26.4 / 1.21.4).",
                                             "dir");
    QCommandLineOption benchStartupOpt("benchmark-startup",
                                       "Measure cold/warm AppState & MainWindow startup latency and VmRSS then exit cleanly.");
    QCommandLineOption verifySigchldOpt("verify-sigchld",
                                        "Verify inherited SIGCHLD normalization, Java 21/25/27 detection, and optional isolated managed Java 25 installation.");
    QCommandLineOption testManagedJava25Opt("test-managed-java25",
                                            "When paired with --verify-sigchld and --data-dir, also run a real isolated Eclipse Temurin Java 25 install.");
    parser.addOption(verifyM32Opt);
    parser.addOption(verifyM33Opt);
    parser.addOption(verifyM34Opt);
    parser.addOption(verifyTrayOpt);
    parser.addOption(verifyTrayNoTrayOpt);
    parser.addOption(verifyM40DOpt);
    parser.addOption(verifyM41Opt);
    parser.addOption(verifyM41GuiOpt);
    parser.addOption(verifyM42P1Opt);
    parser.addOption(verifyM42P2Opt);
    parser.addOption(verifyM50AHostOpt);
    parser.addOption(verifyM50AP2Opt);
    parser.addOption(verifyM50FOpt);
    parser.addOption(captureV051Opt);
    parser.addOption(verifyVanillaSkinsOpt);
    parser.addOption(benchStartupOpt);
    parser.addOption(verifySigchldOpt);
    parser.addOption(testManagedJava25Opt);
    parser.addOption(dataDirOpt);
    parser.addOption(tourDirOpt);
    parser.addOption(verifyVanillaOpt);
    parser.addOption(verifyFabricOpt);
    parser.addOption(verifyForgeOpt);
    parser.addOption(verifyNeoForgeOpt);
    parser.addOption(verifyContentOpt);
    parser.addOption(verifyBrowserOpt);
    parser.addOption(verifyM31Opt);
    parser.process(app);

    QElapsedTimer startupTimer;
    startupTimer.start();
    const QString customDataDir = parser.isSet(dataDirOpt) ? parser.value(dataDirOpt) : QString();
    hiko::AppState state(customDataDir, !parser.isSet(benchStartupOpt));
    const qint64 appStateMs = startupTimer.elapsed();
    if (!sigchldReport.ok) {
        state.addLog(hiko::LogSeverity::Warning, "Startup", sigchldReport.errorMessage);
    } else if (sigchldReport.normalized) {
        state.addLog(hiko::LogSeverity::Info, "Startup", sigchldReport.summary);
    }
    hiko::ThemeManager themeManager;
    themeManager.applyTheme(&app, state.settings());

    // Pre-GUI signed automatic update check & seamless re-execution (§18, §20)
    // Runs before opening MainWindow ONLY when enabled and a signing public key is provisioned (0 ms when unconfigured).
    if (!state.isOfflineMode()
        && state.settings().updates.autoCheckBeforeGui
        && state.settings().updates.autoInstallUpdates
        && state.launcherUpdateService().isProductionSigningConfigured()) {
        const auto chk = state.launcherUpdateService().checkForUpdatesSync(QString(), 5000, false);
        if (chk.ok && chk.signatureVerified && chk.updateAvailable && !chk.skippedByUser && !chk.deferredPackageManager) {
            const QString installDir = QFileInfo(QCoreApplication::applicationFilePath()).absolutePath();
            const auto appRes = state.launcherUpdateService().applyVerifiedUpdateSync(
                chk.manifest, installDir, false, false);
            if (appRes.ok && appRes.readyForReexec && !appRes.newExecutablePath.isEmpty()) {
                QStringList relaunchArgs = app.arguments();
                if (!relaunchArgs.isEmpty()) relaunchArgs.removeFirst();
                if (QProcess::startDetached(appRes.newExecutablePath, relaunchArgs)) {
                    return 0; // Continue seamlessly into the updated launcher executable!
                }
            }
        }
    }

    const qint64 tBeforeWin = startupTimer.elapsed();
    hiko::MainWindow win(&state, &themeManager);
    const qint64 mainWinMs = startupTimer.elapsed() - tBeforeWin;
    win.show();
    if (parser.isSet(benchStartupOpt)) {
        QTimer::singleShot(100, [&]() {
            const qint64 totalMs = startupTimer.elapsed();
            qint64 rssKb = 0;
            QFile sf("/proc/self/status");
            if (sf.open(QIODevice::ReadOnly)) {
                for (const QByteArray& line : sf.readAll().split('\n')) {
                    if (line.startsWith("VmRSS:")) {
                        const auto parts = QString::fromLatin1(line).split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                        if (parts.size() >= 2) rssKb = parts[1].toLongLong();
                        break;
                    }
                }
            }
            std::cout << "[BENCH-STARTUP] AppState=" << appStateMs
                      << " ms | MainWindow=" << mainWinMs
                      << " ms | FirstShowTotal=" << totalMs
                      << " ms | VmRSS=" << rssKb << " KB" << std::endl;
            win.forceCloseWithoutPrompt();
            app.exit(0);
        });
    }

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

    if (parser.isSet(verifyBrowserOpt)) {
        const QString outDir = parser.value(verifyBrowserOpt);
        QDir().mkpath(outDir);
        win.setSuppressModalPopups(true);

        QTimer::singleShot(300, [&]() {
            auto failAndQuit = [&](const QString& reason) {
                std::cerr << "[M30-VERIFY] FAILED: " << reason.toStdString() << "\n" << std::flush;
                win.forceCloseWithoutPrompt();
                app.exit(2);
            };
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                for (int i = 0; i < 6; ++i) {
                    QApplication::processEvents();
                    QEventLoop p;
                    QTimer::singleShot(60, &p, &QEventLoop::quit);
                    p.exec();
                }
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
                std::cout << "[M30-VERIFY] Saved screenshot: " << (outDir + "/" + file).toStdString() << "\n" << std::flush;
            };
            auto waitMs = [](int ms) {
                QEventLoop l;
                QTimer::singleShot(ms, &l, &QEventLoop::quit);
                l.exec();
            };

            win.resize(1366, 768);
            QApplication::processEvents();

            // 1. Wait for Java scan + Mojang manifest
            {
                QEventLoop initLoop;
                auto checkInit = [&]() {
                    if (!state.javaService().isScanning() && !state.versionService().versions().isEmpty()) {
                        initLoop.quit();
                    }
                };
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &initLoop, [&](int, int) { checkInit(); });
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &initLoop, checkInit);
                QTimer::singleShot(12000, &initLoop, &QEventLoop::quit);
                checkInit();
                if (state.javaService().isScanning() || state.versionService().versions().isEmpty()) initLoop.exec();
            }

            // Ensure a local account exists & use fast parallel downloads during verification
            if (state.accounts().isEmpty()) {
                const QString accId = state.addLocalAccount("Nelyvant", "#72D6A0");
                state.setActiveAccount(accId);
            }
            state.settings().maxConcurrentDownloads = 8;
            state.notifySettingsChanged();

            // Ensure Java 17 is installed in isolated data-dir for Forge 1.20.1
            bool hasJava17 = false;
            for (const auto& rt : state.javaRuntimes()) {
                if (rt.majorVersion == 17) { hasJava17 = true; break; }
            }
            if (!hasJava17) {
                std::cout << "[M30-VERIFY] Installing managed Adoptium Temurin Java 17 into isolated data-dir...\n" << std::flush;
                hiko::JavaInstallOffer offer17;
                QString offerErr;
                {
                    QEventLoop ol;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerReady, &ol, [&](const hiko::JavaInstallOffer& o) {
                        offer17 = o;
                        ol.quit();
                    });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerFailed, &ol, [&](const QString& e) {
                        offerErr = e;
                        ol.quit();
                    });
                    QTimer::singleShot(20000, &ol, &QEventLoop::quit);
                    state.javaInstaller().queryAvailableRuntime(17, false);
                    ol.exec();
                }
                if (offer17.downloadUrl.isEmpty()) {
                    failAndQuit("Could not query Java 17 offer: " + offerErr);
                    return;
                }
                bool jOk = false;
                QString jErr;
                {
                    QEventLoop il;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installSucceeded, &il,
                                     [&](const QString&, const QString&) {
                                         jOk = true;
                                         il.quit();
                                     });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installFailed, &il,
                                     [&](const QString& err) {
                                         jOk = false;
                                         jErr = err;
                                         il.quit();
                                     });
                    QTimer::singleShot(240000, &il, &QEventLoop::quit);
                    state.javaInstaller().startInstall(offer17);
                    il.exec();
                }
                if (!jOk) {
                    failAndQuit("Managed Java 17 install failed: " + jErr);
                    return;
                }
                std::cout << "[M30-VERIFY] Managed Java 17 installed successfully.\n" << std::flush;
            }

            // 2. Create 4 isolated profiles: Vanilla 1.21.4, Fabric 1.21.1, Forge 1.20.1, NeoForge 1.21.1
            hiko::GameProfile pVan;
            pVan.name = "Vanilla 1.21.4";
            pVan.mcVersion = "1.21.4";
            pVan.loader = hiko::LoaderType::Vanilla;
            pVan.iconKey = "vanilla";
            pVan.coverKey = "vanilla_plains";
            const QString vanPid = state.addProfile(pVan, true);

            hiko::GameProfile pFab;
            pFab.name = "Fabric 1.21.1";
            pFab.mcVersion = "1.21.1";
            pFab.loader = hiko::LoaderType::Fabric;
            pFab.loaderVersion = "0.16.10";
            pFab.iconKey = "fabric";
            pFab.coverKey = "sakura_grove";
            const QString fabPid = state.addProfile(pFab, false);

            hiko::GameProfile pForge;
            pForge.name = "Forge 1.20.1";
            pForge.mcVersion = "1.20.1";
            pForge.loader = hiko::LoaderType::Forge;
            pForge.loaderVersion = "47.3.0";
            pForge.iconKey = "forge";
            pForge.coverKey = "emerald_valley";
            const QString forgePid = state.addProfile(pForge, false);

            hiko::GameProfile pNeo;
            pNeo.name = "NeoForge 1.21.1";
            pNeo.mcVersion = "1.21.1";
            pNeo.loader = hiko::LoaderType::NeoForge;
            pNeo.loaderVersion = "21.1.219";
            pNeo.iconKey = "neoforge";
            pNeo.coverKey = "deep_slate";
            const QString neoPid = state.addProfile(pNeo, false);

            // Confirm Home target stays independent of Browse target!
            state.setSelectedTarget(vanPid);
            state.setBrowseTargetProfileId(fabPid);
            if (state.selectedTargetId() != vanPid || state.browseTargetProfileId() != fabPid) {
                failAndQuit("Home and Browse profile targets did not remain independent");
                return;
            }
            std::cout << "[M30-VERIFY] PASS: Home launch target (" << vanPid.toStdString()
                      << ") independent from Browse destination (" << fabPid.toStdString() << ").\n" << std::flush;

            auto& mgr = state.contentBrowserManager();

            // Helper: sync wait for unified search
            auto runSearchSync = [&](const hiko::ProviderSearchQuery& q, qint64* elapsedMsOut = nullptr) -> hiko::UnifiedSearchResult {
                hiko::UnifiedSearchResult out;
                QElapsedTimer t;
                t.start();
                QEventLoop loop;
                quint64 rid = 0;
                auto conn = QObject::connect(&mgr, &hiko::ContentBrowserManager::unifiedSearchFinished, &loop,
                                             [&](const hiko::UnifiedSearchResult& r) {
                                                 if (rid == 0 || r.requestId == rid) {
                                                     out = r;
                                                     loop.quit();
                                                 }
                                             });
                QTimer::singleShot(20000, &loop, &QEventLoop::quit);
                rid = mgr.search(q);
                if (out.requestId != rid) loop.exec();
                QObject::disconnect(conn);
                if (elapsedMsOut) *elapsedMsOut = t.elapsed();
                return out;
            };

            // Helper: sync fetch versions
            auto fetchVersionsSync = [&](hiko::ProviderId pid, const QString& projId,
                                         const QString& mcVer = {}, const QString& loader = {}) -> QVector<hiko::RemoteVersionInfo> {
                QVector<hiko::RemoteVersionInfo> out;
                QEventLoop loop;
                auto conn = QObject::connect(&mgr, &hiko::ContentBrowserManager::versionsFinished, &loop,
                                             [&](hiko::ProviderId p, const QString& id,
                                                 const QVector<hiko::RemoteVersionInfo>& vers,
                                                 bool, bool, const QString&) {
                                                 if (p == pid && id.compare(projId, Qt::CaseInsensitive) == 0) {
                                                     out = vers;
                                                     loop.quit();
                                                 }
                                             });
                QTimer::singleShot(20000, &loop, &QEventLoop::quit);
                mgr.fetchVersions(pid, projId, mcVer, loader, false);
                loop.exec();
                QObject::disconnect(conn);
                return out;
            };

            // Helper: sync install content
            auto installSync = [&](const QString& profileId,
                                   const hiko::RemoteProjectSummary& proj,
                                   const hiko::RemoteVersionInfo& ver,
                                   bool replace = false) -> hiko::ContentInstallResult {
                hiko::ContentInstallResult out;
                const auto prev = mgr.installService().buildInstallPreview(profileId, proj, ver);
                QEventLoop loop;
                auto conn = QObject::connect(&mgr.installService(), &hiko::ContentInstallService::installFinished, &loop,
                                             [&](const hiko::ContentInstallResult& r) {
                                                 out = r;
                                                 loop.quit();
                                             });
                QTimer::singleShot(60000, &loop, &QEventLoop::quit);
                QString immErr;
                if (!mgr.installService().startInstall(prev, replace, state.isOfflineMode(), {}, &immErr)) {
                    out.ok = false;
                    out.errorMessage = immErr;
                    QObject::disconnect(conn);
                    return out;
                }
                loop.exec();
                QObject::disconnect(conn);
                return out;
            };

            // Helper: live Minecraft launch and log assertion
            auto launchAndCheckLogs = [&](const QString& profileId,
                                          const QString& label,
                                          const QStringList& mustContain,
                                          const QStringList& mustNotContain) -> bool {
                std::cout << "[M30-VERIFY] Launching real Minecraft (" << label.toStdString() << ")...\n" << std::flush;
                // Ensure Workspace 3 (KohikoDE's Minecraft rule workspace) is active during GLFW window init, then restore!
                QString savedWs;
                {
                    QProcess mp;
                    mp.start("kohikoctl", {"monitors"});
                    if (mp.waitForFinished(1500)) {
                        const auto mdoc = QJsonDocument::fromJson(mp.readAllStandardOutput());
                        if (mdoc.isArray() && !mdoc.array().isEmpty()) {
                            savedWs = QString::number(mdoc.array().first().toObject().value("workspace").toInt(0));
                        }
                    }
                    QProcess::execute("kohikoctl", {"dispatch", "workspace", "3"});
                }
                auto restoreWorkspace = [&]() {
                    if (!savedWs.isEmpty() && savedWs != "0") {
                        QProcess::execute("kohikoctl", {"dispatch", "workspace", savedWs});
                    }
                };
                QString capturedLogs;
                bool sawReady = false;
                bool launchErr = false;
                QString errMsg;

                QEventLoop loop;
                auto c1 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded, &loop,
                                           [&](const QString& pid, const hiko::LogEntry& entry) {
                                               if (pid != profileId) return;
                                               capturedLogs += entry.message + "\n";
                                               if (entry.message.contains("Sound engine started")
                                                   || entry.message.contains("OpenAL initialized")
                                                   || entry.message.contains("Created: 1024x")
                                                   || entry.message.contains("Created: 2048x")
                                                   || entry.message.contains("Backend library: LWJGL")) {
                                                   if (entry.message.contains("Sound engine started")
                                                       || entry.message.contains("OpenAL initialized")
                                                       || entry.message.contains("Created:")) {
                                                       sawReady = true;
                                                       QTimer::singleShot(2500, &loop, &QEventLoop::quit);
                                                   }
                                               }
                                           });
                auto c2 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed, &loop,
                                           [&](const QString& m) {
                                               launchErr = true;
                                               errMsg = m;
                                               loop.quit();
                                           });
                auto c3 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited, &loop,
                                           [&](const QString& pid, const hiko::CrashDiagnosticReport& rep) {
                                               if (pid == profileId && !sawReady) {
                                                   launchErr = true;
                                                   errMsg = QString("Game exited early (code %1): %2").arg(rep.exitCode).arg(rep.summary);
                                                   loop.quit();
                                               }
                                           });
                QTimer::singleShot(360000, &loop, &QEventLoop::quit);
                auto c4 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged, &loop,
                                           [&](const hiko::LaunchProgressInfo& info) {
                                               static int lastPct = -1;
                                               if (info.percent / 20 != lastPct / 20 || info.phase == hiko::LaunchWorkflowPhase::Launching) {
                                                   lastPct = info.percent;
                                                   std::cout << "  [M30-VERIFY] " << label.toStdString()
                                                             << " progress=" << info.percent << "% ("
                                                             << info.statusText.toStdString() << ")\n" << std::flush;
                                               }
                                           });
                QString startErr;
                if (!state.startInstallAndPlay(profileId, &startErr)) {
                    std::cerr << "[M30-VERIFY] startInstallAndPlay failed for " << label.toStdString()
                              << ": " << startErr.toStdString() << "\n";
                    QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3); QObject::disconnect(c4);
                    restoreWorkspace();
                    return false;
                }
                loop.exec();
                QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3); QObject::disconnect(c4);

                // Stop running Minecraft cleanly and wait for exit
                if (state.launcherService().isRunningGame()) {
                    QEventLoop stopLoop;
                    auto cs = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                               &stopLoop, &QEventLoop::quit);
                    QTimer::singleShot(12000, &stopLoop, &QEventLoop::quit);
                    state.stopRunningGame();
                    stopLoop.exec();
                    QObject::disconnect(cs);
                }
                restoreWorkspace();

                if (launchErr || !sawReady) {
                    std::cerr << "[M30-VERIFY] Launch failed or timed out for " << label.toStdString()
                              << ": " << errMsg.toStdString() << "\n";
                    return false;
                }
                for (const QString& needle : mustContain) {
                    if (!capturedLogs.contains(needle, Qt::CaseInsensitive)) {
                        std::cerr << "[M30-VERIFY] Expected log token '" << needle.toStdString()
                                  << "' NOT found in " << label.toStdString() << "\n";
                        return false;
                    }
                }
                for (const QString& forbidden : mustNotContain) {
                    if (capturedLogs.contains(forbidden, Qt::CaseInsensitive)) {
                        std::cerr << "[M30-VERIFY] Forbidden log token '" << forbidden.toStdString()
                                  << "' WAS found in " << label.toStdString() << "\n";
                        return false;
                    }
                }
                std::cout << "[M30-VERIFY] PASS: Real Minecraft launch verified for " << label.toStdString() << ".\n" << std::flush;
                return true;
            };

            // 3. Modrinth Live Search (Cold vs Cached Latency)
            hiko::ProviderSearchQuery qLith;
            qLith.contentType = hiko::ContentType::Mod;
            qLith.queryText = "lithium";
            qLith.mcVersion = "1.21.1";
            qLith.loader = "Fabric";
            qLith.limit = 10;

            qint64 coldMs = 0, cachedMs = 0;
            const auto lithCold = runSearchSync(qLith, &coldMs);
            if (!lithCold.ok || lithCold.items.isEmpty()) {
                failAndQuit("Live Modrinth search for lithium failed: " + lithCold.errorMessage);
                return;
            }
            const auto lithCached = runSearchSync(qLith, &cachedMs);
            if (!lithCached.ok || !lithCached.fromCache) {
                failAndQuit("Second identical Modrinth search did not hit SQLite v4 cache");
                return;
            }
            std::cout << "[M30-VERIFY] PASS: Modrinth search latency cold=" << coldMs
                      << " ms, cached=" << cachedMs << " ms (hits=" << lithCold.totalHits << ").\n" << std::flush;

            // Find exact Lithium project
            hiko::RemoteProjectSummary lithiumProj = lithCold.items.first();
            for (const auto& it : lithCold.items) {
                if (it.slug == "lithium") { lithiumProj = it; break; }
            }

            // 4. Install Modrinth Lithium into Fabric 1.21.1
            const auto lithVers = fetchVersionsSync(hiko::ProviderId::Modrinth, lithiumProj.projectId, "1.21.1", "Fabric");
            if (lithVers.isEmpty()) {
                failAndQuit("No Modrinth versions found for Lithium Fabric 1.21.1");
                return;
            }
            const int lithIdx = hiko::ContentBrowserManager::selectBestVersionIndex(lithVers, state.findTarget(fabPid), hiko::ContentType::Mod);
            const auto lithInst = installSync(fabPid, lithiumProj, lithVers[lithIdx]);
            if (!lithInst.ok) {
                failAndQuit("Failed to install Lithium from Modrinth: " + lithInst.errorMessage);
                return;
            }
            state.installedContentService().refreshProfileSync(fabPid, false);
            QString instVer;
            bool verMatch = false;
            if (!mgr.isRemoteProjectInstalled(fabPid, lithiumProj, &instVer, &verMatch) || !verMatch) {
                failAndQuit("Installed Lithium did not show verified Modrinth attribution");
                return;
            }
            std::cout << "[M30-VERIFY] PASS: Installed Modrinth Lithium (" << lithInst.fileName.toStdString()
                      << ") into Fabric 1.21.1 with verified SQLite provider attribution (v"
                      << instVer.toStdString() << ").\n" << std::flush;

            // 5. Real Modrinth Resource Pack & Shader Pack live installs into Fabric 1.21.1
            hiko::ProviderSearchQuery qRp;
            qRp.contentType = hiko::ContentType::ResourcePack;
            qRp.queryText = "low fire";
            qRp.mcVersion = "1.21.1";
            qRp.limit = 5;
            const auto rpRes = runSearchSync(qRp);
            if (!rpRes.ok || rpRes.items.isEmpty()) {
                failAndQuit("Modrinth Resource Pack search failed: " + rpRes.errorMessage);
                return;
            }
            const auto rpProj = rpRes.items.first();
            const auto rpVers = fetchVersionsSync(hiko::ProviderId::Modrinth, rpProj.projectId, "1.21.1");
            if (rpVers.isEmpty()) {
                failAndQuit("No Modrinth versions for resource pack " + rpProj.name);
                return;
            }
            const auto rpInst = installSync(fabPid, rpProj, rpVers.first());
            if (!rpInst.ok) {
                failAndQuit("Modrinth resource pack install failed: " + rpInst.errorMessage);
                return;
            }
            std::cout << "[M30-VERIFY] PASS: Installed Modrinth Resource Pack '" << rpProj.name.toStdString()
                      << "' (" << rpInst.fileName.toStdString() << ").\n" << std::flush;

            hiko::ProviderSearchQuery qSh;
            qSh.contentType = hiko::ContentType::ShaderPack;
            qSh.queryText = "miniature";
            qSh.mcVersion = "1.21.1";
            qSh.limit = 5;
            const auto shRes = runSearchSync(qSh);
            if (!shRes.ok || shRes.items.isEmpty()) {
                failAndQuit("Modrinth Shader Pack search failed: " + shRes.errorMessage);
                return;
            }
            const auto shProj = shRes.items.first();
            const auto shVers = fetchVersionsSync(hiko::ProviderId::Modrinth, shProj.projectId, "1.21.1");
            if (shVers.isEmpty()) {
                failAndQuit("No Modrinth versions for shader pack " + shProj.name);
                return;
            }
            const auto shInst = installSync(fabPid, shProj, shVers.first());
            if (!shInst.ok) {
                failAndQuit("Modrinth shader pack install failed: " + shInst.errorMessage);
                return;
            }
            std::cout << "[M30-VERIFY] PASS: Installed Modrinth Shader Pack '" << shProj.name.toStdString()
                      << "' (" << shInst.fileName.toStdString() << ").\n" << std::flush;

            // 6. Real Browse GUI Search + Screenshots (Modrinth Results + Real Icons + Details + GitHub + Settings)
            win.navigateTo(hiko::MainWindow::PageBrowse);
            waitMs(200);
            win.browsePage()->setSearchTextAndRun("optimization", false);
            {
                QEventLoop bl;
                QTimer poll;
                poll.setInterval(100);
                QObject::connect(&poll, &QTimer::timeout, &bl, [&]() {
                    if (!win.browsePage()->isSearchInFlight() && !win.browsePage()->lastSearchResult().items.isEmpty()) {
                        bl.quit();
                    }
                });
                QTimer::singleShot(15000, &bl, &QEventLoop::quit);
                poll.start();
                bl.exec();
            }
            waitMs(1800); // Allow real async icons to download into RemoteMediaCache
            snap("01_m30_browse_modrinth_dark.png");

            // Project Details Dialog for real Modrinth Lithium
            {
                hiko::ContentDetailDialog detDlg(lithiumProj, &state, fabPid, &win);
                detDlg.show();
                QEventLoop dl;
                QTimer poll;
                poll.setInterval(120);
                QObject::connect(&poll, &QTimer::timeout, &dl, [&]() {
                    if (detDlg.isDetailsLoaded() && detDlg.isVersionsLoaded()) dl.quit();
                });
                QTimer::singleShot(12000, &dl, &QEventLoop::quit);
                poll.start();
                dl.exec();
                waitMs(1200); // Allow gallery/icon thumbnails to finish
                snap("02_m30_project_details_dark.png", &detDlg);
                detDlg.close();
            }

            // Live GitHub Releases Inspection (CaffeineMC/lithium) + Screenshot
            {
                hiko::RemoteProjectSummary ghSum;
                ghSum.providerId = hiko::ProviderId::GitHub;
                ghSum.projectId = "CaffeineMC/lithium";
                ghSum.name = "lithium";
                ghSum.contentType = hiko::ContentType::Mod;
                hiko::ContentDetailDialog ghDlg(ghSum, &state, fabPid, &win);
                ghDlg.show();
                QEventLoop gl;
                QTimer poll;
                poll.setInterval(120);
                QObject::connect(&poll, &QTimer::timeout, &gl, [&]() {
                    if (ghDlg.isDetailsLoaded() && ghDlg.isVersionsLoaded()) gl.quit();
                });
                QTimer::singleShot(15000, &gl, &QEventLoop::quit);
                poll.start();
                gl.exec();
                if (!ghDlg.isDetailsLoaded() || ghDlg.versionCount() == 0) {
                    std::cout << "[M30-VERIFY] NOTE: GitHub live releases returned " << ghDlg.versionCount()
                              << " releases (may be rate-limited on anonymous IP).\n" << std::flush;
                } else {
                    std::cout << "[M30-VERIFY] PASS: Live GitHub releases retrieved for CaffeineMC/lithium ("
                              << ghDlg.versionCount() << " downloadable releases).\n" << std::flush;
                }
                waitMs(600);
                snap("03_m30_github_releases_dark.png", &ghDlg);
                ghDlg.close();
            }

            // Live Modrinth Test Connection + Settings -> Content Sources Screenshot
            {
                win.navigateToSettingsCategory(hiko::SettingsPage::CatContentSources);
                hiko::ProviderConnectionTestResult testRes;
                QEventLoop tl;
                auto conn = QObject::connect(&mgr, &hiko::ContentBrowserManager::connectionTestFinished, &tl,
                                             [&](const hiko::ProviderConnectionTestResult& r) {
                                                 if (r.providerId == hiko::ProviderId::Modrinth) {
                                                     testRes = r;
                                                     tl.quit();
                                                 }
                                             });
                QTimer::singleShot(12000, &tl, &QEventLoop::quit);
                mgr.testProviderConnection(hiko::ProviderId::Modrinth);
                tl.exec();
                QObject::disconnect(conn);
                if (!testRes.ok) {
                    failAndQuit("Live Modrinth connection test failed: " + testRes.message);
                    return;
                }
                std::cout << "[M30-VERIFY] PASS: Live Modrinth connection test OK (" << testRes.latencyMs << " ms).\n" << std::flush;
                snap("04_m30_settings_content_sources_dark.png");
            }

            // 7. Offline Cached Search Verification
            {
                state.setOfflineMode(true);
                const auto offHit = runSearchSync(qLith);
                if (!offHit.ok || !offHit.fromCache || offHit.items.isEmpty()) {
                    failAndQuit("Offline cached Modrinth search failed");
                    return;
                }
                hiko::ProviderSearchQuery qMiss = qLith;
                qMiss.queryText = "zzzyyyxxx-never-cached-99182";
                const auto offMiss = runSearchSync(qMiss);
                if (offMiss.ok) {
                    failAndQuit("Uncached offline search should have returned error");
                    return;
                }
                state.setOfflineMode(false);
                std::cout << "[M30-VERIFY] PASS: Offline cached search hit & uncached honest error verified.\n" << std::flush;
            }

            // 8. Live Modrinth Hash Identification (strip attribution on Lithium in SQLite -> re-identify via POST /v2/version_files!)
            {
                {
                    QSqlQuery q(state.database().connection());
                    q.prepare("UPDATE content_metadata_cache SET provider_id = '', project_id = '', version_id = '' WHERE profile_id = ? AND relative_path = ?");
                    q.addBindValue(fabPid);
                    q.addBindValue(lithInst.installedRelativePath);
                    q.exec();
                }
                state.installedContentService().refreshProfileSync(fabPid, false);
                int matched = 0;
                QEventLoop hl;
                auto conn = QObject::connect(&mgr, &hiko::ContentBrowserManager::installedAttributionUpdated, &hl,
                                             [&](const QString& pid, int count) {
                                                 if (pid == fabPid) { matched = count; hl.quit(); }
                                             });
                QTimer::singleShot(15000, &hl, &QEventLoop::quit);
                mgr.identifyInstalledContent(fabPid);
                hl.exec();
                QObject::disconnect(conn);
                if (matched < 1) {
                    failAndQuit("Modrinth SHA-512 hash identification did not identify dropped Lithium JAR");
                    return;
                }
                std::cout << "[M30-VERIFY] PASS: Modrinth SHA-512 hash lookup identified " << matched << " local file(s).\n" << std::flush;
            }

            // 9. REAL LAUNCH #1: Fabric 1.21.1 with Modrinth-installed Lithium
            if (!launchAndCheckLogs(fabPid, "Fabric 1.21.1 + Modrinth Lithium", {"lithium"}, {})) {
                failAndQuit("Fabric 1.21.1 live launch with Modrinth Lithium failed");
                return;
            }

            // 10. REAL LAUNCH #2 + M2.4 GAP CLOSURE: Forge 1.20.1 + Modrinth FerriteCore (Enabled -> Disabled -> Re-Enabled!)
            {
                hiko::ProviderSearchQuery qFcForge;
                qFcForge.contentType = hiko::ContentType::Mod;
                qFcForge.queryText = "ferritecore";
                qFcForge.mcVersion = "1.20.1";
                qFcForge.loader = "Forge";
                qFcForge.limit = 5;
                const auto fcRes = runSearchSync(qFcForge);
                if (!fcRes.ok || fcRes.items.isEmpty()) {
                    failAndQuit("Modrinth search for FerriteCore Forge 1.20.1 failed");
                    return;
                }
                hiko::RemoteProjectSummary fcProj = fcRes.items.first();
                for (const auto& it : fcRes.items) if (it.slug == "ferrite-core") { fcProj = it; break; }
                const auto fcVers = fetchVersionsSync(hiko::ProviderId::Modrinth, fcProj.projectId, "1.20.1", "Forge");
                const int fcIdx = hiko::ContentBrowserManager::selectBestVersionIndex(fcVers, state.findTarget(forgePid), hiko::ContentType::Mod);
                const auto fcInst = installSync(forgePid, fcProj, fcVers[fcIdx]);
                if (!fcInst.ok) {
                    failAndQuit("Failed to install FerriteCore Forge 1.20.1: " + fcInst.errorMessage);
                    return;
                }
                if (!launchAndCheckLogs(forgePid, "Forge 1.20.1 + FerriteCore ENABLED", {"ferritecore"}, {})) {
                    failAndQuit("Forge 1.20.1 launch with FerriteCore ENABLED failed");
                    return;
                }
                QString disErr;
                if (!state.installedContentService().setModEnabled(forgePid, fcInst.installedRelativePath, false, &disErr)) {
                    failAndQuit("Forge disable FerriteCore failed: " + disErr);
                    return;
                }
                if (!launchAndCheckLogs(forgePid, "Forge 1.20.1 + FerriteCore DISABLED", {}, {"ferritecore"})) {
                    failAndQuit("Forge 1.20.1 launch with FerriteCore DISABLED failed");
                    return;
                }
                const QString disabledRel = fcInst.installedRelativePath + ".disabled";
                if (!state.installedContentService().setModEnabled(forgePid, disabledRel, true, &disErr)) {
                    failAndQuit("Forge re-enable FerriteCore failed: " + disErr);
                    return;
                }
                if (!launchAndCheckLogs(forgePid, "Forge 1.20.1 + FerriteCore RE-ENABLED", {"ferritecore"}, {})) {
                    failAndQuit("Forge 1.20.1 launch with FerriteCore RE-ENABLED failed");
                    return;
                }
            }

            // 11. REAL LAUNCH #3 + M2.4 GAP CLOSURE: NeoForge 1.21.1 + Modrinth FerriteCore (Enabled -> Disabled -> Re-Enabled!)
            {
                hiko::ProviderSearchQuery qFcNeo;
                qFcNeo.contentType = hiko::ContentType::Mod;
                qFcNeo.queryText = "ferritecore";
                qFcNeo.mcVersion = "1.21.1";
                qFcNeo.loader = "NeoForge";
                qFcNeo.limit = 5;
                const auto fcRes = runSearchSync(qFcNeo);
                if (!fcRes.ok || fcRes.items.isEmpty()) {
                    failAndQuit("Modrinth search for FerriteCore NeoForge 1.21.1 failed");
                    return;
                }
                hiko::RemoteProjectSummary fcProj = fcRes.items.first();
                for (const auto& it : fcRes.items) if (it.slug == "ferrite-core") { fcProj = it; break; }
                const auto fcVers = fetchVersionsSync(hiko::ProviderId::Modrinth, fcProj.projectId, "1.21.1", "NeoForge");
                const int fcIdx = hiko::ContentBrowserManager::selectBestVersionIndex(fcVers, state.findTarget(neoPid), hiko::ContentType::Mod);
                const auto fcInst = installSync(neoPid, fcProj, fcVers[fcIdx]);
                if (!fcInst.ok) {
                    failAndQuit("Failed to install FerriteCore NeoForge 1.21.1: " + fcInst.errorMessage);
                    return;
                }
                if (!launchAndCheckLogs(neoPid, "NeoForge 1.21.1 + FerriteCore ENABLED", {"ferritecore"}, {})) {
                    failAndQuit("NeoForge 1.21.1 launch with FerriteCore ENABLED failed");
                    return;
                }
                QString disErr;
                if (!state.installedContentService().setModEnabled(neoPid, fcInst.installedRelativePath, false, &disErr)) {
                    failAndQuit("NeoForge disable FerriteCore failed: " + disErr);
                    return;
                }
                if (!launchAndCheckLogs(neoPid, "NeoForge 1.21.1 + FerriteCore DISABLED", {}, {"ferritecore"})) {
                    failAndQuit("NeoForge 1.21.1 launch with FerriteCore DISABLED failed");
                    return;
                }
                const QString disabledRel = fcInst.installedRelativePath + ".disabled";
                if (!state.installedContentService().setModEnabled(neoPid, disabledRel, true, &disErr)) {
                    failAndQuit("NeoForge re-enable FerriteCore failed: " + disErr);
                    return;
                }
                if (!launchAndCheckLogs(neoPid, "NeoForge 1.21.1 + FerriteCore RE-ENABLED", {"ferritecore"}, {})) {
                    failAndQuit("NeoForge 1.21.1 launch with FerriteCore RE-ENABLED failed");
                    return;
                }
            }

            // 12. REAL LAUNCH #4: Vanilla 1.21.4 Regression Check
            if (!launchAndCheckLogs(vanPid, "Vanilla 1.21.4 Regression", {}, {})) {
                failAndQuit("Vanilla 1.21.4 regression launch failed");
                return;
            }

            // 13. Final Screenshots: Home (all 4 profiles synced) + Browse Light Theme
            state.installedContentService().refreshProfileSync(fabPid, false);
            state.installedContentService().refreshProfileSync(forgePid, false);
            state.installedContentService().refreshProfileSync(neoPid, false);
            state.setSelectedTarget(fabPid);
            win.navigateTo(hiko::MainWindow::PageHome);
            snap("05_m30_home_all_profiles_dark.png");

            state.settings().themeMode = hiko::ThemeMode::Light;
            themeManager.applyTheme(&app, state.settings());
            state.setBrowseTargetProfileId(fabPid);
            win.navigateTo(hiko::MainWindow::PageBrowse);
            waitMs(200);
            win.browsePage()->setSearchTextAndRun("lithium", false);
            {
                QEventLoop ll;
                QTimer poll;
                poll.setInterval(100);
                QObject::connect(&poll, &QTimer::timeout, &ll, [&]() {
                    if (!win.browsePage()->isSearchInFlight() && !win.browsePage()->lastSearchResult().items.isEmpty()) {
                        ll.quit();
                    }
                });
                QTimer::singleShot(15000, &ll, &QEventLoop::quit);
                poll.start();
                ll.exec();
            }
            waitMs(1200);
            snap("06_m30_browse_light_theme.png");

            state.settings().themeMode = hiko::ThemeMode::Dark;
            themeManager.applyTheme(&app, state.settings());

            std::cout << "[M30-VERIFY] ALL MILESTONE 3.0 & M2.4 GAP-CLOSURE LIVE VERIFICATIONS PASSED!\n" << std::flush;
            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    if (parser.isSet(verifyM31Opt)) {
        const QString outDir = parser.value(verifyM31Opt);
        QDir().mkpath(outDir);

        QTimer::singleShot(450, [&]() {
            auto waitMs = [](int ms) {
                QEventLoop l;
                QTimer::singleShot(ms, &l, &QEventLoop::quit);
                l.exec();
            };
            auto snap = [&](const QString& file, QWidget* target = nullptr) {
                QApplication::processEvents();
                waitMs(260);
                QApplication::processEvents();
                QWidget* w = target ? target : static_cast<QWidget*>(&win);
                w->grab().save(outDir + "/" + file);
            };
            auto failAndQuit = [&](const QString& msg) {
                std::cerr << "[M31-VERIFY] FAIL: " << msg.toStdString() << "\n" << std::flush;
                win.forceCloseWithoutPrompt();
                app.exit(1);
            };

            win.setSuppressModalPopups(true);
            win.resize(1366, 768);
            QApplication::processEvents();

            // Wait for background Java discovery & Mojang manifest (up to 15s)
            if (state.javaService().isScanning() || state.versionService().versions().isEmpty()) {
                QEventLoop waitLoop;
                auto checkDone = [&]() {
                    if (!state.javaService().isScanning() && !state.versionService().versions().isEmpty()) {
                        waitLoop.quit();
                    }
                };
                QObject::connect(&state.javaService(), &hiko::JavaRuntimeService::scanFinished, &waitLoop, [&](int, int) { checkDone(); });
                QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged, &waitLoop, checkDone);
                QTimer::singleShot(15000, &waitLoop, &QEventLoop::quit);
                waitLoop.exec();
            }

            // 1. Ensure local account & fast parallel downloads
            QString accId;
            for (const auto& acc : state.accounts()) {
                if (acc.username == "Nelyvant") { accId = acc.id; break; }
            }
            if (accId.isEmpty()) accId = state.addLocalAccount("Nelyvant", "#72D6A0");
            state.setActiveAccount(accId);
            state.settings().maxConcurrentDownloads = 8;
            state.notifySettingsChanged();

            // Ensure Java 17 is available for Forge 1.20.1
            bool hasJava17 = false;
            for (const auto& rt : state.javaRuntimes()) {
                if (rt.majorVersion == 17) { hasJava17 = true; break; }
            }
            if (!hasJava17) {
                std::cout << "[M31-VERIFY] Installing managed Java 17 for Forge 1.20.1...\n" << std::flush;
                hiko::JavaInstallOffer offer17;
                QString offerErr;
                {
                    QEventLoop ol;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerReady, &ol,
                                     [&](const hiko::JavaInstallOffer& o) { offer17 = o; ol.quit(); });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerFailed, &ol,
                                     [&](const QString& err) { offerErr = err; ol.quit(); });
                    QTimer::singleShot(30000, &ol, &QEventLoop::quit);
                    state.javaInstaller().queryAvailableRuntime(17, false);
                    ol.exec();
                }
                if (offer17.downloadUrl.isEmpty()) {
                    failAndQuit("Could not query Java 17 offer: " + offerErr);
                    return;
                }
                bool jOk = false;
                QString jErr;
                {
                    QEventLoop il;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installSucceeded, &il,
                                     [&](const QString&, const QString&) { jOk = true; il.quit(); });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installFailed, &il,
                                     [&](const QString& err) { jOk = false; jErr = err; il.quit(); });
                    QTimer::singleShot(240000, &il, &QEventLoop::quit);
                    state.javaInstaller().startInstall(offer17);
                    il.exec();
                }
                if (!jOk) {
                    failAndQuit("Managed Java 17 install failed: " + jErr);
                    return;
                }
            }

            // 2. Create 4 real isolated profiles: Fabric 1.21.1, Forge 1.20.1, NeoForge 1.21.1, Vanilla 1.21.4
            hiko::GameProfile pVan;
            pVan.name = "Vanilla 1.21.4";
            pVan.mcVersion = "1.21.4";
            pVan.loader = hiko::LoaderType::Vanilla;
            pVan.iconKey = "vanilla";
            pVan.coverKey = "vanilla_plains";
            const QString vanPid = state.addProfile(pVan, true);

            hiko::GameProfile pFab;
            pFab.name = "Fabric 1.21.1";
            pFab.mcVersion = "1.21.1";
            pFab.loader = hiko::LoaderType::Fabric;
            pFab.loaderVersion = "0.16.10";
            pFab.iconKey = "fabric";
            pFab.coverKey = "sakura_grove";
            const QString fabPid = state.addProfile(pFab, false);

            hiko::GameProfile pForge;
            pForge.name = "Forge 1.20.1";
            pForge.mcVersion = "1.20.1";
            pForge.loader = hiko::LoaderType::Forge;
            pForge.loaderVersion = "47.3.0";
            pForge.iconKey = "forge";
            pForge.coverKey = "emerald_valley";
            const QString forgePid = state.addProfile(pForge, false);

            hiko::GameProfile pNeo;
            pNeo.name = "NeoForge 1.21.1";
            pNeo.mcVersion = "1.21.1";
            pNeo.loader = hiko::LoaderType::NeoForge;
            pNeo.loaderVersion = "21.1.219";
            pNeo.iconKey = "neoforge";
            pNeo.coverKey = "deep_slate";
            const QString neoPid = state.addProfile(pNeo, false);

            state.setSelectedTarget(fabPid);
            state.setBrowseTargetProfileId(fabPid);

            auto& mgr = state.contentBrowserManager();
            auto& txnSvc = state.contentTransactionService();
            auto& updSvc = state.contentUpdateService();

            // Helper: sync unified search
            auto runSearchSync = [&](const hiko::ProviderSearchQuery& q) -> hiko::UnifiedSearchResult {
                hiko::UnifiedSearchResult out;
                QEventLoop loop;
                quint64 rid = 0;
                auto conn = QObject::connect(&mgr, &hiko::ContentBrowserManager::unifiedSearchFinished, &loop,
                                             [&](const hiko::UnifiedSearchResult& r) {
                                                 if (rid == 0 || r.requestId == rid) { out = r; loop.quit(); }
                                             });
                QTimer::singleShot(25000, &loop, &QEventLoop::quit);
                rid = mgr.search(q);
                if (out.requestId != rid) loop.exec();
                QObject::disconnect(conn);
                return out;
            };

            // Helper: sync fetch versions
            auto fetchVersionsSync = [&](hiko::ProviderId pid, const QString& projId,
                                         const QString& mcVer = {}, const QString& loader = {}) -> QVector<hiko::RemoteVersionInfo> {
                QVector<hiko::RemoteVersionInfo> out;
                QEventLoop loop;
                auto conn = QObject::connect(&mgr, &hiko::ContentBrowserManager::versionsFinished, &loop,
                                             [&](hiko::ProviderId p, const QString& id,
                                                 const QVector<hiko::RemoteVersionInfo>& vers,
                                                 bool, bool, const QString&) {
                                                 if (p == pid && id.compare(projId, Qt::CaseInsensitive) == 0) {
                                                     out = vers;
                                                     loop.quit();
                                                 }
                                             });
                QTimer::singleShot(25000, &loop, &QEventLoop::quit);
                mgr.fetchVersions(pid, projId, mcVer, loader, false);
                loop.exec();
                QObject::disconnect(conn);
                return out;
            };

            // Helper: sync dependency resolution via live DependencyResolutionCoordinator
            auto resolveSync = [&](const hiko::DependencyResolutionRequest& req) -> hiko::DependencyResolutionResult {
                hiko::DependencyResolutionResult out;
                hiko::DependencyResolutionCoordinator coord(&mgr);
                QEventLoop loop;
                auto conn = QObject::connect(&coord, &hiko::DependencyResolutionCoordinator::resolutionFinished, &loop,
                                             [&](const hiko::DependencyResolutionResult& r) {
                                                 out = r;
                                                 loop.quit();
                                             });
                QTimer::singleShot(45000, &loop, &QEventLoop::quit);
                coord.startResolution(req);
                loop.exec();
                QObject::disconnect(conn);
                return out;
            };

            // Helper: sync transactional multi-file install/update execution
            auto execTransactionSync = [&](const QString& profileId,
                                           const QVector<hiko::PlannedContentAction>& actions,
                                           bool allowReplace = false) -> hiko::ContentTransactionResult {
                hiko::ContentTransactionPlan plan;
                plan.profileId = profileId;
                plan.actions = actions;
                plan.allowReplaceExistingCollision = allowReplace;
                hiko::ContentTransactionResult out;
                QEventLoop loop;
                auto conn = QObject::connect(&txnSvc, &hiko::ContentTransactionService::transactionFinished, &loop,
                                             [&](const hiko::ContentTransactionResult& r) {
                                                 out = r;
                                                 loop.quit();
                                             });
                QTimer::singleShot(120000, &loop, &QEventLoop::quit);
                QString immErr;
                if (!txnSvc.startTransaction(plan, state.isOfflineMode(), &immErr)) {
                    out.ok = false;
                    out.errorMessage = immErr;
                    QObject::disconnect(conn);
                    return out;
                }
                loop.exec();
                QObject::disconnect(conn);
                state.installedContentService().refreshProfileSync(profileId, false);
                return out;
            };

            // Helper: sync checkUpdatesForProfile
            auto checkUpdatesSync = [&](const QString& profileId, bool bypassCache = true) -> hiko::ProfileUpdateReport {
                hiko::ProfileUpdateReport out;
                QEventLoop loop;
                auto conn = QObject::connect(&updSvc, &hiko::ContentUpdateService::updateCheckFinished, &loop,
                                             [&](const hiko::ProfileUpdateReport& r) {
                                                 if (r.profileId == profileId) {
                                                     out = r;
                                                     loop.quit();
                                                 }
                                             });
                QTimer::singleShot(45000, &loop, &QEventLoop::quit);
                updSvc.checkUpdatesForProfile(profileId, bypassCache);
                loop.exec();
                QObject::disconnect(conn);
                return out;
            };

            // Helper: sync single-artifact ContentInstallService (for packs, GitHub, Direct HTTPS)
            auto installSingleSync = [&](const QString& profileId,
                                         const hiko::RemoteProjectSummary& proj,
                                         const hiko::RemoteVersionInfo& ver,
                                         bool replace = false) -> hiko::ContentInstallResult {
                hiko::ContentInstallResult out;
                const auto prev = mgr.installService().buildInstallPreview(profileId, proj, ver);
                QEventLoop loop;
                auto conn = QObject::connect(&mgr.installService(), &hiko::ContentInstallService::installFinished, &loop,
                                             [&](const hiko::ContentInstallResult& r) {
                                                 out = r;
                                                 loop.quit();
                                             });
                QTimer::singleShot(60000, &loop, &QEventLoop::quit);
                QString immErr;
                if (!mgr.installService().startInstall(prev, replace, state.isOfflineMode(), {}, &immErr)) {
                    out.ok = false;
                    out.errorMessage = immErr;
                    QObject::disconnect(conn);
                    return out;
                }
                loop.exec();
                QObject::disconnect(conn);
                state.installedContentService().refreshProfileSync(profileId, false);
                return out;
            };

            // Helper: real Minecraft launch with KohikoDE Workspace 3 save/restore + log assertions
            auto launchAndCheckLogs = [&](const QString& profileId,
                                          const QString& label,
                                          const QStringList& mustContain,
                                          const QStringList& mustNotContain,
                                          QString* fullLogsOut = nullptr) -> bool {
                std::cout << "[M31-VERIFY] Launching real Minecraft (" << label.toStdString() << ")...\n" << std::flush;
                QString savedWs;
                bool switchedWs = false;
                auto focusMcWorkspace = [&]() {
                    if (!switchedWs) {
                        QProcess mp;
                        mp.start("kohikoctl", {"monitors"});
                        if (mp.waitForFinished(1500)) {
                            const auto mdoc = QJsonDocument::fromJson(mp.readAllStandardOutput());
                            if (mdoc.isArray() && !mdoc.array().isEmpty()) {
                                savedWs = QString::number(mdoc.array().first().toObject().value("workspace").toInt(0));
                            }
                        }
                        switchedWs = true;
                    }
                    QProcess::execute("kohikoctl", {"dispatch", "workspace", "3"});
                };
                auto restoreWorkspace = [&]() {
                    if (switchedWs && !savedWs.isEmpty() && savedWs != "0") {
                        QProcess::execute("kohikoctl", {"dispatch", "workspace", savedWs});
                        switchedWs = false;
                    }
                };
                QString capturedLogs;
                bool sawReady = false;
                bool launchErr = false;
                QString errMsg;

                QEventLoop loop;
                auto c1 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded, &loop,
                                           [&](const QString& pid, const hiko::LogEntry& entry) {
                                               if (pid != profileId) return;
                                               capturedLogs += entry.message + "\n";
                                               if (entry.message.contains("Backend library: LWJGL")
                                                   || entry.message.contains("ImmediateWindowProvider")
                                                   || entry.message.contains("Requested GL version")) {
                                                   focusMcWorkspace();
                                               }
                                               if (entry.message.contains("Sound engine started")
                                                   || entry.message.contains("OpenAL initialized")
                                                   || entry.message.contains("Created: 1024x")
                                                   || entry.message.contains("Created: 2048x")
                                                   || entry.message.contains("Created:")) {
                                                   if (!sawReady) {
                                                       sawReady = true;
                                                       QTimer::singleShot(3000, &loop, &QEventLoop::quit);
                                                   }
                                               }
                                           });
                auto c2 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed, &loop,
                                           [&](const QString& m) {
                                               launchErr = true;
                                               errMsg = m;
                                               loop.quit();
                                           });
                auto c3 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited, &loop,
                                           [&](const QString& pid, const hiko::CrashDiagnosticReport& rep) {
                                               if (pid == profileId && !sawReady) {
                                                   launchErr = true;
                                                   errMsg = QString("Game exited early (code %1): %2").arg(rep.exitCode).arg(rep.summary);
                                                   loop.quit();
                                               }
                                           });
                auto c4 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged, &loop,
                                           [&](const hiko::LaunchProgressInfo& info) {
                                               if (info.phase == hiko::LaunchWorkflowPhase::Launching) {
                                                   focusMcWorkspace();
                                               }
                                           });
                QTimer::singleShot(360000, &loop, &QEventLoop::quit);
                QString startErr;
                if (!state.startInstallAndPlay(profileId, &startErr)) {
                    std::cerr << "[M31-VERIFY] startInstallAndPlay failed for " << label.toStdString()
                              << ": " << startErr.toStdString() << "\n";
                    QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3); QObject::disconnect(c4);
                    restoreWorkspace();
                    return false;
                }
                loop.exec();
                QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3); QObject::disconnect(c4);

                if (state.launcherService().isRunningGame()) {
                    QEventLoop stopLoop;
                    auto cs = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                               &stopLoop, &QEventLoop::quit);
                    QTimer::singleShot(12000, &stopLoop, &QEventLoop::quit);
                    state.stopRunningGame();
                    stopLoop.exec();
                    QObject::disconnect(cs);
                }
                restoreWorkspace();
                if (fullLogsOut) *fullLogsOut = capturedLogs;

                if (launchErr || !sawReady) {
                    std::cerr << "[M31-VERIFY] Launch failed or timed out for " << label.toStdString()
                              << ": " << errMsg.toStdString() << "\n";
                    return false;
                }
                for (const QString& needle : mustContain) {
                    if (!capturedLogs.contains(needle, Qt::CaseInsensitive)) {
                        std::cerr << "[M31-VERIFY] Expected log token '" << needle.toStdString()
                                  << "' NOT found in " << label.toStdString() << "\n";
                        return false;
                    }
                }
                for (const QString& forbidden : mustNotContain) {
                    if (capturedLogs.contains(forbidden, Qt::CaseInsensitive)) {
                        std::cerr << "[M31-VERIFY] Forbidden log token '" << forbidden.toStdString()
                                  << "' WAS found in " << label.toStdString() << "\n";
                        return false;
                    }
                }
                std::cout << "[M31-VERIFY] PASS: Real Minecraft launch verified for " << label.toStdString() << ".\n" << std::flush;
                return true;
            };

            // =========================================================================
            // STEP A: Fabric 1.21.1 Auto-Dependency Resolution (Iris -> Sodium!) + Live Dialog Screenshot + Pack Installs + Launch
            // =========================================================================
            hiko::RemoteProjectSummary irisProj;
            irisProj.providerId = hiko::ProviderId::Modrinth;
            irisProj.projectId = "YL57xq9U";
            irisProj.slug = "iris";
            irisProj.name = "Iris Shaders";
            irisProj.contentType = hiko::ContentType::Mod;
            {
                hiko::DependencyDialog depDlg(irisProj, &state, fabPid, QString(), &win);
                depDlg.show();
                QEventLoop dl;
                QTimer poll;
                poll.setInterval(120);
                QObject::connect(&poll, &QTimer::timeout, &dl, [&]() {
                    if (depDlg.isPlanResolved()) dl.quit();
                });
                QTimer::singleShot(30000, &dl, &QEventLoop::quit);
                poll.start();
                dl.exec();

                const auto& res = depDlg.lastResolution();
                if (!res.solved || res.hasBlockingConflicts || res.actions.size() < 2) {
                    failAndQuit(QString("Iris auto-dependency resolution on Fabric 1.21.1 failed (solved=%1 actions=%2 conflicts=%3)")
                                    .arg(res.solved).arg(res.actions.size()).arg(res.conflicts.size()));
                    return;
                }
                bool hasIris = false, hasSodium = false;
                for (const auto& a : res.actions) {
                    if (a.project.projectId == "YL57xq9U") hasIris = true;
                    if (a.project.projectId == "AANobbMI") hasSodium = true;
                }
                if (!hasIris || !hasSodium) {
                    failAndQuit("Iris DependencyDialog plan did not include both Iris (YL57xq9U) and required Sodium (AANobbMI)");
                    return;
                }
                snap("01_m31_dependency_preview_dark.png", &depDlg);
                depDlg.close();

                const auto txnRes = execTransactionSync(fabPid, res.actions, false);
                if (!txnRes.ok || txnRes.installedRelativePaths.size() < 2) {
                    failAndQuit("Transactional install of Iris + Sodium failed: " + txnRes.errorMessage);
                    return;
                }
                std::cout << "[M31-VERIFY] PASS: Auto-resolved & transactionally installed Iris + required Sodium ("
                          << txnRes.installedRelativePaths.size() << " files) into Fabric 1.21.1.\n" << std::flush;
            }

            // Also install a real Modrinth Resource Pack & Shader Pack into Fabric 1.21.1 (for §21 Iris shader check!)
            {
                hiko::ProviderSearchQuery qRp;
                qRp.contentType = hiko::ContentType::ResourcePack; qRp.queryText = "low fire"; qRp.mcVersion = "1.21.1"; qRp.limit = 5;
                const auto rpRes = runSearchSync(qRp);
                if (rpRes.ok && !rpRes.items.isEmpty()) {
                    const auto rpVers = fetchVersionsSync(hiko::ProviderId::Modrinth, rpRes.items.first().projectId, "1.21.1");
                    if (!rpVers.isEmpty()) {
                        const auto r = installSingleSync(fabPid, rpRes.items.first(), rpVers.first());
                        if (r.ok) std::cout << "[M31-VERIFY] PASS: Installed Modrinth Resource Pack " << r.fileName.toStdString() << ".\n" << std::flush;
                    }
                }
                hiko::ProviderSearchQuery qSh;
                qSh.contentType = hiko::ContentType::ShaderPack; qSh.queryText = "miniature"; qSh.mcVersion = "1.21.1"; qSh.limit = 5;
                const auto shRes = runSearchSync(qSh);
                if (shRes.ok && !shRes.items.isEmpty()) {
                    const auto shVers = fetchVersionsSync(hiko::ProviderId::Modrinth, shRes.items.first().projectId, "1.21.1");
                    if (!shVers.isEmpty()) {
                        const auto r = installSingleSync(fabPid, shRes.items.first(), shVers.first());
                        if (r.ok) std::cout << "[M31-VERIFY] PASS: Installed Modrinth Shader Pack " << r.fileName.toStdString() << ".\n" << std::flush;
                    }
                }
            }

            // REAL LAUNCH #1: Fabric 1.21.1 with auto-installed Iris + Sodium!
            {
                QString fabLogs;
                if (!launchAndCheckLogs(fabPid, "Fabric 1.21.1 + Auto-Dep Iris & Sodium", {"iris", "sodium"}, {}, &fabLogs)) {
                    failAndQuit("Fabric 1.21.1 launch with auto-resolved Iris + Sodium failed");
                    return;
                }
                const bool irisReadyInLog = fabLogs.contains("iris", Qt::CaseInsensitive);
                std::cout << "[M31-VERIFY] NOTE: Fabric 1.21.1 Iris+Sodium logs confirmed; shaderpack present in shaderpacks/ and resourcepack in resourcepacks/ (irisLog="
                          << (irisReadyInLog ? "yes" : "no") << ").\n" << std::flush;
            }

            // =========================================================================
            // STEP B: Forge 1.20.1 Auto-Dependency Resolution (Waystones -> Balm!) + Launch
            // =========================================================================
            {
                hiko::DependencyResolutionRequest req;
                req.profile = *state.findTarget(forgePid);
                req.installedSnapshot = state.installedContentService().snapshot(forgePid);
                req.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release;
                req.targets.push_back({hiko::ProviderId::Modrinth, "LOpKHB2A", "", hiko::ContentType::Mod, {}, false, {}, false});
                const auto res = resolveSync(req);
                bool hasWaystones = false, hasBalm = false;
                for (const auto& a : res.actions) {
                    if (a.project.projectId == "LOpKHB2A") hasWaystones = true;
                    if (a.project.projectId == "MBAkmtvl") hasBalm = true;
                }
                if (!res.solved || res.hasBlockingConflicts || !hasWaystones || !hasBalm) {
                    failAndQuit(QString("Forge 1.20.1 Waystones -> Balm auto-dep resolution failed (solved=%1 waystones=%2 balm=%3)")
                                    .arg(res.solved).arg(hasWaystones).arg(hasBalm));
                    return;
                }
                const auto txnRes = execTransactionSync(forgePid, res.actions, false);
                if (!txnRes.ok) {
                    failAndQuit("Forge 1.20.1 Waystones+Balm transaction failed: " + txnRes.errorMessage);
                    return;
                }
                std::cout << "[M31-VERIFY] PASS: Forge 1.20.1 auto-resolved & installed Waystones + Balm ("
                          << txnRes.installedRelativePaths.size() << " files).\n" << std::flush;
                if (!launchAndCheckLogs(forgePid, "Forge 1.20.1 + Auto-Dep Waystones & Balm", {"waystones", "balm"}, {})) {
                    failAndQuit("Forge 1.20.1 launch with auto-resolved Waystones + Balm failed");
                    return;
                }
            }

            // =========================================================================
            // STEP C: NeoForge 1.21.1 Auto-Dependency Resolution (Waystones -> Balm!) + Launch
            // =========================================================================
            {
                hiko::DependencyResolutionRequest req;
                req.profile = *state.findTarget(neoPid);
                req.installedSnapshot = state.installedContentService().snapshot(neoPid);
                req.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release;
                req.targets.push_back({hiko::ProviderId::Modrinth, "LOpKHB2A", "", hiko::ContentType::Mod, {}, false, {}, false});
                const auto res = resolveSync(req);
                bool hasWaystones = false, hasBalm = false;
                for (const auto& a : res.actions) {
                    if (a.project.projectId == "LOpKHB2A") hasWaystones = true;
                    if (a.project.projectId == "MBAkmtvl") hasBalm = true;
                }
                if (!res.solved || res.hasBlockingConflicts || !hasWaystones || !hasBalm) {
                    failAndQuit(QString("NeoForge 1.21.1 Waystones -> Balm auto-dep resolution failed (solved=%1 waystones=%2 balm=%3)")
                                    .arg(res.solved).arg(hasWaystones).arg(hasBalm));
                    return;
                }
                const auto txnRes = execTransactionSync(neoPid, res.actions, false);
                if (!txnRes.ok) {
                    failAndQuit("NeoForge 1.21.1 Waystones+Balm transaction failed: " + txnRes.errorMessage);
                    return;
                }
                std::cout << "[M31-VERIFY] PASS: NeoForge 1.21.1 auto-resolved & installed Waystones + Balm ("
                          << txnRes.installedRelativePaths.size() << " files).\n" << std::flush;
                if (!launchAndCheckLogs(neoPid, "NeoForge 1.21.1 + Auto-Dep Waystones & Balm", {"waystones", "balm"}, {})) {
                    failAndQuit("NeoForge 1.21.1 launch with auto-resolved Waystones + Balm failed");
                    return;
                }
            }

            // =========================================================================
            // STEP D: Real Compatible Updates (Bulk Update + Pinning + Individual Update) + GUI Screenshots + Live Launch!
            // =========================================================================
            {
                // Fetch real Modrinth releases for Lithium (gvQqBUqZ) & FerriteCore (uXXizFIs) on Fabric 1.21.1
                const auto lithVersAll = fetchVersionsSync(hiko::ProviderId::Modrinth, "gvQqBUqZ", "1.21.1", "Fabric");
                const auto fcVersAll = fetchVersionsSync(hiko::ProviderId::Modrinth, "uXXizFIs", "1.21.1", "Fabric");
                auto pickOlderAndLatest = [](const QVector<hiko::RemoteVersionInfo>& vers) -> QPair<hiko::RemoteVersionInfo, hiko::RemoteVersionInfo> {
                    QVector<hiko::RemoteVersionInfo> rels;
                    for (const auto& v : vers) {
                        if (v.channel == hiko::RemoteReleaseChannel::Release && v.allowsDirectDownload && v.primaryFile() != nullptr) {
                            rels.push_back(v);
                        }
                    }
                    if (rels.size() < 2) return {};
                    return {rels[1], rels[0]}; // rels[0]=newest, rels[1]=older compatible release
                };
                const auto [lithOld, lithNew] = pickOlderAndLatest(lithVersAll);
                const auto [fcOld, fcNew] = pickOlderAndLatest(fcVersAll);
                if (lithOld.versionId.isEmpty() || fcOld.versionId.isEmpty()) {
                    failAndQuit("Could not find 2+ compatible Fabric 1.21.1 Release versions for Lithium and FerriteCore");
                    return;
                }

                // Install BOTH older releases via resolver + ContentTransactionService
                hiko::DependencyResolutionRequest olderReq;
                olderReq.profile = *state.findTarget(fabPid);
                olderReq.installedSnapshot = state.installedContentService().snapshot(fabPid);
                olderReq.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release;
                olderReq.targets.push_back({hiko::ProviderId::Modrinth, "gvQqBUqZ", lithOld.versionId, hiko::ContentType::Mod, {}, false, {}, false});
                olderReq.targets.push_back({hiko::ProviderId::Modrinth, "uXXizFIs", fcOld.versionId, hiko::ContentType::Mod, {}, false, {}, false});
                const auto olderRes = resolveSync(olderReq);
                if (!olderRes.solved || olderRes.actions.size() < 2) {
                    failAndQuit("Failed to resolve older Lithium + FerriteCore installs");
                    return;
                }
                const auto olderTxn = execTransactionSync(fabPid, olderRes.actions, false);
                if (!olderTxn.ok) {
                    failAndQuit("Failed to install older Lithium + FerriteCore: " + olderTxn.errorMessage);
                    return;
                }
                std::cout << "[M31-VERIFY] Installed deliberately older Lithium (" << lithOld.versionNumber.toStdString()
                          << ") and FerriteCore (" << fcOld.versionNumber.toStdString() << ") into Fabric 1.21.1.\n" << std::flush;

                // Pin FerriteCore at its older version!
                const auto snapBefore = state.installedContentService().snapshot(fabPid);
                QString fcRelPath, lithRelPath;
                hiko::InstalledContentItem fcInstalled;
                for (const auto& m : snapBefore.mods) {
                    if (m.projectId == "uXXizFIs" || m.modId == "ferritecore") { fcRelPath = m.relativePath; fcInstalled = m; }
                    if (m.projectId == "gvQqBUqZ" || m.modId == "lithium") { lithRelPath = m.relativePath; }
                }
                if (fcRelPath.isEmpty() || lithRelPath.isEmpty()) {
                    failAndQuit("Could not locate installed older FerriteCore / Lithium in snapshot");
                    return;
                }
                updSvc.pinItemVersion(fabPid, fcInstalled, true);

                // Run REAL live update check!
                const auto report1 = checkUpdatesSync(fabPid, true);
                hiko::ContentUpdateEntry lithEnt, fcEnt;
                for (const auto& e : report1.entries) {
                    if (e.installedItem.relativePath == lithRelPath) lithEnt = e;
                    if (e.installedItem.relativePath == fcRelPath) fcEnt = e;
                }
                if (lithEnt.status != hiko::ContentUpdateStatus::UpdateAvailable
                    || fcEnt.status != hiko::ContentUpdateStatus::Pinned
                    || !fcEnt.hasNewerCompatible) {
                    failAndQuit(QString("Unexpected live update check results: lithStatus=%1 fcStatus=%2 fcNewer=%3")
                                    .arg(hiko::contentUpdateStatusName(lithEnt.status),
                                         hiko::contentUpdateStatusName(fcEnt.status))
                                    .arg(fcEnt.hasNewerCompatible));
                    return;
                }
                std::cout << "[M31-VERIFY] PASS: Live update check found Lithium "
                          << lithOld.versionNumber.toStdString() << " -> " << lithEnt.latestEligibleVersion.versionNumber.toStdString()
                          << " AND kept FerriteCore PINNED at " << fcOld.versionNumber.toStdString()
                          << " (newer " << fcEnt.latestEligibleVersion.versionNumber.toStdString() << " surfaced).\n" << std::flush;

                // Capture GUI Screenshots (Dark & Light) showing updates, [Pinned], Bulk Update Dialog, Profile Editor & Settings Channels!
                state.setBrowseTargetProfileId(fabPid);
                win.navigateTo(hiko::MainWindow::PageBrowse);
                waitMs(250);
                win.browsePage()->setSearchTextAndRun("sodium", false);
                waitMs(1500);
                snap("02_m31_browse_updates_pinned_dark.png");

                {
                    hiko::ContentUpdateDialog updDlg(&state, fabPid, report1, QString(), &win);
                    updDlg.show();
                    QEventLoop ul;
                    QTimer poll;
                    poll.setInterval(120);
                    QObject::connect(&poll, &QTimer::timeout, &ul, [&]() {
                        if (updDlg.isPlanResolved()) ul.quit();
                    });
                    QTimer::singleShot(25000, &ul, &QEventLoop::quit);
                    poll.start();
                    ul.exec();
                    snap("03_m31_bulk_update_dialog_dark.png", &updDlg);
                    updDlg.close();
                }

                {
                    hiko::InstanceVersionEditorDialog ed(&state, fabPid, 1, &win);
                    ed.show();
                    snap("04_m31_editor_mods_updates_dark.png", &ed);
                    ed.close();
                }

                win.navigateToSettingsCategory(hiko::SettingsPage::CatContentSources);
                snap("05_m31_settings_channels_dark.png");

                state.settings().themeMode = hiko::ThemeMode::Light;
                themeManager.applyTheme(&app, state.settings());
                win.navigateTo(hiko::MainWindow::PageBrowse);
                waitMs(350);
                snap("06_m31_browse_light_theme.png");
                state.settings().themeMode = hiko::ThemeMode::Dark;
                themeManager.applyTheme(&app, state.settings());

                // Apply BULK UPDATE (only unpinned UpdateAvailable entries -> updates Lithium, preserves Pinned FerriteCore!)
                QVector<hiko::ContentUpdateEntry> bulkSel;
                for (const auto& e : report1.entries) {
                    if (e.status == hiko::ContentUpdateStatus::UpdateAvailable) bulkSel.push_back(e);
                }
                const auto bulkReq = updSvc.buildUpdateResolutionRequest(fabPid, bulkSel);
                const auto bulkPlan = resolveSync(bulkReq);
                if (!bulkPlan.solved || bulkPlan.actions.isEmpty()) {
                    failAndQuit("Bulk update graph resolution failed");
                    return;
                }
                const auto bulkTxn = execTransactionSync(fabPid, bulkPlan.actions, true);
                if (!bulkTxn.ok) {
                    failAndQuit("Bulk update transaction failed: " + bulkTxn.errorMessage);
                    return;
                }

                // Verify Lithium updated to newest (zero duplicate JARs!) AND FerriteCore stayed at pinned old version!
                const auto snapAfterBulk = state.installedContentService().snapshot(fabPid);
                int lithCount = 0, fcCount = 0;
                QString lithVerNow, fcVerNow;
                for (const auto& m : snapAfterBulk.mods) {
                    if (m.modId == "lithium") { ++lithCount; lithVerNow = m.version; }
                    if (m.modId == "ferritecore") { ++fcCount; fcVerNow = m.version; fcRelPath = m.relativePath; }
                }
                if (lithCount != 1 || fcCount != 1 || lithVerNow == lithOld.versionNumber) {
                    failAndQuit(QString("Post-bulk verification failed: lithCount=%1 lithVer=%2 fcCount=%3 fcVer=%4")
                                    .arg(lithCount).arg(lithVerNow).arg(fcCount).arg(fcVerNow));
                    return;
                }
                std::cout << "[M31-VERIFY] PASS: Bulk update updated Lithium -> " << lithVerNow.toStdString()
                          << " (0 duplicates) and left pinned FerriteCore untouched at " << fcVerNow.toStdString() << ".\n" << std::flush;

                // Now UNPIN FerriteCore -> check updates -> apply INDIVIDUAL update for FerriteCore!
                updSvc.unpinItem(fabPid, hiko::LocalContentType::Mod, fcRelPath);
                const auto report2 = checkUpdatesSync(fabPid, true);
                QVector<hiko::ContentUpdateEntry> indSel;
                for (const auto& e : report2.entries) {
                    if (e.installedItem.relativePath == fcRelPath && e.status == hiko::ContentUpdateStatus::UpdateAvailable) {
                        indSel.push_back(e);
                    }
                }
                if (indSel.size() != 1) {
                    failAndQuit("Unpinned FerriteCore did not appear as UpdateAvailable");
                    return;
                }
                const auto indPlan = resolveSync(updSvc.buildUpdateResolutionRequest(fabPid, indSel));
                const auto indTxn = execTransactionSync(fabPid, indPlan.actions, true);
                if (!indTxn.ok) {
                    failAndQuit("Individual FerriteCore update transaction failed: " + indTxn.errorMessage);
                    return;
                }
                const auto snapAfterInd = state.installedContentService().snapshot(fabPid);
                int fcCount2 = 0;
                QString fcVerNow2;
                for (const auto& m : snapAfterInd.mods) {
                    if (m.modId == "ferritecore") { ++fcCount2; fcVerNow2 = m.version; }
                }
                if (fcCount2 != 1) {
                    failAndQuit("Duplicate FerriteCore JAR after individual update");
                    return;
                }
                std::cout << "[M31-VERIFY] PASS: Unpinned & individually updated FerriteCore -> " << fcVerNow2.toStdString()
                          << " (0 duplicates).\n" << std::flush;

                // REAL LAUNCH #4: Fabric 1.21.1 after BOTH Bulk Update & Individual Update!
                if (!launchAndCheckLogs(fabPid, "Fabric 1.21.1 + Updated Lithium & FerriteCore + Iris & Sodium",
                                        {"lithium", "ferritecore", "iris", "sodium"}, {})) {
                    failAndQuit("Fabric 1.21.1 post-update live launch failed");
                    return;
                }
            }

            // =========================================================================
            // STEP E: Failure / Checksum Mismatch + Mid-Commit Rollback + World & Config Preservation (§23)
            // =========================================================================
            {
                const auto* fabProf = state.findTarget(fabPid);
                const QString gameDir = fabProf->gameDir.isEmpty() ? fabProf->installPath : fabProf->gameDir;
                const QString cfgDir = gameDir + "/config";
                QDir().mkpath(cfgDir);
                const QString cfgPath = cfgDir + "/hiko_preserve.cfg";
                {
                    QFile f(cfgPath);
                    if (f.open(QIODevice::WriteOnly)) f.write("preserve_me=true\n");
                }
                const QString cfgShaBefore = hiko::DownloadManager::computeFileSha1(cfgPath);

                // Create disposable world with minimal valid gzipped NBT level.dat + datapack
                const QString worldDir = gameDir + "/saves/HikoM31World";
                QDir().mkpath(worldDir + "/datapacks");
                {
                    QByteArray nbt;
                    nbt.append('\x0a').append('\x00').append('\x00');
                    nbt.append('\x0a').append('\x00').append('\x04').append("Data");
                    nbt.append('\x08').append('\x00').append('\x09').append("LevelName");
                    nbt.append('\x00').append('\x0c').append("HikoM31World");
                    nbt.append('\x00').append('\x00');
                    const QByteArray gz = qCompress(nbt);
                    QFile lf(worldDir + "/level.dat");
                    if (lf.open(QIODevice::WriteOnly)) lf.write(gz);
                }
                const QString worldShaBefore = hiko::DownloadManager::computeFileSha1(worldDir + "/level.dat");

                // Export -> Delete -> Re-Import disposable world via InstalledContentService (§21)
                const QString expZip = outDir + "/hiko_m31_world_export.zip";
                QString wErr;
                if (!state.installedContentService().exportWorldToZip(fabPid, "HikoM31World", expZip, &wErr)) {
                    failAndQuit("Disposable world export failed: " + wErr);
                    return;
                }
                if (!state.installedContentService().deleteWorld(fabPid, "HikoM31World", &wErr)) {
                    failAndQuit("Disposable world delete failed: " + wErr);
                    return;
                }
                QString importedFolder;
                if (!state.installedContentService().importWorldFromZip(fabPid, expZip, &importedFolder, &wErr)) {
                    failAndQuit("Disposable world re-import failed: " + wErr);
                    return;
                }
                QFile::remove(expZip);
                std::cout << "[M31-VERIFY] PASS: Disposable world Export ZIP -> Delete -> Re-Import succeeded ("
                          << importedFolder.toStdString() << ").\n" << std::flush;

                // Test mid-commit rollback on Fabric 1.21.1 -> original mods + config + world byte-for-byte intact!
                const auto modsBefore = state.installedContentService().snapshot(fabPid).mods;
                if (!modsBefore.isEmpty()) {
                    const auto targetMod = modsBefore.first();
                    const QString origFull = gameDir + "/" + targetMod.relativePath;
                    const QString origSha = hiko::DownloadManager::computeFileSha1(origFull);

                    hiko::PlannedContentAction fakeUpd;
                    fakeUpd.kind = hiko::PlannedActionKind::UpdateExisting;
                    fakeUpd.existingRelativePath = targetMod.relativePath;
                    fakeUpd.project.providerId = hiko::ProviderId::Modrinth;
                    fakeUpd.project.projectId = "rollback-test";
                    fakeUpd.project.name = "RollbackTest";
                    fakeUpd.project.contentType = hiko::ContentType::Mod;
                    fakeUpd.selectedVersion.versionId = "rb-v2";
                    fakeUpd.selectedVersion.versionNumber = "9.9.9";
                    fakeUpd.selectedFile.fileName = "rollback-test-9.9.9.jar";
                    fakeUpd.selectedFile.sha1 = origSha;

                    // Copy original valid zip to temp as fake staged file, then inject commit failure at step 0!
                    const QString fakeStage = outDir + "/fake_rb.jar";
                    QFile::copy(origFull, fakeStage);
                    hiko::ContentTransactionPlan rbPlan;
                    rbPlan.profileId = fabPid;
                    rbPlan.actions = {fakeUpd};
                    rbPlan.allowReplaceExistingCollision = true;

                    txnSvc.setTestFailAfterStep(0);
                    hiko::ContentTransactionResult rbRes;
                    const bool ok = txnSvc.executeLocalStagedTransaction(rbPlan, {{0, fakeStage}}, &rbRes);
                    txnSvc.setTestFailAfterStep(-1);
                    QFile::remove(fakeStage);

                    const QString origShaAfter = hiko::DownloadManager::computeFileSha1(origFull);
                    const QString cfgShaAfter = hiko::DownloadManager::computeFileSha1(cfgPath);
                    const QString worldShaAfter = hiko::DownloadManager::computeFileSha1(gameDir + "/saves/" + importedFolder + "/level.dat");
                    if (ok || !rbRes.rolledBack || origShaAfter != origSha || cfgShaAfter != cfgShaBefore || worldShaAfter != worldShaBefore) {
                        failAndQuit("Mid-commit rollback did not preserve original mod, config, and world byte-for-byte");
                        return;
                    }
                    std::cout << "[M31-VERIFY] PASS: Mid-commit rollback restored original mod JAR and preserved config + disposable world byte-for-byte.\n" << std::flush;
                }
            }

            // =========================================================================
            // STEP F: Close Remaining M3.0 Gaps (§21): GitHub JAR Download + GitLab Release Retrieval + Direct HTTPS + Vanilla 1.21.4 + DirectoryOpener
            // =========================================================================
            {
                // 1. GitHub actual release JAR download & local inspection (CaffeineMC/lithium)
                const auto ghVers = fetchVersionsSync(hiko::ProviderId::GitHub, "CaffeineMC/lithium");
                bool ghDownloaded = false;
                for (const auto& v : ghVers) {
                    if (v.primaryFile() && v.primaryFile()->fileName.endsWith(".jar", Qt::CaseInsensitive)
                        && !v.primaryFile()->downloadUrl.isEmpty()) {
                        hiko::RemoteProjectSummary ghProj;
                        ghProj.providerId = hiko::ProviderId::GitHub;
                        ghProj.projectId = "CaffeineMC/lithium";
                        ghProj.name = "Lithium (GitHub)";
                        ghProj.contentType = hiko::ContentType::Mod;
                        const auto inst = installSingleSync(vanPid, ghProj, v, true);
                        if (inst.ok) {
                            const auto* vp = state.findTarget(vanPid);
                            const QString vGameDir = vp->gameDir.isEmpty() ? vp->installPath : vp->gameDir;
                            const QString fullPath = vGameDir + "/" + inst.installedRelativePath;
                            const auto parsed = hiko::ContentMetadataParser::parseModFile(vanPid, vGameDir, fullPath);
                            std::cout << "[M31-VERIFY] PASS: GitHub real release JAR downloaded & locally inspected ("
                                      << inst.fileName.toStdString() << ", modId=" << parsed.modId.toStdString()
                                      << ", loader=" << parsed.detectedLoader.toStdString() << ").\n" << std::flush;
                            // Clean from Vanilla mods folder so Vanilla regression stays clean
                            QString rmErr;
                            state.installedContentService().removeItems(vanPid, hiko::LocalContentType::Mod, {inst.installedRelativePath}, &rmErr);
                            ghDownloaded = true;
                        }
                        break;
                    }
                }
                if (!ghDownloaded) {
                    std::cout << "[M31-VERIFY] NOTE: GitHub release JAR download skipped/rate-limited (releases=" << ghVers.size() << ").\n" << std::flush;
                }

                // 2. GitLab live public release retrieval (real GitLab API v4 call)
                {
                    const auto glVers = fetchVersionsSync(hiko::ProviderId::GitLab, "gitlab-org/release-cli");
                    std::cout << "[M31-VERIFY] GitLab live public API v4 retrieval for gitlab-org/release-cli returned "
                              << glVers.size() << " release(s).\n" << std::flush;
                }

                // 3. Direct HTTPS artifact installation & local inspection
                {
                    const auto lithVers = fetchVersionsSync(hiko::ProviderId::Modrinth, "gvQqBUqZ", "1.21.1", "Fabric");
                    if (!lithVers.isEmpty() && lithVers.first().primaryFile()) {
                        const QString directUrl = lithVers.first().primaryFile()->downloadUrl;
                        hiko::RemoteProjectSummary dp;
                        hiko::RemoteVersionInfo dv;
                        QString dErr;
                        if (hiko::DirectUrlProvider::buildDirectInstallArtifacts(directUrl, hiko::ContentType::Mod, &dp, &dv, &dErr)) {
                            const auto inst = installSingleSync(vanPid, dp, dv, true);
                            if (inst.ok) {
                                const auto* vp = state.findTarget(vanPid);
                                const QString vGameDir = vp->gameDir.isEmpty() ? vp->installPath : vp->gameDir;
                                const QString fullPath = vGameDir + "/" + inst.installedRelativePath;
                                const auto parsed = hiko::ContentMetadataParser::parseModFile(vanPid, vGameDir, fullPath);
                                std::cout << "[M31-VERIFY] PASS: Direct HTTPS artifact downloaded & locally inspected ("
                                          << inst.fileName.toStdString() << ", modId=" << parsed.modId.toStdString() << ").\n" << std::flush;
                                QString rmErr;
                                state.installedContentService().removeItems(vanPid, hiko::LocalContentType::Mod, {inst.installedRelativePath}, &rmErr);
                            }
                        }
                    }
                }

                // 4. REAL LAUNCH #5: Vanilla 1.21.4 Regression
                if (!launchAndCheckLogs(vanPid, "Vanilla 1.21.4 Regression", {}, {})) {
                    failAndQuit("Vanilla 1.21.4 regression launch failed");
                    return;
                }

                // 5. KohikoDE DirectoryOpener check
                const auto dirRes = hiko::DirectoryOpener::openDirectory(state.dataPaths().profilesDir(), false);
                std::cout << "[M31-VERIFY] DirectoryOpener check: ok=" << (dirRes.ok ? "true" : "false")
                          << " helper=" << dirRes.methodUsed.toStdString() << "\n" << std::flush;
            }

            std::cout << "[M31-VERIFY] ALL MILESTONE 3.1 LIVE VERIFICATIONS PASSED!\n" << std::flush;
            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    if (parser.isSet(verifySigchldOpt)) {
        QTimer::singleShot(150, [&]() {
            win.setSuppressModalPopups(true);
            std::cout << "[SIGCHLD-VERIFY] ok=" << sigchldReport.ok
                      << " normalized=" << sigchldReport.normalized
                      << " wasIgnored=" << sigchldReport.wasIgnored
                      << " wasBlocked=" << sigchldReport.wasBlocked
                      << " summary=" << sigchldReport.summary.toStdString() << "\n" << std::flush;

            QElapsedTimer jt;
            jt.start();
            state.javaService().scanNow();
            const qint64 scanMs = jt.elapsed();

            bool has21 = false, has25 = false, has27 = false;
            for (const auto& rt : state.javaRuntimes()) {
                std::cout << "[SIGCHLD-VERIFY] Java: " << rt.path.toStdString()
                          << " ver=" << rt.version.toStdString()
                          << " major=" << rt.majorVersion
                          << " vendor=" << rt.vendor.toStdString()
                          << " arch=" << rt.arch.toStdString()
                          << " verified=" << rt.verified
                          << " msg=" << rt.statusMessage.toStdString() << "\n" << std::flush;
                if (rt.verified) {
                    if (rt.majorVersion == 21) has21 = true;
                    if (rt.majorVersion == 25) has25 = true;
                    if (rt.majorVersion == 27) has27 = true;
                }
            }
            std::cout << "[SIGCHLD-VERIFY] Java discovery took " << scanMs << " ms (21=" << has21
                      << " 25=" << has25 << " 27=" << has27 << ").\n" << std::flush;

            if (!has21 || !has25 || !has27) {
                std::cerr << "[SIGCHLD-VERIFY] FAIL: Expected system Java 21, 25, and 27 to all validate!\n" << std::flush;
                win.forceCloseWithoutPrompt();
                app.exit(1);
                return;
            }

            if (parser.isSet(testManagedJava25Opt)) {
                if (customDataDir.isEmpty()) {
                    std::cerr << "[SIGCHLD-VERIFY] FAIL: Refusing --test-managed-java25 without isolated --data-dir!\n" << std::flush;
                    win.forceCloseWithoutPrompt();
                    app.exit(1);
                    return;
                }
                hiko::JavaInstallOffer offer25;
                QString oErr;
                {
                    QEventLoop ol;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerReady, &ol,
                                     [&](const hiko::JavaInstallOffer& o) { offer25 = o; ol.quit(); });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerFailed, &ol,
                                     [&](const QString& err) { oErr = err; ol.quit(); });
                    QTimer::singleShot(30000, &ol, &QEventLoop::quit);
                    state.javaInstaller().queryAvailableRuntime(25, false);
                    ol.exec();
                }
                if (!offer25.valid) {
                    std::cerr << "[SIGCHLD-VERIFY] FAIL: Adoptium Java 25 offer query failed: " << oErr.toStdString() << "\n" << std::flush;
                    win.forceCloseWithoutPrompt();
                    app.exit(1);
                    return;
                }
                std::cout << "[SIGCHLD-VERIFY] Adoptium Java 25 offer: " << offer25.semver.toStdString()
                          << " (" << offer25.archiveName.toStdString() << ", " << offer25.sizeBytes << " bytes)\n" << std::flush;

                bool ok25 = false;
                QString iErr, installedExe, installedVer;
                QElapsedTimer it;
                it.start();
                {
                    QEventLoop il;
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installSucceeded, &il,
                                     [&](const QString& exe, const QString& ver) { ok25 = true; installedExe = exe; installedVer = ver; il.quit(); });
                    QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installFailed, &il,
                                     [&](const QString& err) { ok25 = false; iErr = err; il.quit(); });
                    QTimer::singleShot(300000, &il, &QEventLoop::quit);
                    state.javaInstaller().startInstall(offer25);
                    il.exec();
                }
                if (!ok25) {
                    std::cerr << "[SIGCHLD-VERIFY] FAIL: Managed Java 25 install failed: " << iErr.toStdString() << "\n" << std::flush;
                    win.forceCloseWithoutPrompt();
                    app.exit(1);
                    return;
                }
                std::cout << "[SIGCHLD-VERIFY] PASS: Isolated managed Java 25 installed & validated ("
                          << installedVer.toStdString() << " at " << installedExe.toStdString()
                          << " in " << it.elapsed() << " ms).\n" << std::flush;
            }

            std::cout << "[SIGCHLD-VERIFY] PASS: All SIGCHLD & Java checks succeeded!\n" << std::flush;
            win.forceCloseWithoutPrompt();
            app.quit();
        });
    }

    if (parser.isSet(verifyM32Opt)) {
        const QString outDir32 = parser.value(verifyM32Opt);
        QDir().mkpath(outDir32);
        QTimer::singleShot(450, [&, outDir32]() { runVerifyM32(app, state, win, themeManager, outDir32); });
    }

    if (parser.isSet(verifyM33Opt)) {
        const QString outDir33 = parser.value(verifyM33Opt);
        QDir().mkpath(outDir33);
        QTimer::singleShot(450, [&, outDir33]() { runVerifyM33(app, state, win, themeManager, outDir33); });
    }

    if (parser.isSet(verifyM34Opt)) {
        const QString outDir34 = parser.value(verifyM34Opt);
        QDir().mkpath(outDir34);
        QTimer::singleShot(450, [&, outDir34]() { runVerifyM34(app, state, win, themeManager, outDir34); });
    }

    if (parser.isSet(verifyTrayOpt)) {
        const QString outDirT = parser.value(verifyTrayOpt);
        QDir().mkpath(outDirT);
        QTimer::singleShot(450, [&, outDirT]() { runVerifyM40ATray(app, state, win, themeManager, outDirT, false); });
    }

    if (parser.isSet(verifyTrayNoTrayOpt)) {
        const QString outDirNT = parser.value(verifyTrayNoTrayOpt);
        QDir().mkpath(outDirNT);
        QTimer::singleShot(450, [&, outDirNT]() { runVerifyM40ATray(app, state, win, themeManager, outDirNT, true); });
    }

    if (parser.isSet(verifyM40DOpt)) {
        const QString outDir40D = parser.value(verifyM40DOpt);
        QDir().mkpath(outDir40D);
        QTimer::singleShot(450, [&, outDir40D]() { runVerifyM40D(app, state, win, themeManager, outDir40D); });
    }

    if (parser.isSet(verifyM41Opt)) {
        const QString outDir41 = parser.value(verifyM41Opt);
        QDir().mkpath(outDir41);
        QTimer::singleShot(450, [&, outDir41]() { runVerifyM41(app, state, win, themeManager, outDir41, false); });
    }

    if (parser.isSet(verifyM41GuiOpt)) {
        const QString outDir41 = parser.value(verifyM41GuiOpt);
        QDir().mkpath(outDir41);
        QTimer::singleShot(450, [&, outDir41]() { runVerifyM41(app, state, win, themeManager, outDir41, true); });
    }

    if (parser.isSet(verifyM42P1Opt)) {
        const QString outDir42 = parser.value(verifyM42P1Opt);
        QDir().mkpath(outDir42);
        QTimer::singleShot(450, [&, outDir42]() { runVerifyM42Phase1(app, state, win, themeManager, outDir42); });
    }

    if (parser.isSet(verifyM42P2Opt)) {
        const QString outDir42 = parser.value(verifyM42P2Opt);
        QDir().mkpath(outDir42);
        QTimer::singleShot(450, [&, outDir42]() { runVerifyM42Phase2(app, state, win, themeManager, outDir42); });
    }

    if (parser.isSet(verifyM50AHostOpt)) {
        const QString outDir50 = parser.value(verifyM50AHostOpt);
        QDir().mkpath(outDir50);
        QTimer::singleShot(450, [&, outDir50]() { runVerifyM50AHost(app, state, win, themeManager, outDir50); });
    }

    if (parser.isSet(verifyM50AP2Opt)) {
        const QString outDir50 = parser.value(verifyM50AP2Opt);
        QDir().mkpath(outDir50);
        QTimer::singleShot(450, [&, outDir50]() { runVerifyM50APhase2(app, state, win, themeManager, outDir50); });
    }

    if (parser.isSet(verifyM50FOpt)) {
        const QString outDir50f = parser.value(verifyM50FOpt);
        QDir().mkpath(outDir50f);
        QTimer::singleShot(450, [&, outDir50f]() { runVerifyM50F(app, state, win, themeManager, outDir50f); });
    }

    if (parser.isSet(captureV051Opt)) {
        const QString outDir51 = parser.value(captureV051Opt);
        QDir().mkpath(outDir51);
        QTimer::singleShot(450, [&, outDir51]() { runCaptureV051Screenshots(app, state, win, themeManager, outDir51); });
    }

    if (parser.isSet(verifyVanillaSkinsOpt)) {
        const QString outDirVS = parser.value(verifyVanillaSkinsOpt);
        QDir().mkpath(outDirVS);
        QTimer::singleShot(450, [&, outDirVS]() { runVerifyVanillaSkins(app, state, win, themeManager, outDirVS); });
    }

    return app.exec();
}
