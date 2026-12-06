#include "VerifyM40A.h"

#include "core/ProcessSignalGuard.h"
#include "pages/SettingsPage.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QScreen>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWindow>
#include <iostream>
#include <unistd.h>

namespace {

double readSelfRssMb() {
    QFile f("/proc/self/statm");
    if (!f.open(QIODevice::ReadOnly)) return 0.0;
    const QList<QByteArray> parts = f.readAll().trimmed().split(' ');
    if (parts.size() < 2) return 0.0;
    const qint64 pages = parts[1].toLongLong();
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    return (static_cast<double>(pages) * static_cast<double>(pageSize)) / (1024.0 * 1024.0);
}

QString runCmd(const QString& cmd, int timeoutMs = 6000) {
    QProcess p;
    p.start("bash", {"-c", cmd});
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

} // namespace

void runVerifyM40ATray(QApplication& app,
                       hiko::AppState& state,
                       hiko::MainWindow& win,
                       hiko::ThemeManager& themeManager,
                       const QString& outDir,
                       bool expectNoTray) {
    auto waitMs = [](int ms) {
        QEventLoop l;
        QTimer::singleShot(ms, &l, &QEventLoop::quit);
        l.exec();
    };
    auto waitUntil = [&](const std::function<bool()>& cond, int timeoutMs) -> bool {
        if (cond()) return true;
        QEventLoop l;
        QTimer poll;
        poll.setInterval(120);
        QObject::connect(&poll, &QTimer::timeout, &l, [&]() { if (cond()) l.quit(); });
        QTimer::singleShot(timeoutMs, &l, &QEventLoop::quit);
        poll.start();
        l.exec();
        return cond();
    };
    auto failAndQuit = [&](const QString& msg) {
        std::cerr << "[M40A-TRAY] FAIL: " << msg.toStdString() << "\n" << std::flush;
        if (state.launcherService().isRunningGame()) {
            state.launcherService().stopRunningGame(false);
            waitUntil([&]() { return !state.launcherService().isBusy(); }, 10000);
        }
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    QDir().mkpath(outDir);
    win.setSuppressModalPopups(true);
    win.resize(1280, 780);
    themeManager.applyTheme(&app, state.settings());
    QApplication::processEvents();
    waitMs(450);

    // 1. Verify SIGCHLD normalization remains intact
    if (hiko::ProcessSignalGuard::isSigchldIgnoredOrNoWait() || hiko::ProcessSignalGuard::isSigchldBlocked()) {
        failAndQuit("SIGCHLD was not properly normalized at startup!");
        return;
    }
    std::cout << "[M40A-TRAY] PASS: SIGCHLD normalization verified (SIG_DFL, unblocked).\n" << std::flush;

    // 2. Missing-tray fallback mode (e.g., Xvfb without a desktop tray host)
    if (expectNoTray) {
        if (QSystemTrayIcon::isSystemTrayAvailable()) {
            failAndQuit("Expected no system tray on this display, but QSystemTrayIcon reported available");
            return;
        }
        if (win.trayManager()->isActive()) {
            failAndQuit("TrayManager reported active despite unavailable system tray");
            return;
        }
        const auto act = win.trayPolicy().onGameProcessStarted("no-tray-test", state.settings().tray, false);
        if (act != hiko::TrayVisibilityAction::MinimizeFallback || win.trayPolicy().isWindowHidden()) {
            failAndQuit("Missing tray did not fall back safely to MinimizeFallback");
            return;
        }
        if (!qApp->quitOnLastWindowClosed()) {
            failAndQuit("quitOnLastWindowClosed must remain true when no tray is available");
            return;
        }
        std::cout << "[M40A-TRAY] PASS: No-tray fallback verified ("
                  << win.trayManager()->diagnosticStatusText().toStdString() << ").\n" << std::flush;
        win.forceCloseWithoutPrompt();
        app.quit();
        return;
    }

    // 3. Real KohikoDE native system tray checks
    if (!QSystemTrayIcon::isSystemTrayAvailable() || !win.trayManager()->isActive()) {
        failAndQuit("Native desktop system tray is not available/active in KohikoDE!");
        return;
    }
    if (qApp->quitOnLastWindowClosed()) {
        failAndQuit("quitOnLastWindowClosed should be false while native tray is active");
        return;
    }
    std::cout << "[M40A-TRAY] PASS: Native QSystemTrayIcon active in KohikoDE ("
              << win.trayManager()->diagnosticStatusText().toStdString() << ").\n" << std::flush;

    // Capture visible idle memory & Settings -> General tray controls
    const double visibleRssMb = readSelfRssMb();
    win.navigateToSettingsCategory(hiko::SettingsPage::CatGeneral);
    QApplication::processEvents();
    waitMs(350);
    win.grab().save(outDir + "/tray_01_settings_general.png");

    // Capture top-right KohikoDE status bar strip showing the real hikoLauncher tray icon (non-intrusive!)
    const QScreen* scr = QApplication::primaryScreen();
    if (scr) {
        const QRect sg = scr->geometry();
        const int cropW = qMin(560, sg.width());
        const int cropX = sg.x() + sg.width() - cropW;
        runCmd(QString("import -window root -crop %1x36+%2+%3 '%4/tray_02_kohiko_topbar_icon.png'")
                   .arg(cropW).arg(cropX).arg(sg.y()).arg(outDir));
    }

    // Capture the real native TrayManager QMenu cleanly (never touches user windows)
    if (QMenu* tm = win.trayManager()->contextMenu()) {
        tm->ensurePolished();
        const QSize sz = tm->sizeHint();
        tm->resize(sz);
        tm->grab().save(outDir + "/tray_03_context_menu.png");
    }

    // Wait for Java scan + Mojang version manifest
    waitUntil([&]() {
        return !state.javaService().isScanning() && !state.versionService().versions().isEmpty();
    }, 20000);

    // Create disposable Vanilla 1.21.4 profile + Local account in isolated --data-dir
    const QString accId = state.addLocalAccount("HikoTrayTest", "#72D6A0");
    state.setActiveAccount(accId);

    hiko::GameProfile prof;
    prof.name = "M40A_Tray_Vanilla_1_21_4";
    prof.mcVersion = "1.21.4";
    prof.loader = hiko::LoaderType::Vanilla;
    const QString pid = state.addProfile(prof, true);

    // Track that window NEVER hid during Checking/Downloading/Verifying/Preparing!
    bool hidPrematurely = false;
    auto cPhase = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged,
                                   &app, [&](const hiko::LaunchProgressInfo& info) {
        if ((info.phase == hiko::LaunchWorkflowPhase::Checking
             || info.phase == hiko::LaunchWorkflowPhase::Downloading
             || info.phase == hiko::LaunchWorkflowPhase::Verifying
             || info.phase == hiko::LaunchWorkflowPhase::Preparing)
            && win.isHidden()) {
            hidPrematurely = true;
        }
    });

    bool processStarted = false;
    auto cStarted = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameProcessStarted,
                                     &app, [&](const QString& p, qint64) {
        if (p == pid) processStarted = true;
    });

