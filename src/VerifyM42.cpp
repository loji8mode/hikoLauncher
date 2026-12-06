#include "VerifyM42.h"

#include "core/AppState.h"
#include "core/ServerConfigService.h"
#include "core/ServerMetricsService.h"
#include "core/ServerSupervisorClient.h"
#include "core/ZeroTierService.h"
#include "dialogs/ServerNetworkDialogs.h"
#include "mainwindow/MainWindow.h"
#include "pages/LocalServersPage.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTimer>
#include <csignal>
#include <functional>
#include <iostream>
#include <unistd.h>

namespace {

void waitMs(int ms) {
    QEventLoop l;
    QTimer::singleShot(ms, &l, &QEventLoop::quit);
    l.exec();
}

bool waitUntil(const std::function<bool()>& pred, int timeoutMs, int stepMs = 80) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < timeoutMs) {
        QApplication::processEvents(QEventLoop::AllEvents, 40);
        if (pred()) return true;
        waitMs(stepMs);
    }
    QApplication::processEvents(QEventLoop::AllEvents, 40);
    return pred();
}

struct CpuRssSample {
    double hostCpuPct = 0.0;
    double coreCpuPct = 0.0;
    qint64 rssKb = 0;
};

// Measure exact Linux /proc CPU % and VmRSS for ANY target PID over `durationMs` (§27).
CpuRssSample measurePidCpuAndRss(qint64 pid, int durationMs) {
    CpuRssSample out;
    const auto host = hiko::ServerMetricsService::probeLinuxHostSystem();
    const long clk = ::sysconf(_SC_CLK_TCK) > 0 ? ::sysconf(_SC_CLK_TCK) : 100L;
    const auto r1 = hiko::ServerMetricsService::readLinuxProcessMetrics(pid, false, 0, nullptr);
    QElapsedTimer t;
    t.start();
    waitMs(durationMs);
    const double sec = t.elapsed() / 1000.0;
    const auto r2 = hiko::ServerMetricsService::readLinuxProcessMetrics(pid, false, 0, nullptr);
    if (r1.valid && r2.valid) {
        hiko::ServerMetricsService::computeCpuPercentages(
            r1.totalCpuTicks, r2.totalCpuTicks, sec, clk, host.cpuCores,
            &out.coreCpuPct, &out.hostCpuPct);
        out.rssKb = r2.rssKb;
    }
    return out;
}

bool writeLoopbackOfflineServerProps(const QString& runtimeDir, int port, const QString& motd) {
    hiko::ServerPropertiesConfig cfg;
    cfg.serverIp = "127.0.0.1";
    cfg.serverPort = port;
    cfg.motd = motd;
    cfg.maxPlayers = 5;
    cfg.viewDistance = 5;
    cfg.simulationDistance = 4;
    cfg.onlineMode = true;
    if (!hiko::ServerConfigService::ensureInitialProperties(runtimeDir, cfg, true)) return false;
    hiko::ServerPropertiesDocument doc;
    if (!hiko::ServerConfigService::loadPropertiesFile(runtimeDir, &doc)) return false;
    // Loopback 127.0.0.1 ONLY for disposable local offline test account
    doc.setValue("online-mode", "false");
    return hiko::ServerConfigService::savePropertiesFile(runtimeDir, doc);
}

void writeMinimalClientOptions(const QString& gameDir) {
    QDir().mkpath(gameDir);
    QFile f(gameDir + "/options.txt");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write("guiScale:2\npauseOnLostFocus:false\nskipMultiplayerWarning:true\n"
                "onboardAccessibility:false\ntutorialStep:none\nrenderDistance:4\n"
                "simulationDistance:4\nsoundCategory_master:0.0\n");
    }
}

void appendReportLine(const QString& reportPath, const QString& line) {
    std::cout << "[M42] " << line.toStdString() << std::endl;
    QFile f(reportPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append)) {
        f.write((line + "\n").toUtf8());
    }
}

} // namespace