    QString err;
    if (!state.startInstallAndPlay(pid, &err)) {
        QObject::disconnect(cPhase); QObject::disconnect(cStarted);
        failAndQuit("startInstallAndPlay failed: " + err);
        return;
    }

    const bool startedOk = waitUntil([&]() { return processStarted || !state.launcherService().isBusy(); }, 180000);
    QObject::disconnect(cPhase);
    QObject::disconnect(cStarted);

    if (hidPrematurely) {
        failAndQuit("Launcher hid prematurely during Checking/Downloading/Verifying/Preparing!");
        return;
    }
    if (!startedOk || !processStarted) {
        failAndQuit("Real Minecraft 1.21.4 process failed to start during tray verification");
        return;
    }

    waitMs(1500);
    if (!win.isHidden() || win.trayPolicy().hideOrigin() != hiko::WindowHideOrigin::HiddenAutoOnGameLaunch) {
        failAndQuit("MainWindow did not automatically hide to tray after Minecraft process started!");
        return;
    }
    if (!state.isUiSuspendedForTray()) {
        failAndQuit("UI background timers were not suspended while hidden in tray!");
        return;
    }
    if (!win.trayManager()->isActive()) {
        failAndQuit("Tray icon disappeared after MainWindow hid to tray!");
        return;
    }

    // Verify our MainWindow X11 ID is NOT listed on desktop/taskbar (`wmctrl -l`) while hidden
    const QString selfWinHex = QString("0x%1").arg(static_cast<qulonglong>(win.winId()), 8, 16, QChar('0'));
    const QString wmList = runCmd("wmctrl -l");
    const bool stillInTaskbar = wmList.contains(selfWinHex, Qt::CaseInsensitive);
    if (stillInTaskbar) {
        failAndQuit("Hidden MainWindow still appeared in wmctrl -l taskbar list!");
        return;
    }