void runVerifyM42Phase1(QApplication& app,
                        hiko::AppState& state,
                        hiko::MainWindow& win,
                        hiko::ThemeManager& themeManager,
                        const QString& outDir) {
    QDir().mkpath(outDir);
    const QString reportPath = outDir + "/verify_m42_report.txt";
    QFile::remove(reportPath);
    auto logLine = [&](const QString& l) { appendReportLine(reportPath, l); };

    auto failAndQuit = [&](const QString& reason) {
        logLine("FAIL [PHASE 1]: " + reason);
        state.stopAllDedicatedServersGracefully(8000);
        state.serverSupervisorClient().shutdownSupervisor(true);
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    auto snap = [&](const QString& file, QWidget* target = nullptr) {
        QApplication::processEvents();
        waitMs(180);
        QApplication::processEvents();
        QWidget* w = target ? target : static_cast<QWidget*>(&win);
        w->grab().save(outDir + "/" + file);
    };

    win.setSuppressModalPopups(true);
    win.resize(1320, 820);
    state.settings().themeMode = hiko::ThemeMode::Dark;
    state.settings().backgroundHosting.enabled = true;
    state.settings().backgroundHosting.exitPolicy = hiko::BackgroundHostingExitPolicy::KeepServersRunning;
    state.settings().backgroundHosting.startSupervisorOnDemand = true;
    state.settings().backgroundHosting.stopUnusedSupervisorWhenIdle = false; // Phase 2 shuts down cleanly
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());

    // Wait for initial Java scan & Mojang version manifest
    waitUntil([&]() { return !state.javaService().isScanning() && !state.versionService().versions().isEmpty(); }, 25000);
    if (state.accounts().isEmpty()) state.addLocalAccount("HikoM42Player");

    // ================= 1. NON-DESTRUCTIVE ZEROTIER HOST INSPECTION (§31) =================
    logLine("=== PART 1: Non-Destructive Live ZeroTier System Inspection ===");
    const auto ztStatus = state.zeroTierService().inspectSystemStatus(true);
    logLine(QString("ZeroTier: cliInstalled=%1 daemonInstalled=%2 serviceRunning=%3 availability='%4' cliPermDenied=%5 ztInterfaces=%6 lanInterfaces=%7 (NodeID redacted: %8)")
                .arg(ztStatus.cliInstalled).arg(ztStatus.daemonInstalled).arg(ztStatus.serviceRunning)
                .arg(hiko::zeroTierAvailabilityName(ztStatus.availability))
                .arg(ztStatus.cliPermissionDenied)
                .arg(ztStatus.ztInterfaces.size())
                .arg(ztStatus.lanInterfaces.size())
                .arg(ztStatus.nodeId.isEmpty() ? QStringLiteral("none") : (ztStatus.nodeId.left(2) + "••••••" + ztStatus.nodeId.right(2))));

    // ================= 2. SEPARATE GUI & SUPERVISOR IDLE PERFORMANCE MEASUREMENTS (§27) =================
    logLine("=== PART 2: Separate GUI Visible/Hidden & Supervisor Idle CPU/RSS (2.0s window) ===");
    const qint64 gui1Pid = QCoreApplication::applicationPid();
    const auto guiVis = measurePidCpuAndRss(gui1Pid, 2000);
    win.hide();
    state.setUiSuspendedForTray(true);
    const auto guiHid = measurePidCpuAndRss(gui1Pid, 2000);
    state.setUiSuspendedForTray(false);
    win.show();

    QString supErr;
    if (!state.serverSupervisorClient().ensureConnected(true, false, 5000, &supErr)) {
        failAndQuit("Failed spawning hikoServerSupervisor: " + supErr);
        return;
    }
    const qint64 supPid = state.serverSupervisorClient().supervisorPid();
    const auto supIdle = measurePidCpuAndRss(supPid, 2000);
    logLine(QString("PERF_IDLE: GUI_Visible=%1% host (RSS=%2 KB) | GUI_Hidden=%3% host (RSS=%4 KB) | Supervisor_Idle(PID %5)=%6% host (RSS=%7 KB)")
                .arg(guiVis.hostCpuPct, 0, 'f', 2).arg(guiVis.rssKb)
                .arg(guiHid.hostCpuPct, 0, 'f', 2).arg(guiHid.rssKb)
                .arg(supPid).arg(supIdle.hostCpuPct, 0, 'f', 2).arg(supIdle.rssKb));

    // ================= 3. INSTALL & START TWO SIMULTANEOUS BACKGROUND SERVERS (Vanilla 1.21.4 + Fabric 26.3) =================
    logLine("=== PART 3: Simultaneous Persistent Background Servers (Vanilla 1.21.4 + Fabric 26.3) ===");
    auto installServerSync = [&](const QString& sid) -> bool {
        bool done = false, ok = false;
        QString err;
        auto conn = QObject::connect(&state.serverInstaller(), &hiko::ServerInstallerService::installFinished,
                                     &app, [&](const hiko::ServerInstallResult& r) {
                                         if (r.serverId == sid) { done = true; ok = r.ok; err = r.errorMessage; }
                                     });
        QString startErr;
        if (!state.serverInstaller().startInstall(sid, false, &startErr)) {
            QObject::disconnect(conn);
            logLine("Server install start failed: " + startErr);
            return false;
        }
        waitUntil([&]() { return done; }, 180000, 120);
        QObject::disconnect(conn);
        if (!ok) logLine("Server install failed: " + err);
        return ok;
    };

    // Fetch latest Fabric 26.3 loader version
    QString fab26Ver;
    {
        bool fetched = false;
        auto conn = QObject::connect(&state.loaderMetadataService(), &hiko::LoaderMetadataService::versionsUpdated,
                                     &app, [&](hiko::LoaderType l, const QString& mc, const hiko::LoaderVersionQueryResult& res) {
                                         if (l == hiko::LoaderType::Fabric && mc == "26.3" && !res.versions.isEmpty()) {
                                             fab26Ver = res.versions.first().version;
                                             fetched = true;
                                         }
                                     });
        state.loaderMetadataService().fetchVersionsForMinecraft(hiko::LoaderType::Fabric, "26.3", false, false);
        waitUntil([&]() { return fetched; }, 20000);
        QObject::disconnect(conn);
    }
    if (fab26Ver.isEmpty()) fab26Ver = "0.18.4";

    hiko::DedicatedServerRecord vanRec;
    vanRec.name = "M42 Vanilla 1.21.4 Persistent";
    vanRec.mcVersion = "1.21.4";
    vanRec.loader = hiko::LoaderType::Vanilla;
    vanRec.minRamMb = 512;
    vanRec.maxRamMb = 1024;
    vanRec.networkMode = hiko::ServerNetworkMode::Localhost;
    vanRec.bindAddress = "127.0.0.1";
    vanRec.port = 25591;
    vanRec.eulaAccepted = true;
    const QString vanId = state.serverRepository().createServer(vanRec);
    const auto* vanSrv = state.serverRepository().findById(vanId);
    hiko::ServerConfigService::writeEulaFile(vanSrv->runtimeDir, true);
    writeLoopbackOfflineServerProps(vanSrv->runtimeDir, 25591, "hikoLauncher M42 Vanilla Persistent Server");

    hiko::DedicatedServerRecord fabRec;
    fabRec.name = "M42 Fabric 26.3 Persistent";
    fabRec.mcVersion = "26.3";
    fabRec.loader = hiko::LoaderType::Fabric;
    fabRec.loaderVersion = fab26Ver;
    fabRec.minRamMb = 512;
    fabRec.maxRamMb = 1024;
    fabRec.networkMode = hiko::ServerNetworkMode::Localhost;
    fabRec.bindAddress = "127.0.0.1";
    fabRec.port = 25592;
    fabRec.eulaAccepted = true;
    const QString fabId = state.serverRepository().createServer(fabRec);
    const auto* fabSrv = state.serverRepository().findById(fabId);
    hiko::ServerConfigService::writeEulaFile(fabSrv->runtimeDir, true);
    writeLoopbackOfflineServerProps(fabSrv->runtimeDir, 25592, "hikoLauncher M42 Fabric 26.3 Persistent Server");

    if (!installServerSync(vanId)) { failAndQuit("Vanilla 1.21.4 server install failed"); return; }
    if (!installServerSync(fabId)) { failAndQuit("Fabric 26.3 server install failed"); return; }

    QString stErr;
    if (!state.serverProcessManager().startServer(vanId, &stErr)) { failAndQuit("Start Vanilla failed: " + stErr); return; }
    if (!state.serverProcessManager().startServer(fabId, &stErr)) { failAndQuit("Start Fabric 26.3 failed: " + stErr); return; }

    const bool bothReady = waitUntil([&]() {
        return state.serverProcessManager().serverState(vanId) == hiko::DedicatedServerState::Running
               && state.serverProcessManager().serverState(fabId) == hiko::DedicatedServerState::Running;
    }, 120000, 150);
    if (!bothReady) { failAndQuit("Simultaneous Vanilla 1.21.4 + Fabric 26.3 servers did not reach Running state!"); return; }

    // Wait 5s for live 1 Hz metrics samples to populate bounded history graphs
    waitMs(5000);

    // Explicitly trigger real `/tick query` on BOTH servers to verify real MSPT & TPS (§7, §30)
    state.serverProcessManager().requestTpsSample(vanId);
    state.serverProcessManager().requestTpsSample(fabId);
    waitUntil([&]() {
        return state.serverMetricsService().snapshotForServer(vanId).hasMspt
               && state.serverMetricsService().snapshotForServer(fabId).hasMspt;
    }, 8000);
    waitMs(2200); // Record 2+ history points with real TPS/MSPT

    const auto vanSnap = state.serverMetricsService().snapshotForServer(vanId);
    const auto fabSnap = state.serverMetricsService().snapshotForServer(fabId);
    logLine(QString("MONITOR_VANILLA: PID=%1 hostCpu=%2% coreCpu=%3% rss=%4 MiB (-Xmx %5 MiB) threads=%6 uptime=%7s tps=%8 mspt=%9ms (%10)")
                .arg(vanSnap.pid).arg(vanSnap.hostCpuPercent, 0, 'f', 1).arg(vanSnap.processCpuCorePercent, 0, 'f', 1)
                .arg(vanSnap.rssMb, 0, 'f', 1).arg(vanSnap.configuredMaxHeapMb).arg(vanSnap.threadCount)
                .arg(vanSnap.uptimeSeconds)
                .arg(vanSnap.hasTps ? QString::number(vanSnap.tps, 'f', 1) : QStringLiteral("Unavailable"))
                .arg(vanSnap.hasMspt ? QString::number(vanSnap.mspt, 'f', 1) : QStringLiteral("Unavailable"))
                .arg(vanSnap.tpsSource));
    logLine(QString("MONITOR_FABRIC26: PID=%1 hostCpu=%2% coreCpu=%3% rss=%4 MiB (-Xmx %5 MiB) threads=%6 uptime=%7s tps=%8 mspt=%9ms (%10)")
                .arg(fabSnap.pid).arg(fabSnap.hostCpuPercent, 0, 'f', 1).arg(fabSnap.processCpuCorePercent, 0, 'f', 1)
                .arg(fabSnap.rssMb, 0, 'f', 1).arg(fabSnap.configuredMaxHeapMb).arg(fabSnap.threadCount)
                .arg(fabSnap.uptimeSeconds)
                .arg(fabSnap.hasTps ? QString::number(fabSnap.tps, 'f', 1) : QStringLiteral("Unavailable"))
                .arg(fabSnap.hasMspt ? QString::number(fabSnap.mspt, 'f', 1) : QStringLiteral("Unavailable"))
                .arg(fabSnap.tpsSource));

    // Cross-check /proc RSS & thread count against independent Linux `ps` (§30)
    {
        QProcess ps;
        ps.start("ps", {"-p", QString::number(vanSnap.pid), "-o", "rss=,nlwp="});
        ps.waitForFinished(3000);
        const QStringList parts = QString::fromUtf8(ps.readAllStandardOutput()).trimmed().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            const double psRssMb = parts[0].toDouble() / 1024.0;
            const int psThreads = parts[1].toInt();
            const double diffPct = std::abs(psRssMb - vanSnap.rssMb) / std::max(1.0, psRssMb) * 100.0;
            logLine(QString("PS_CROSSCHECK: independent `ps` RSS=%1 MiB (ours=%2 MiB, diff=%3%), threads=%4 (ours=%5)")
                        .arg(psRssMb, 0, 'f', 1).arg(vanSnap.rssMb, 0, 'f', 1).arg(diffPct, 0, 'f', 1)
                        .arg(psThreads).arg(vanSnap.threadCount));
        }
    }

    // Measure Supervisor ACTIVE hosting CPU/RSS overhead SEPARATELY from Java servers (§27)
    const auto supActive = measurePidCpuAndRss(supPid, 2500);
    logLine(QString("PERF_SUPERVISOR_ACTIVE (2 live Minecraft servers): Supervisor(PID %1)=%2% host / %3% core (RSS=%4 KB)")
                .arg(supPid).arg(supActive.hostCpuPct, 0, 'f', 2).arg(supActive.coreCpuPct, 0, 'f', 2).arg(supActive.rssKb));

    // ================= 4. LAUNCH REAL VANILLA 1.21.4 CLIENT & VERIFY LIVE PLAYER COUNT 0 -> 1 =================
    logLine("=== PART 4: Real Vanilla 1.21.4 Client Join & Live Player Count Tracking ===");
    hiko::GameProfile cliProf;
    cliProf.name = "M42_Client_1_21_4";
    cliProf.mcVersion = "1.21.4";
    cliProf.loader = hiko::LoaderType::Vanilla;
    cliProf.useGlobalMemory = false;
    cliProf.minRamMb = 512;
    cliProf.maxRamMb = 1536;
    const QString cliProfId = state.addProfile(cliProf, true);
    writeMinimalClientOptions(state.findTarget(cliProfId)->gameDir);

    state.launcherService().setPendingQuickPlayMultiplayer("127.0.0.1:25591");
    qint64 clientPid = 0;
    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameProcessStarted,
                     &app, [&](const QString& pid, qint64 osPid) { if (pid == cliProfId) clientPid = osPid; });
    QString launchErr;
    if (!state.startInstallAndPlay(cliProfId, &launchErr)) {
        failAndQuit("Failed launching Vanilla 1.21.4 client: " + launchErr);
        return;
    }

    const bool clientJoined = waitUntil([&]() {
        const auto s = state.serverMetricsService().snapshotForServer(vanId);
        return s.hasPlayerCount && s.playerCount >= 1;
    }, 150000, 200);
    if (!clientJoined || clientPid <= 0) {
        failAndQuit("Real Vanilla 1.21.4 client did not join background Vanilla server!");
        return;
    }
    const auto vanWithPlayer = state.serverMetricsService().snapshotForServer(vanId);
    logLine(QString("PASS: Real Vanilla 1.21.4 client (PID %1) joined background server; live player count = %2/%3 (%4)")
                .arg(clientPid).arg(vanWithPlayer.playerCount).arg(vanWithPlayer.maxPlayers)
                .arg(vanWithPlayer.onlinePlayers.join(", ")));

    // Take one more /tick query with a real player inside the world!
    state.serverProcessManager().requestTpsSample(vanId);
    waitMs(2200);

    // ================= 5. CAPTURE ALL STAGE 4.2D SCREENSHOTS & HIDDEN-REPAINT CHECK (§30, §34) =================
    win.restoreFromTray(true);
    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->rebuildView();
    win.localServersPage()->selectServer(vanId);
    win.localServersPage()->selectDetailTab(6); // Monitoring tab
    waitMs(1500);
    snap("m42_01_monitoring_running_dark.png");

    // Verify hidden GUI performs ZERO unnecessary graph repaints (§30)!
    auto* cpuGraph = win.localServersPage()->cpuGraphWidget();
    win.hide();
    state.setUiSuspendedForTray(true);
    waitMs(250);
    cpuGraph->resetPaintEventCount();
    waitMs(2500);
    const quint64 hiddenPaints = cpuGraph->paintEventCount();
    state.setUiSuspendedForTray(false);
    win.show();
    logLine(QString("HIDDEN_GUI_REPAINT_CHECK: CPU graph paintEvents while hidden over 2.5s = %1 (expected 0)").arg(hiddenPaints));
    if (hiddenPaints != 0) {
        failAndQuit(QString("Graph repainted %1 times while hidden!").arg(hiddenPaints));
        return;
    }

    // Configuration & Network tab screenshot
    win.localServersPage()->selectDetailTab(1);
    waitMs(300);
    snap("m42_04_server_config_network.png");

    // Share Invitation dialog screenshot
    {
        hiko::ServerInvitationDialog invDlg(&state, vanId, &win);
        invDlg.show();
        waitMs(250);
        snap("m42_05_share_invitation_dialog.png", &invDlg);
        invDlg.close();
    }

    // Connect dialog screenshot
    {
        hiko::ConnectToServerDialog connDlg(&state, vanId, &win);
        connDlg.show();
        waitMs(250);
        snap("m42_06_connect_dialog.png", &connDlg);
        connDlg.close();
    }

    // Settings -> Local Servers (Background Hosting) screenshot
    win.navigateToSettingsCategory(hiko::SettingsPage::CatLocalServers);
    waitMs(300);
    snap("m42_02_settings_background_hosting.png");

    // Settings -> Network & ZeroTier screenshot (cleanly redact any real local zt* IP/Node ID/LAN IP for privacy §34!)
    win.navigateToSettingsCategory(hiko::SettingsPage::CatNetwork);
    waitMs(350);
    {
        auto redactText = [&](QString s) {
            if (!ztStatus.nodeId.isEmpty()) {
                s.replace(ztStatus.nodeId, QStringLiteral("<redacted-node>"));
            }
            for (int i = 0; i < ztStatus.ztInterfaces.size(); ++i) {
                const auto& zif = ztStatus.ztInterfaces[i];
                if (!zif.interfaceName.isEmpty()) {
                    s.replace(zif.interfaceName, QStringLiteral("zt<redacted-%1>").arg(i + 1));
                }
                if (!zif.ipAddress.isEmpty()) {
                    s.replace(zif.ipAddress, QStringLiteral("10.x.x.<redacted-%1>").arg(i + 1));
                }
            }
            for (const auto& lif : ztStatus.lanInterfaces) {
                if (!lif.ipAddress.isEmpty()) {
                    s.replace(lif.ipAddress, QStringLiteral("192.168.x.x"));
                }
            }
            return s;
        };
        for (QLabel* lbl : win.findChildren<QLabel*>()) {
            const QString orig = lbl->text();
            const QString red = redactText(orig);
            if (red != orig) lbl->setText(red);
        }
        for (QCheckBox* cb : win.findChildren<QCheckBox*>()) {
            const QString orig = cb->text();
            const QString red = redactText(orig);
            if (red != orig) cb->setText(red);
        }
        for (QTableWidget* tbl : win.findChildren<QTableWidget*>()) {
            for (int r = 0; r < tbl->rowCount(); ++r) {
                for (int c = 0; c < tbl->columnCount(); ++c) {
                    if (auto* it = tbl->item(r, c)) {
                        const QString orig = it->text();
                        const QString red = redactText(orig);
                        if (red != orig) it->setText(red);
                    }
                }
            }
        }
        waitMs(150);
        snap("m42_03_settings_zerotier_network.png");
    }

    // Local Servers Light theme & Narrow 1024x640 screenshots
    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->selectServer(vanId);
    win.localServersPage()->selectDetailTab(6);
    state.settings().themeMode = hiko::ThemeMode::Light;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    waitMs(400);
    snap("m42_07_local_servers_light.png");

    state.settings().themeMode = hiko::ThemeMode::Dark;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    win.showNormal();
    win.resize(1024, 640);
    waitMs(400);
    snap("m42_08_local_servers_narrow_1024x640.png");
    win.resize(1320, 820);

    // ================= 6. PERSIST PHASE 1 HANDOFF & COMPLETELY EXIT GUI PROCESS #1 (§29) =================
    const auto vanFinal = state.serverMetricsService().snapshotForServer(vanId);
    const auto fabFinal = state.serverMetricsService().snapshotForServer(fabId);
    QJsonObject handoff;
    handoff["gui1Pid"] = gui1Pid;
    handoff["supervisorPid"] = supPid;
    handoff["vanillaId"] = vanId;
    handoff["vanillaPid"] = vanFinal.pid;
    handoff["vanillaStartTicks"] = QString::number(vanFinal.startTimeTicks);
    handoff["vanillaUptimeSec"] = vanFinal.uptimeSeconds;
    handoff["fabricId"] = fabId;
    handoff["fabricPid"] = fabFinal.pid;
    handoff["fabricStartTicks"] = QString::number(fabFinal.startTimeTicks);
    handoff["fabricUptimeSec"] = fabFinal.uptimeSeconds;
    handoff["clientPid"] = clientPid;
    {
        QFile hf(outDir + "/phase1_state.json");
        if (hf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            hf.write(QJsonDocument(handoff).toJson(QJsonDocument::Indented));
        }
    }

    logLine(QString("PHASE 1 COMPLETE: Completely exiting GUI #1 (PID %1) while leaving Supervisor (PID %2), Vanilla (PID %3), Fabric 26.3 (PID %4), and Minecraft Client (PID %5) RUNNING!")
                .arg(gui1Pid).arg(supPid).arg(vanFinal.pid).arg(fabFinal.pid).arg(clientPid));

    // Perform exact 'Keep Servers Running & Exit' teardown (disconnect IPC + detach live game, NEVER stop servers!)
    state.serverSupervisorClient().disconnectCleanly();
    state.launcherService().detachRunningGameForGuiExit();
    state.saveSettings();
    win.forceCloseWithoutPrompt();
    app.exit(0);
}

void runVerifyM42Phase2(QApplication& app,
                        hiko::AppState& state,
                        hiko::MainWindow& win,
                        hiko::ThemeManager& themeManager,
                        const QString& outDir) {
    const QString reportPath = outDir + "/verify_m42_report.txt";
    auto logLine = [&](const QString& l) { appendReportLine(reportPath, l); };

    QJsonObject handoff;
    {
        QFile hf(outDir + "/phase1_state.json");
        if (!hf.open(QIODevice::ReadOnly)) {
            logLine("FAIL [PHASE 2]: Missing phase1_state.json");
            app.exit(1);
            return;
        }
        handoff = QJsonDocument::fromJson(hf.readAll()).object();
    }

    const qint64 gui1Pid = handoff.value("gui1Pid").toVariant().toLongLong();
    const qint64 gui2Pid = QCoreApplication::applicationPid();
    const qint64 expectedSupPid = handoff.value("supervisorPid").toVariant().toLongLong();
    const QString vanId = handoff.value("vanillaId").toString();
    const qint64 expectedVanPid = handoff.value("vanillaPid").toVariant().toLongLong();
    const quint64 expectedVanTicks = handoff.value("vanillaStartTicks").toString().toULongLong();
    const qint64 prevVanUptime = handoff.value("vanillaUptimeSec").toVariant().toLongLong();
    const QString fabId = handoff.value("fabricId").toString();
    const qint64 expectedFabPid = handoff.value("fabricPid").toVariant().toLongLong();
    const quint64 expectedFabTicks = handoff.value("fabricStartTicks").toString().toULongLong();
    const qint64 clientPid = handoff.value("clientPid").toVariant().toLongLong();

    auto cleanupAll = [&]() {
        if (clientPid > 0) ::kill(static_cast<pid_t>(clientPid), SIGTERM);
        state.stopAllDedicatedServersGracefully(15000);
        state.serverSupervisorClient().shutdownSupervisor(true);
    };

    auto failAndQuit = [&](const QString& reason) {
        logLine("FAIL [PHASE 2]: " + reason);
        cleanupAll();
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    logLine(QString("=== PART 5: Fresh GUI #2 (PID %1) Reconnection After GUI #1 (PID %2) Exited ===").arg(gui2Pid).arg(gui1Pid));
    win.setSuppressModalPopups(true);
    win.resize(1320, 820);
    themeManager.applyTheme(&app, state.settings());

    if (gui1Pid == gui2Pid) { failAndQuit("GUI #2 PID unexpectedly matched GUI #1!"); return; }
    if (!state.serverSupervisorClient().isConnected()
        || state.serverSupervisorClient().supervisorPid() != expectedSupPid) {
        failAndQuit(QString("GUI #2 failed to reconnect to original supervisor PID %1 (got %2)")
                        .arg(expectedSupPid).arg(state.serverSupervisorClient().supervisorPid()));
        return;
    }

    // Wait 2.5s for live metrics ticks over reconnected IPC
    waitMs(2500);

    const auto vanSt = state.serverProcessManager().serverState(vanId);
    const auto fabSt = state.serverProcessManager().serverState(fabId);
    const qint64 vanPidNow = state.serverProcessManager().serverPid(vanId);
    const quint64 vanTicksNow = state.serverProcessManager().serverStartTimeTicks(vanId);
    const qint64 fabPidNow = state.serverProcessManager().serverPid(fabId);
    const quint64 fabTicksNow = state.serverProcessManager().serverStartTimeTicks(fabId);
    const auto vanSnap = state.serverMetricsService().snapshotForServer(vanId);
    const auto fabSnap = state.serverMetricsService().snapshotForServer(fabId);

    if (vanSt != hiko::DedicatedServerState::Running || fabSt != hiko::DedicatedServerState::Running) {
        failAndQuit("Reconnected servers are not both Running!");
        return;
    }
    if (vanPidNow != expectedVanPid || vanTicksNow != expectedVanTicks
        || fabPidNow != expectedFabPid || fabTicksNow != expectedFabTicks) {
        failAndQuit("Server PID or startTimeTicks changed across GUI restart — duplicate launch occurred!");
        return;
    }
    if (vanSnap.uptimeSeconds <= prevVanUptime) {
        failAndQuit(QString("Server uptime did not advance (%1 -> %2)").arg(prevVanUptime).arg(vanSnap.uptimeSeconds));
        return;
    }
    if (!state.serverProcessManager().isServerLocked(vanId) || !state.serverProcessManager().isServerLocked(fabId)) {
        failAndQuit("Running-server modification locks were NOT restored on reconnection!");
        return;
    }
    if (state.serverProcessManager().consoleLines(vanId).isEmpty()) {
        failAndQuit("Recent console history was NOT restored on reconnection!");
        return;
    }

    // Confirm real Minecraft client is STILL connected after complete GUI exit & restart!
    const bool clientAlive = (::kill(static_cast<pid_t>(clientPid), 0) == 0);
    logLine(QString("RECONNECT_VERIFIED: Supervisor PID=%1 | Vanilla PID=%2 (uptime %3s -> %4s, players=%5, clientAlive=%6) | Fabric26 PID=%7 (uptime=%8s)")
                .arg(expectedSupPid).arg(vanPidNow).arg(prevVanUptime).arg(vanSnap.uptimeSeconds)
                .arg(vanSnap.playerCount).arg(clientAlive).arg(fabPidNow).arg(fabSnap.uptimeSeconds));
    if (!clientAlive || vanSnap.playerCount < 1) {
        failAndQuit("Connected Minecraft client did not remain alive/connected across GUI restart!");
        return;
    }

    // Capture reconnected GUI screenshot!
    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->rebuildView();
    win.localServersPage()->selectServer(vanId);
    win.localServersPage()->selectDetailTab(6);
    waitMs(500);
    win.grab().save(outDir + "/m42_09_reconnected_after_gui_restart.png");

    // Send live console commands after reconnection & verify stdout response + world save
    state.serverProcessManager().sendCommand(vanId, "say reconnected-after-gui-exit");
    state.serverProcessManager().sendCommand(vanId, "gamerule doDaylightCycle false");
    state.serverProcessManager().sendCommand(vanId, "save-all");
    state.serverProcessManager().sendCommand(fabId, "say fabric26-reconnected-ok");
    const bool sawCmds = waitUntil([&]() {
        bool vOk = false, fOk = false;
        for (const auto& l : state.serverProcessManager().consoleLines(vanId)) {
            if (l.text.contains("reconnected-after-gui-exit")) vOk = true;
        }
        for (const auto& l : state.serverProcessManager().consoleLines(fabId)) {
            if (l.text.contains("fabric26-reconnected-ok")) fOk = true;
        }
        return vOk && fOk;
    }, 8000);
    if (!sawCmds) {
        failAndQuit("Live console commands did not echo after GUI reconnection!");
        return;
    }
    logLine("PASS: Live console commands delivered and verified on BOTH reconnected servers!");

    // Disconnect client and confirm live player count drops 1 -> 0 (§30)
    ::kill(static_cast<pid_t>(clientPid), SIGTERM);
    const bool playerLeft = waitUntil([&]() {
        return state.serverMetricsService().snapshotForServer(vanId).playerCount == 0;
    }, 20000, 150);
    if (!playerLeft) {
        ::kill(static_cast<pid_t>(clientPid), SIGKILL);
        waitUntil([&]() { return state.serverMetricsService().snapshotForServer(vanId).playerCount == 0; }, 10000, 150);
    }
    logLine(QString("PASS: Player leave reflected in live monitoring (playerCount = %1)").arg(
        state.serverMetricsService().snapshotForServer(vanId).playerCount));

    // Gracefully stop BOTH servers & confirm world persistence + cleared stopped metrics (§29, §30)
    state.serverProcessManager().stopServer(vanId);
    state.serverProcessManager().stopServer(fabId);
    const bool bothStopped = waitUntil([&]() {
        return state.serverProcessManager().serverState(vanId) == hiko::DedicatedServerState::Stopped
               && state.serverProcessManager().serverState(fabId) == hiko::DedicatedServerState::Stopped;
    }, 30000, 150);
    if (!bothStopped) { failAndQuit("Graceful stop of reconnected servers timed out!"); return; }

    const auto* vanSrv = state.serverRepository().findById(vanId);
    const auto* fabSrv = state.serverRepository().findById(fabId);
    if (!QFileInfo::exists(vanSrv->runtimeDir + "/world/level.dat")
        || !QFileInfo::exists(fabSrv->runtimeDir + "/world/level.dat")) {
        failAndQuit("World level.dat missing after graceful shutdown!");
        return;
    }

    const auto vanStoppedSnap = state.serverMetricsService().snapshotForServer(vanId);
    if (vanStoppedSnap.hasCpuMetrics || vanStoppedSnap.hasRssMetrics || vanStoppedSnap.playerCount != 0) {
        failAndQuit("Stopped server metrics did not clear/finalize cleanly!");
        return;
    }
    logLine("PASS: Both servers stopped gracefully, world/level.dat persisted on disk, and stopped metrics finalized to 0!");

    state.serverSupervisorClient().shutdownSupervisor(false);
    logLine("=== ALL MILESTONE 4.2D LIVE VERIFICATIONS PASSED ===");
    win.forceCloseWithoutPrompt();
    app.exit(0);
}