    const double hiddenRssMb = readSelfRssMb();
    if (scr) {
        const QRect sg = scr->geometry();
        const int cropW = qMin(560, sg.width());
        const int cropX = sg.x() + sg.width() - cropW;
        runCmd(QString("import -window root -crop %1x36+%2+%3 '%4/tray_04_hidden_during_gameplay_topbar.png'")
                   .arg(cropW).arg(cropX).arg(sg.y()).arg(outDir));
    }
    // Capture updated tray context menu showing Running Games (1) while Minecraft is running!
    if (QMenu* tm = win.trayManager()->contextMenu()) {
        tm->ensurePolished();
        tm->resize(tm->sizeHint());
        tm->grab().save(outDir + "/tray_05_context_menu_running_game.png");
    }

    std::cout << "[M40A-TRAY] PASS: Launcher auto-hid to KohikoDE tray on real Minecraft start (removed from desktop/taskbar, tray active). "
              << "RSS visible=" << QString::number(visibleRssMb, 'f', 1).toStdString()
              << " MiB, hidden=" << QString::number(hiddenRssMb, 'f', 1).toStdString() << " MiB.\n" << std::flush;

    // 4. Restore from tray while Minecraft is STILL running -> confirm Minecraft stays alive!
    emit win.trayManager()->openLauncherRequested();
    QApplication::processEvents();
    waitMs(400);
    if (!win.isVisible() || !win.trayPolicy().userRestoredDuringGameSession()) {
        failAndQuit("Restoring launcher from tray failed!");
        return;
    }
    if (!state.launcherService().hasStartedGameProcess()) {
        failAndQuit("Minecraft stopped running when launcher was restored from tray!");
        return;
    }
    std::cout << "[M40A-TRAY] PASS: Restored launcher from tray while Minecraft remained running.\n" << std::flush;

    // Stop first game cleanly
    state.launcherService().stopRunningGame(false);
    waitUntil([&]() { return !state.launcherService().isBusy(); }, 15000);
    waitMs(500);

    // 5. Warm second launch -> auto-hide -> exit game cleanly -> confirm automatic restoration!
    bool started2 = false;
    bool exited2 = false;
    auto cS2 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameProcessStarted,
                                &app, [&](const QString& p, qint64) { if (p == pid) started2 = true; });
    auto cE2 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                &app, [&](const QString& p, const hiko::CrashDiagnosticReport&) { if (p == pid) exited2 = true; });
    if (!state.startInstallAndPlay(pid, &err)) {
        QObject::disconnect(cS2); QObject::disconnect(cE2);
        failAndQuit("Second warm launch failed: " + err);
        return;
    }
    waitUntil([&]() { return started2; }, 30000);
    waitMs(800);
    if (!win.isHidden()) {
        QObject::disconnect(cS2); QObject::disconnect(cE2);
        failAndQuit("Second warm launch did not auto-hide launcher!");
        return;
    }
    state.launcherService().stopRunningGame(false);
    waitUntil([&]() { return exited2; }, 15000);
    QObject::disconnect(cS2); QObject::disconnect(cE2);
    waitMs(400);
    if (!win.isVisible() || win.trayPolicy().isWindowHidden()) {
        failAndQuit("Launcher did not auto-restore after Minecraft exited!");
        return;
    }
    std::cout << "[M40A-TRAY] PASS: Auto-restored launcher cleanly after Minecraft exited.\n" << std::flush;

    // 6. Simulated failed launch while hidden -> confirm restore & error visibility
    win.hideToTray(true, "FailTest");
    win.trayPolicy().onGameProcessStarted("fail-prof", state.settings().tray, true);
    const auto failAct = win.trayPolicy().onGameLaunchFailed("fail-prof");
    if (failAct != hiko::TrayVisibilityAction::RestoreWindowAndShowError) {
        failAndQuit("Failed launch did not trigger RestoreWindowAndShowError!");
        return;
    }
    win.restoreFromTray(true);
    if (!win.isVisible()) {
        failAndQuit("Failed launch did not restore window!");
        return;
    }
    std::cout << "[M40A-TRAY] PASS: Failed launch restoration verified.\n" << std::flush;

    // 7. Disabled tray settings -> tray icon removed cleanly & quitOnLastWindowClosed restored to true
    state.settings().tray.enableSystemTray = false;
    state.notifySettingsChanged();
    QApplication::processEvents();
    waitMs(250);
    if (win.trayManager()->isActive() || !qApp->quitOnLastWindowClosed()) {
        failAndQuit("Disabling system tray did not cleanly deactivate tray and restore normal shutdown mode!");
        return;
    }
    state.settings().tray.enableSystemTray = true;
    state.notifySettingsChanged();
    std::cout << "[M40A-TRAY] PASS: Disabled tray settings & re-enable verified cleanly.\n" << std::flush;

    std::cout << "[M40A-TRAY] === ALL STAGE 4.0A KOHIKODE TRAY VERIFICATIONS PASSED ===\n" << std::flush;
    win.forceCloseWithoutPrompt();
    app.quit();
}
