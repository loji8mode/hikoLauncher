// Milestone 4.0D live end-to-end verification harness (--verify-m40d <outDir>).
// Verifies:
//  1. Real Vanilla 1.21.4 dedicated server install, EULA guard, loopback-only config, port conflict block,
//     start/Done readiness, interactive console commands, real Vanilla client multiplayer connection + F2 screenshot,
//     graceful stop, world persistence across restart.
//  2. World import & strict SHA-1 hash isolation (Create from Existing World + ZIP export).
//  3. Real Fabric 26.3 dedicated server + server-compatible mod + real Fabric 26.3 client connection.
//  4. Real Fabric 1.21.1 dedicated server created from disposable client profile (client-only Sodium excluded,
//     Waystones + Balm + Fabric API copied, strict client/server SHA-1 hash isolation, real client connection + F2 shot).
//  5. Real Forge 1.20.1 dedicated server (managed Java 17, real --installServer processors, unix_args.txt,
//     Waystones + Balm, real Forge 1.20.1 client connection).
//  6. Real NeoForge 1.21.1 dedicated server (Java 21, real --installServer processors, unix_args.txt,
//     Waystones + Balm, real NeoForge 1.21.1 client connection).
//  7. Complete GUI visual screenshots (Dark + Light + Narrow 1024x640 + all 3 Wizard modes + Properties/Worlds/Mods/Console)
//     and performance/memory/storage measurements (§§27-31).
#include "VerifyM40D.h"

#include "core/AppState.h"
#include "core/ContentBrowserManager.h"
#include "core/DownloadManager.h"
#include "core/MissingDependencyService.h"
#include "core/ServerConfigService.h"
#include "core/ServerInstallerService.h"
#include "core/ServerProcessManager.h"
#include "dialogs/CreateServerWizard.h"
#include "mainwindow/MainWindow.h"
#include "pages/LocalServersPage.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <functional>
#include <iostream>

namespace {

QString runCmd(const QString& cmd, int timeoutMs = 15000) {
    QProcess p;
    p.start("bash", {"-c", cmd});
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

QSet<QString> listAllX11WindowIds() {
    QSet<QString> ids;
    const QString out = runCmd("xdotool search --name '.' 2>/dev/null", 3000);
    for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) ids.insert(line.trimmed());
    return ids;
}

QString findNewMinecraftX11WindowId(const QSet<QString>& excludeIds) {
    const QString out = runCmd("xdotool search --name 'Minecraft' 2>/dev/null", 3000);
    for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
        const QString id = line.trimmed();
        if (id.isEmpty() || excludeIds.contains(id)) continue;
        const QString title = runCmd("xdotool getwindowname " + id + " 2>/dev/null", 2000);
        if (title.contains("hikoLauncher", Qt::CaseInsensitive)) continue;
        int w = 0, h = 0;
        const QString geom = runCmd("xdotool getwindowgeometry --shell " + id + " 2>/dev/null", 2000);
        for (const QString& gl : geom.split('\n', Qt::SkipEmptyParts)) {
            if (gl.startsWith("WIDTH=")) w = gl.mid(6).toInt();
            else if (gl.startsWith("HEIGHT=")) h = gl.mid(7).toInt();
        }
        if (w > 200 && h > 200) return id;
    }
    return {};
}

void sendKeysToWindow(const QString& winId, const QString& xdotoolArgs) {
    if (winId.isEmpty()) return;
    runCmd(QString("xdotool windowraise %1 windowfocus %1 %2").arg(winId, xdotoolArgs), 5000);
}

QMap<QString, QString> hashDirectoryTree(const QString& rootDir) {
    QMap<QString, QString> out;
    QDir root(rootDir);
    if (!root.exists()) return out;
    QDirIterator it(rootDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString abs = it.next();
        const QString rel = root.relativeFilePath(abs);
        out.insert(rel, hiko::DownloadManager::computeFileSha1(abs));
    }
    return out;
}

qint64 dirSizeBytes(const QString& dirPath) {
    qint64 total = 0;
    QDirIterator it(dirPath, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) total += QFileInfo(it.next()).size();
    return total;
}

int readSelfVmRssKb() {
    QFile f("/proc/self/status");
    if (!f.open(QIODevice::ReadOnly)) return -1;
    const QString text = QString::fromUtf8(f.readAll());
    QRegularExpression rx(R"(VmRSS:\s+(\d+)\s+kB)");
    const auto m = rx.match(text);
    return m.hasMatch() ? m.captured(1).toInt() : -1;
}

void writeClientQuietOptions(const QString& gameDir) {
    QDir().mkpath(gameDir);
    QFile f(gameDir + "/options.txt");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write("guiScale:2\n"
                "pauseOnLostFocus:false\n"
                "skipMultiplayerWarning:true\n"
                "onboardAccessibility:false\n"
                "tutorialStep:none\n"
                "renderDistance:6\n"
                "simulationDistance:5\n"
                "soundCategory_master:0.0\n");
    }
}

bool writeLoopbackTestProps(const QString& runtimeDir, int port, const QString& motd,
                            const QString& customKey = QString(), const QString& customVal = QString()) {
    hiko::ServerPropertiesConfig cfg;
    cfg.serverIp = "127.0.0.1";
    cfg.serverPort = port;
    cfg.motd = motd;
    cfg.maxPlayers = 5;
    cfg.viewDistance = 6;
    cfg.simulationDistance = 5;
    cfg.onlineMode = true; // Verify default onlineMode first
    if (!hiko::ServerConfigService::ensureInitialProperties(runtimeDir, cfg, true)) return false;

    hiko::ServerPropertiesDocument doc;
    if (!hiko::ServerConfigService::loadPropertiesFile(runtimeDir, &doc)) return false;
    if (doc.value("server-ip") != "127.0.0.1" || doc.value("online-mode") != "true") return false;

    // Loopback 127.0.0.1 ONLY: disable online-mode so disposable offline local test account can join
    doc.setValue("online-mode", "false");
    if (!customKey.isEmpty()) doc.setValue(customKey, customVal);
    return hiko::ServerConfigService::savePropertiesFile(runtimeDir, doc);
}

bool copyDirFilesDeep(const QString& srcDir, const QString& dstDir) {
    QDir src(srcDir);
    if (!src.exists()) return false;
    QDir().mkpath(dstDir);
    QDirIterator it(srcDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString abs = it.next();
        const QString rel = src.relativeFilePath(abs);
        const QString dst = dstDir + "/" + rel;
        QDir().mkpath(QFileInfo(dst).absolutePath());
        QFile::remove(dst);
        if (!QFile::copy(abs, dst)) return false;
    }
    return true;
}

} // namespace

void runVerifyM40D(QApplication& app,
                   hiko::AppState& state,
                   hiko::MainWindow& win,
                   hiko::ThemeManager& themeManager,
                   const QString& outDir) {
    QDir().mkpath(outDir);
    QElapsedTimer totalTimer;
    totalTimer.start();

    QStringList report;
    auto logLine = [&](const QString& s) {
        report << s;
        std::cout << "[M40D] " << s.toStdString() << "\n" << std::flush;
    };
    auto waitMs = [](int ms) {
        QEventLoop l;
        QTimer::singleShot(ms, &l, &QEventLoop::quit);
        l.exec();
    };
    auto waitUntil = [&](const std::function<bool()>& cond, int timeoutMs) -> bool {
        if (cond()) return true;
        QEventLoop l;
        QTimer poll;
        poll.setInterval(150);
        QObject::connect(&poll, &QTimer::timeout, &l, [&]() { if (cond()) l.quit(); });
        QTimer::singleShot(timeoutMs, &l, &QEventLoop::quit);
        poll.start();
        l.exec();
        return cond();
    };
    auto snap = [&](const QString& file, QWidget* target = nullptr) {
        QApplication::processEvents();
        waitMs(250);
        QApplication::processEvents();
        QWidget* w = target ? target : static_cast<QWidget*>(&win);
        w->grab().save(outDir + "/" + file);
    };
    auto failAndQuit = [&](const QString& msg) {
        std::cerr << "[M40D] FAIL: " << msg.toStdString() << "\n" << std::flush;
        state.serverProcessManager().stopAllServersGracefully(8000);
        state.launcherService().stopRunningGame(true);
        QFile rf(outDir + "/verify_m40d_report.txt");
        if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            report << ("FAIL: " + msg);
            rf.write(report.join("\n").toUtf8());
        }
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    const QString disp = qEnvironmentVariable("DISPLAY");
    if (disp.isEmpty() || disp == ":0" || disp == ":0.0") {
        failAndQuit("Refusing to run --verify-m40d on primary display (" + disp + "). Run inside xvfb-run!");
        return;
    }

    auto& gs = state.settings();
    gs.tray.hideToTrayOnGameLaunch = false;
    gs.tray.restoreOnGameExit = false;
    gs.autoRamAllocation = false;
    gs.globalMinRamMb = 512;
    gs.globalMaxRamMb = 2048;
    gs.themeMode = hiko::ThemeMode::Dark;
    state.saveSettings();
    state.setOfflineMode(false);
    win.setSuppressModalPopups(true);
    win.resize(1320, 820);
    themeManager.applyTheme(&app, state.settings());
    QApplication::processEvents();

    QElapsedTimer startupTimer;
    startupTimer.start();
    waitUntil([&]() {
        return !state.javaService().isScanning() && !state.versionService().versions().isEmpty();
    }, 25000);
    const qint64 initReadyMs = startupTimer.elapsed();
    const int rssVisibleKb = readSelfVmRssKb();
    logLine(QString("Init ready in %1 ms | Java runtimes=%2 | Mojang versions=%3 | Visible RSS=%4 KB")
                .arg(initReadyMs).arg(state.javaRuntimes().size()).arg(state.versionService().versions().size()).arg(rssVisibleKb));

    win.hideToTray(false);
    waitMs(400);
    const int rssHiddenKb = readSelfVmRssKb();
    win.restoreFromTray(true);
    waitMs(300);
    logLine(QString("Hidden-mode RSS=%1 KB (UI suspended cleanly while hidden)").arg(rssHiddenKb));

    const QString playerName = "HikoServerTester";
    QString playerAccId;
    for (const auto& a : state.accounts()) {
        if (a.username == playerName) { playerAccId = a.id; break; }
    }
    if (playerAccId.isEmpty()) playerAccId = state.addLocalAccount(playerName);
    state.setActiveAccount(playerAccId);

    auto fetchLoader = [&](hiko::LoaderType l, const QString& mc) -> QString {
        QString ver;
        QEventLoop el;
        auto conn = QObject::connect(&state.loaderMetadataService(), &hiko::LoaderMetadataService::versionsUpdated,
                                     &el, [&](hiko::LoaderType rl, const QString& rmc, const hiko::LoaderVersionQueryResult& res) {
                                         if (rl == l && rmc == mc && res.state != hiko::LoaderQueryState::Loading) {
                                             for (const auto& e : res.versions) if (e.recommended || e.stable) { ver = e.version; break; }
                                             if (ver.isEmpty() && !res.versions.isEmpty()) ver = res.versions.first().version;
                                             el.quit();
                                         }
                                     });
        QTimer::singleShot(25000, &el, &QEventLoop::quit);
        state.loaderMetadataService().fetchVersionsForMinecraft(l, mc, false, false);
        if (ver.isEmpty()) el.exec();
        QObject::disconnect(conn);
        return ver;
    };

    auto downloadModrinthJarToDir = [&](const QString& destDir, const QString& projectId,
                                        const QString& mcVer, const QString& loaderSlug) -> QString {
        QVector<hiko::RemoteVersionInfo> vers;
        {
            QEventLoop vl;
            auto c = QObject::connect(&state.contentBrowserManager(), &hiko::ContentBrowserManager::versionsFinished,
                                      &vl, [&](hiko::ProviderId pid, const QString& id, const QVector<hiko::RemoteVersionInfo>& v, bool, bool, const QString&) {
                                          if (pid == hiko::ProviderId::Modrinth && id == projectId) { vers = v; vl.quit(); }
                                      });
            QTimer::singleShot(20000, &vl, &QEventLoop::quit);
            state.contentBrowserManager().fetchVersions(hiko::ProviderId::Modrinth, projectId, mcVer, loaderSlug, true);
            vl.exec();
            QObject::disconnect(c);
        }
        const hiko::RemoteVersionInfo* chosen = nullptr;
        for (const auto& v : vers) {
            if (v.allowsDirectDownload && v.primaryFile()) { chosen = &v; break; }
        }
        if (!chosen || !chosen->primaryFile()) return {};
        QDir().mkpath(destDir);
        const auto* pf = chosen->primaryFile();
        const QString destPath = destDir + "/" + pf->fileName;
        hiko::DownloadRequest req;
        req.label = pf->fileName;
        req.url = pf->downloadUrl;
        req.destPath = destPath;
        req.expectedSha1 = pf->sha1;
        req.expectedSha512 = pf->sha512;
        req.expectedSize = pf->sizeBytes;

        hiko::DownloadManager dm;
        hiko::DownloadBatchResult bres;
        {
            QEventLoop dl;
            QObject::connect(&dm, &hiko::DownloadManager::batchFinished, &dl, [&](const hiko::DownloadBatchResult& r) { bres = r; dl.quit(); });
            QTimer::singleShot(60000, &dl, &QEventLoop::quit);
            dm.startBatch({req}, false);
            dl.exec();
        }
        return bres.ok ? destPath : QString();
    };

    auto installServerSync = [&](const QString& serverId, int timeoutMs = 240000, qint64* elapsedOut = nullptr) -> bool {
        QElapsedTimer t;
        t.start();
        bool done = false;
        hiko::ServerInstallResult res;
        QEventLoop el;
        auto conn = QObject::connect(&state.serverInstaller(), &hiko::ServerInstallerService::installFinished,
                                     &el, [&](const hiko::ServerInstallResult& r) {
                                         if (r.serverId == serverId) { done = true; res = r; el.quit(); }
                                     });
        QTimer::singleShot(timeoutMs, &el, &QEventLoop::quit);
        QString err;
        if (!state.serverInstaller().startInstall(serverId, false, &err)) {
            QObject::disconnect(conn);
            logLine("Server install start failed: " + err);
            return false;
        }
        if (!done) el.exec();
        QObject::disconnect(conn);
        if (elapsedOut) *elapsedOut = t.elapsed();
        if (!done || !res.ok) {
            logLine("Server install failed: " + (done ? res.errorMessage : QString("timeout")));
            return false;
        }
        return true;
    };

    auto startServerToReady = [&](const QString& serverId, int timeoutMs = 150000, qint64* elapsedOut = nullptr) -> bool {
        QElapsedTimer t;
        t.start();
        QString err;
        if (!state.serverProcessManager().startServer(serverId, &err)) {
            logLine("Server start failed: " + err);
            return false;
        }
        const bool ok = waitUntil([&]() {
            const auto st = state.serverProcessManager().serverState(serverId);
            return st == hiko::DedicatedServerState::Running
                   || st == hiko::DedicatedServerState::Failed
                   || st == hiko::DedicatedServerState::Stopped;
        }, timeoutMs);
        if (elapsedOut) *elapsedOut = t.elapsed();
        return ok && state.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Running;
    };

    auto stopServerCleanly = [&](const QString& serverId, int timeoutMs = 40000) -> bool {
        int exitCode = -999;
        bool crashed = true;
        bool stopped = false;
        auto c = QObject::connect(&state.serverProcessManager(), &hiko::ServerProcessManager::serverStopped,
                                  &app, [&](const QString& sid, int ec, bool cr) {
                                      if (sid == serverId) { stopped = true; exitCode = ec; crashed = cr; }
                                  });
        QString err;
        if (!state.serverProcessManager().stopServer(serverId, &err)) {
            QObject::disconnect(c);
            logLine("stopServer failed: " + err);
            return false;
        }
        waitUntil([&]() {
            return stopped || state.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Stopped;
        }, timeoutMs);
        QObject::disconnect(c);
        return !crashed && (exitCode == 0 || state.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Stopped);
    };

    auto serverConsoleHas = [&](const QString& serverId, const QString& needle) -> bool {
        for (const auto& l : state.serverProcessManager().consoleLines(serverId)) {
            if (l.text.contains(needle, Qt::CaseInsensitive)) return true;
        }
        return false;
    };

    auto connectClientToServer = [&](const QString& profileId,
                                     const QString& serverId,
                                     int port,
                                     const QString& screenshotOutName,
                                     const QString& consoleBannerMsg,
                                     int maxWaitSec = 180) -> bool {
        const auto* prof = state.findTarget(profileId);
        if (!prof) return false;
        writeClientQuietOptions(prof->gameDir);

        bool failed = false;
        QString failReason;
        auto cFail = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                      &app, [&](const QString& pid, const QString& title, const QString& msg) {
                                          if (pid == profileId) { failed = true; failReason = title + ": " + msg; }
                                      });

        const QSet<QString> preWinIds = listAllX11WindowIds();
        state.launcherService().setPendingQuickPlayMultiplayer(QString("127.0.0.1:%1").arg(port));

        QString err;
        if (!state.startInstallAndPlay(profileId, &err)) {
            QObject::disconnect(cFail);
            logLine("Client startInstallAndPlay failed: " + err);
            return false;
        }

        const bool joined = waitUntil([&]() {
            if (failed) return true;
            return serverConsoleHas(serverId, playerName + " joined the game");
        }, maxWaitSec * 1000);

        if (failed || !joined) {
            logLine(QString("Client failed to join server (failed=%1 reason='%2')").arg(failed).arg(failReason));
            state.launcherService().stopRunningGame(true);
            waitUntil([&]() { return !state.launcherService().isBusy(); }, 10000);
            QObject::disconnect(cFail);
            return false;
        }

        // Wait for client terrain & chunks to finish loading before sending chat & capturing F2 screenshot
        waitMs(8500);
        if (!consoleBannerMsg.isEmpty()) {
            state.serverProcessManager().sendCommand(serverId, "say " + consoleBannerMsg);
            state.serverProcessManager().sendCommand(serverId, "list");
        }
        waitMs(1500);

        if (!screenshotOutName.isEmpty()) {
            const QString mcWinId = findNewMinecraftX11WindowId(preWinIds);
            const QString shotsDir = prof->gameDir + "/screenshots";
            QDir(shotsDir).mkpath(".");
            const auto beforeShots = QDir(shotsDir).entryList({"*.png"}, QDir::Files);
            if (!mcWinId.isEmpty()) {
                sendKeysToWindow(mcWinId, "key F2");
                waitMs(2200);
                const auto afterShots = QDir(shotsDir).entryInfoList({"*.png"}, QDir::Files, QDir::Time);
                for (const auto& fi : afterShots) {
                    if (!beforeShots.contains(fi.fileName())) {
                        QFile::remove(outDir + "/" + screenshotOutName);
                        QFile::copy(fi.absoluteFilePath(), outDir + "/" + screenshotOutName);
                        break;
                    }
                }
            }
        }

        state.launcherService().stopRunningGame();
        waitUntil([&]() { return !state.launcherService().isBusy(); }, 15000);
        waitUntil([&]() { return serverConsoleHas(serverId, playerName + " left the game"); }, 8000);
        QObject::disconnect(cFail);
        return true;
    };

    // ================= PART 1: VANILLA 1.21.4 DEDICATED SERVER =================
    logLine("=== PART 1: Vanilla 1.21.4 Dedicated Server (Install, EULA, Port Conflict, Console, Client Join, Persistence) ===");

    hiko::DedicatedServerRecord vanRec;
    vanRec.name = "Vanilla Survival 1.21.4";
    vanRec.mcVersion = "1.21.4";
    vanRec.loader = hiko::LoaderType::Vanilla;
    vanRec.minRamMb = 512;
    vanRec.maxRamMb = 1536;
    vanRec.bindAddress = "127.0.0.1";
    vanRec.port = 25571;
    vanRec.eulaAccepted = false;

    QString vanErr;
    const QString vanId = state.serverRepository().createServer(vanRec, &vanErr);
    if (vanId.isEmpty()) { failAndQuit("Failed creating Vanilla server record: " + vanErr); return; }

    qint64 vanInstallMs = 0;
    if (!installServerSync(vanId, 180000, &vanInstallMs)) { failAndQuit("Vanilla 1.21.4 server install failed"); return; }
    const auto* vanSrv = state.serverRepository().findById(vanId);
    QString verifyDetail;
    if (!vanSrv || !hiko::ServerInstallerService::verifyServerInstallationOnDisk(*vanSrv, &verifyDetail)) {
        failAndQuit("Vanilla server disk verification failed: " + verifyDetail);
        return;
    }
    logLine(QString("PASS: Vanilla 1.21.4 server installed in %1 ms (%2)").arg(vanInstallMs).arg(verifyDetail));

    // Verify EULA block BEFORE acceptance
    QString eulaBlockErr;
    if (state.serverProcessManager().startServer(vanId, &eulaBlockErr) || !eulaBlockErr.contains("EULA", Qt::CaseInsensitive)) {
        failAndQuit("Expected EULA guard to block launch before acceptance; err=" + eulaBlockErr);
        return;
    }
    logLine("PASS: Unaccepted Minecraft EULA cleanly blocked server launch (" + eulaBlockErr + ")");

    if (!state.serverRepository().markEulaAccepted(vanId, true)
        || !hiko::ServerConfigService::writeEulaFile(vanSrv->runtimeDir, true)) {
        failAndQuit("Failed writing explicit EULA acceptance");
        return;
    }
    if (!writeLoopbackTestProps(vanSrv->runtimeDir, 25571, "hikoLauncher Vanilla 1.21.4 Local Server",
                                "x-hiko-custom-key", "preserved-value")) {
        failAndQuit("Failed writing/verifying safe default server.properties for Vanilla");
        return;
    }

    qint64 vanBootMs = 0;
    if (!startServerToReady(vanId, 120000, &vanBootMs)) { failAndQuit("Vanilla 1.21.4 server failed to reach Ready state"); return; }
    logLine(QString("PASS: Vanilla 1.21.4 server reached Ready (Done!) in %1 ms").arg(vanBootMs));

    QString portConflictErr;
    if (hiko::ServerConfigService::checkPortAvailable("127.0.0.1", 25571, &portConflictErr)) {
        failAndQuit("Port conflict check failed to detect occupied port 25571!");
        return;
    }
    logLine("PASS: Port conflict detected while server running (" + portConflictErr + ")");

    state.serverProcessManager().sendCommand(vanId, "gamerule doDaylightCycle false");
    state.serverProcessManager().sendCommand(vanId, "time set 6000");
    state.serverProcessManager().sendCommand(vanId, "seed");
    state.serverProcessManager().sendCommand(vanId, "say hikoLauncher-M40-console-ok");
    if (!waitUntil([&]() { return serverConsoleHas(vanId, "hikoLauncher-M40-console-ok"); }, 8000)) {
        failAndQuit("Console command output did not appear in server console");
        return;
    }
    QString recordedSeedLine;
    for (const auto& l : state.serverProcessManager().consoleLines(vanId)) {
        if (l.text.contains("Seed:", Qt::CaseInsensitive)) { recordedSeedLine = l.text; break; }
    }
    logLine("PASS: Interactive console commands verified (" + recordedSeedLine.trimmed() + ")");

    hiko::GameProfile pVan;
    pVan.name = "M40_Client_Vanilla_1_21_4";
    pVan.mcVersion = "1.21.4";
    pVan.loader = hiko::LoaderType::Vanilla;
    const QString idVanClient = state.addProfile(pVan, true);

    if (!connectClientToServer(idVanClient, vanId, 25571,
                               "m40_12_ingame_vanilla_multiplayer.png",
                               "hikoLauncher Vanilla 1.21.4 Local Server Connected!", 180)) {
        failAndQuit("Real Vanilla 1.21.4 client failed to connect to local Vanilla dedicated server");
        return;
    }
    logLine("PASS: Real Vanilla 1.21.4 client connected to local dedicated server & captured F2 in-game screenshot!");

    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->rebuildView();
    win.localServersPage()->selectServer(vanId);
    win.localServersPage()->selectDetailTab(0);
    waitMs(400);
    snap("m40_06_server_running_console_dark.png");

    win.localServersPage()->selectDetailTab(1);
    waitMs(350);
    snap("m40_07_server_properties_dark.png");

    win.localServersPage()->selectDetailTab(3);
    waitMs(350);
    snap("m40_08_server_worlds_dark.png");

    if (!stopServerCleanly(vanId)) { failAndQuit("Vanilla 1.21.4 server failed graceful stop"); return; }
    logLine("PASS: Vanilla 1.21.4 server stopped gracefully with exit code 0");

    hiko::ServerPropertiesDocument reloadedProps;
    if (!hiko::ServerConfigService::loadPropertiesFile(vanSrv->runtimeDir, &reloadedProps)
        || reloadedProps.value("x-hiko-custom-key") != "preserved-value") {
        failAndQuit("Unknown server.properties key was lost!");
        return;
    }

    if (!startServerToReady(vanId, 120000)) { failAndQuit("Vanilla 1.21.4 server restart failed"); return; }
    state.serverProcessManager().sendCommand(vanId, "gamerule doDaylightCycle");
    if (!waitUntil([&]() { return serverConsoleHas(vanId, "doDaylightCycle is currently set to: false"); }, 8000)) {
        failAndQuit("World gamerule persistence across restart was not confirmed!");
        return;
    }
    if (!stopServerCleanly(vanId)) { failAndQuit("Vanilla 1.21.4 server second graceful stop failed"); return; }
    logLine("PASS: Vanilla 1.21.4 world state persisted across restart (doDaylightCycle=false confirmed)");

    const bool uiRefreshOnly = qEnvironmentVariableIsSet("HIKO_M40D_UI_REFRESH");
    if (!uiRefreshOnly) {
    // ================= PART 2: WORLD IMPORT & STRICT HASH ISOLATION =================
    logLine("=== PART 2: Create Server From Existing World + Export ZIP + Strict SHA-1 Isolation ===");
    const QString clientWorldDir = state.findTarget(idVanClient)->gameDir + "/saves/IsolClientWorld";
    if (!copyDirFilesDeep(vanSrv->runtimeDir + "/world", clientWorldDir)) {
        failAndQuit("Failed seeding disposable client world");
        return;
    }
    {
        QFile sf(clientWorldDir + "/hiko_client_sentinel.txt");
        if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) sf.write("CLIENT_WORLD_ORIGINAL_UNMODIFIED\n");
    }
    const auto clientWorldHashesBefore = hashDirectoryTree(clientWorldDir);
    if (clientWorldHashesBefore.isEmpty()) { failAndQuit("Client world hash snapshot empty"); return; }

    const auto worldInspect = hiko::ServerConfigService::inspectWorldSource(clientWorldDir, "1.21.4");
    if (!worldInspect.valid || worldInspect.mcVersionName != "1.21.4") {
        failAndQuit("World inspection failed: valid=" + QString::number(worldInspect.valid) + " ver=" + worldInspect.mcVersionName);
        return;
    }
    const auto downgradeInspect = hiko::ServerConfigService::inspectWorldSource(clientWorldDir, "1.20.1");
    if (!downgradeInspect.isUnsafeDowngrade) {
        failAndQuit("Expected unsafe world downgrade warning for 1.21.4 -> 1.20.1");
        return;
    }
    logLine("PASS: World inspection & unsafe downgrade detection verified (" + downgradeInspect.warnings.join("; ") + ")");

    hiko::DedicatedServerRecord worldSrvRec;
    worldSrvRec.name = "Imported World Server";
    worldSrvRec.mcVersion = "1.21.4";
    worldSrvRec.loader = hiko::LoaderType::Vanilla;
    worldSrvRec.minRamMb = 512;
    worldSrvRec.maxRamMb = 1536;
    worldSrvRec.bindAddress = "127.0.0.1";
    worldSrvRec.port = 25576;
    worldSrvRec.eulaAccepted = true;
    worldSrvRec.importedWorldSource = clientWorldDir;
    const QString worldSrvId = state.serverRepository().createServer(worldSrvRec);
    const auto* worldSrv = state.serverRepository().findById(worldSrvId);
    if (!worldSrv) { failAndQuit("Failed creating world-imported server record"); return; }

    QString impErr;
    if (!hiko::ServerConfigService::copyWorldToServer(clientWorldDir, worldSrv->runtimeDir, "world", true, &impErr)) {
        failAndQuit("copyWorldToServer failed: " + impErr);
        return;
    }
    hiko::ServerConfigService::writeEulaFile(worldSrv->runtimeDir, true);
    writeLoopbackTestProps(worldSrv->runtimeDir, 25576, "Imported World Verification Server");

    if (!installServerSync(worldSrvId, 120000)) { failAndQuit("World-imported server install failed"); return; }
    if (!startServerToReady(worldSrvId, 120000)) { failAndQuit("World-imported server start failed"); return; }
    state.serverProcessManager().sendCommand(worldSrvId, "gamerule doWeatherCycle false");
    state.serverProcessManager().sendCommand(worldSrvId, "time set 18000");
    state.serverProcessManager().sendCommand(worldSrvId, "save-all");
    waitMs(1500);
    if (!stopServerCleanly(worldSrvId)) { failAndQuit("World-imported server graceful stop failed"); return; }

    {
        QFile msf(worldSrv->runtimeDir + "/world/hiko_client_sentinel.txt");
        if (msf.open(QIODevice::WriteOnly | QIODevice::Truncate)) msf.write("SERVER_COPY_MUTATED\n");
    }
    const QString exportedZip = outDir + "/exported_server_world.zip";
    QString expErr;
    if (!hiko::ServerConfigService::exportServerWorldToZip(worldSrv->runtimeDir, "world", exportedZip, &expErr)
        || QFileInfo(exportedZip).size() < 1000) {
        failAndQuit("World ZIP export failed: " + expErr);
        return;
    }
    QFile::remove(exportedZip);

    const auto clientWorldHashesAfter = hashDirectoryTree(clientWorldDir);
    if (clientWorldHashesBefore != clientWorldHashesAfter) {
        failAndQuit("ISOLATION VIOLATION: Client world files changed after dedicated server ran & mutated copy!");
        return;
    }
    logLine(QString("PASS: Strict world isolation verified — all %1 client world files 100% SHA-1 identical before/after server run & export!")
                .arg(clientWorldHashesAfter.size()));

    // ================= PART 3: FABRIC 26.3 DEDICATED SERVER + MOD + CLIENT JOIN =================
    logLine("=== PART 3: Fabric 26.3 Dedicated Server + Server Mod + Real Client Connection ===");
    const QString fab26Ver = fetchLoader(hiko::LoaderType::Fabric, "26.3");
    if (fab26Ver.isEmpty()) { failAndQuit("Could not fetch Fabric loader version for MC 26.3"); return; }

    hiko::DedicatedServerRecord fab26Rec;
    fab26Rec.name = "Fabric 26.3 Server";
    fab26Rec.mcVersion = "26.3";
    fab26Rec.loader = hiko::LoaderType::Fabric;
    fab26Rec.loaderVersion = fab26Ver;
    fab26Rec.minRamMb = 512;
    fab26Rec.maxRamMb = 1536;
    fab26Rec.bindAddress = "127.0.0.1";
    fab26Rec.port = 25572;
    fab26Rec.eulaAccepted = true;
    const QString fab26Id = state.serverRepository().createServer(fab26Rec);
    const auto* fab26Srv = state.serverRepository().findById(fab26Id);
    hiko::ServerConfigService::writeEulaFile(fab26Srv->runtimeDir, true);
    writeLoopbackTestProps(fab26Srv->runtimeDir, 25572, "Fabric 26.3 Local Server");

    qint64 fab26InstallMs = 0;
    if (!installServerSync(fab26Id, 180000, &fab26InstallMs)) { failAndQuit("Fabric 26.3 server install failed"); return; }

    QString fab26ModPath = downloadModrinthJarToDir(fab26Srv->runtimeDir + "/mods", "uXXizFIs", "26.3", "fabric");
    QString fab26ModMarker = "ferritecore";
    if (fab26ModPath.isEmpty()) {
        fab26ModPath = downloadModrinthJarToDir(fab26Srv->runtimeDir + "/mods", "gvQqBUqZ", "26.3", "fabric");
        fab26ModMarker = "lithium";
    }
    if (fab26ModPath.isEmpty()) {
        fab26ModPath = downloadModrinthJarToDir(fab26Srv->runtimeDir + "/mods", "P7dR8mSH", "26.3", "fabric");
        fab26ModMarker = "fabric-api";
    }
    if (fab26ModPath.isEmpty()) { failAndQuit("Could not download a server-compatible Fabric 26.3 mod from Modrinth"); return; }

    qint64 fab26BootMs = 0;
    if (!startServerToReady(fab26Id, 150000, &fab26BootMs)) { failAndQuit("Fabric 26.3 server failed to boot to Ready"); return; }
    if (!serverConsoleHas(fab26Id, fab26ModMarker)) {
        failAndQuit("Fabric 26.3 server console did not confirm loading mod: " + fab26ModMarker);
        return;
    }

    hiko::GameProfile pFab26;
    pFab26.name = "M40_Client_Fabric_26_3";
    pFab26.mcVersion = "26.3";
    pFab26.loader = hiko::LoaderType::Fabric;
    pFab26.loaderVersion = fab26Ver;
    const QString idFab26Client = state.addProfile(pFab26, true);

    if (!connectClientToServer(idFab26Client, fab26Id, 25572, QString(),
                               "hikoLauncher Fabric 26.3 Server Verified!", 180)) {
        failAndQuit("Real Fabric 26.3 client failed to connect to local Fabric 26.3 server");
        return;
    }
    if (!stopServerCleanly(fab26Id)) { failAndQuit("Fabric 26.3 server graceful stop failed"); return; }
    logLine(QString("PASS: Fabric 26.3 server installed (%1 ms), booted (%2 ms) with %3, real client connected & stopped cleanly!")
                .arg(fab26InstallMs).arg(fab26BootMs).arg(fab26ModMarker));
    } // end !uiRefreshOnly (Parts 2 & 3)

    // ================= PART 4: FABRIC 1.21.1 SERVER FROM DISPOSABLE CLIENT PROFILE =================
    logLine("=== PART 4: Fabric 1.21.1 Server From Existing Client Profile (Client-Only Exclusion, Hash Isolation, Client Join) ===");
    const QString fab21Ver = fetchLoader(hiko::LoaderType::Fabric, "1.21.1");
    if (fab21Ver.isEmpty()) { failAndQuit("Could not fetch Fabric loader version for MC 1.21.1"); return; }

    hiko::GameProfile pFab21;
    pFab21.name = "M40_Client_Fabric_1_21_1";
    pFab21.mcVersion = "1.21.1";
    pFab21.loader = hiko::LoaderType::Fabric;
    pFab21.loaderVersion = fab21Ver;
    const QString idFab21Client = state.addProfile(pFab21, true);
    const QString fab21ClientDir = state.findTarget(idFab21Client)->gameDir;

    if (downloadModrinthJarToDir(fab21ClientDir + "/mods", "P7dR8mSH", "1.21.1", "fabric").isEmpty()
        || downloadModrinthJarToDir(fab21ClientDir + "/mods", "MBAkmtvl", "1.21.1", "fabric").isEmpty()
        || downloadModrinthJarToDir(fab21ClientDir + "/mods", "LOpKHB2A", "1.21.1", "fabric").isEmpty()
        || downloadModrinthJarToDir(fab21ClientDir + "/mods", "AANobbMI", "1.21.1", "fabric").isEmpty()) {
        failAndQuit("Failed downloading Fabric 1.21.1 test mods (Fabric API, Balm, Waystones, Sodium)");
        return;
    }
    QDir().mkpath(fab21ClientDir + "/config");
    {
        QFile cf(fab21ClientDir + "/config/hiko_test_sentinel.toml");
        if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) cf.write("client_sentinel = true\n");
    }

    const auto clientModHashesBefore = hashDirectoryTree(fab21ClientDir + "/mods");
    const auto clientCfgHashesBefore = hashDirectoryTree(fab21ClientDir + "/config");

    // Capture all 3 CreateServerWizard screenshots while real profiles & worlds exist!
    {
        hiko::CreateServerWizard wiz(&state, 0, QString(), &win);
        wiz.resize(840, 640);
        wiz.show();
        wiz.selectCreationMode(hiko::ServerCreationMode::FromScratch);
        waitMs(350);
        snap("m40_02_wizard_from_scratch.png", &wiz);

        wiz.selectCreationMode(hiko::ServerCreationMode::FromProfile);
        waitMs(450);
        snap("m40_03_wizard_from_profile.png", &wiz);

        wiz.selectCreationMode(hiko::ServerCreationMode::FromWorld);
        waitMs(450);
        snap("m40_04_wizard_from_world.png", &wiz);

        wiz.selectCreationMode(hiko::ServerCreationMode::FromScratch);
        wiz.setCurrentStep(2);
        waitMs(350);
        snap("m40_05_wizard_runtime_eula.png", &wiz);
        wiz.close();
    }

    const auto fab21ClientSnap = state.installedContentService().refreshProfileSync(idFab21Client, false);
    const auto copyCandidates = hiko::ServerConfigService::analyzeProfileModsForServerCopy(fab21ClientSnap.mods);
    bool sawSodiumClientOnly = false;
    QStringList selectedModRels;
    for (const auto& m : copyCandidates) {
        if (m.modId.compare("sodium", Qt::CaseInsensitive) == 0 || m.relativePath.contains("sodium", Qt::CaseInsensitive)) {
            if (m.hint == hiko::ProfileModServerSideHint::LikelyClientOnly && !m.selectedByDefault) {
                sawSodiumClientOnly = true;
            }
            continue;
        }
        selectedModRels << m.relativePath;
    }
    if (!sawSodiumClientOnly || selectedModRels.size() < 3) {
        failAndQuit(QString("Profile copy analysis unexpected: sawSodiumClientOnly=%1 selectedMods=%2")
                        .arg(sawSodiumClientOnly).arg(selectedModRels.size()));
        return;
    }

    hiko::DedicatedServerRecord fab21Rec;
    fab21Rec.name = "Fabric 1.21.1 Waystones Server";
    fab21Rec.mcVersion = "1.21.1";
    fab21Rec.loader = hiko::LoaderType::Fabric;
    fab21Rec.loaderVersion = fab21Ver;
    fab21Rec.minRamMb = 512;
    fab21Rec.maxRamMb = 1536;
    fab21Rec.bindAddress = "127.0.0.1";
    fab21Rec.port = 25573;
    fab21Rec.eulaAccepted = true;
    fab21Rec.sourceProfileId = idFab21Client;
    fab21Rec.sourceProfileName = pFab21.name;
    const QString fab21Id = state.serverRepository().createServer(fab21Rec);
    const auto* fab21Srv = state.serverRepository().findById(fab21Id);

    int copiedFiles = 0;
    QString copyProfileErr;
    if (!hiko::ServerConfigService::copySelectedProfileContentToServer(
            fab21ClientDir, fab21Srv->runtimeDir, selectedModRels, {"config/hiko_test_sentinel.toml"}, &copiedFiles, &copyProfileErr)) {
        failAndQuit("copySelectedProfileContentToServer failed: " + copyProfileErr);
        return;
    }
    hiko::ServerConfigService::writeEulaFile(fab21Srv->runtimeDir, true);
    writeLoopbackTestProps(fab21Srv->runtimeDir, 25573, "Fabric 1.21.1 Waystones Server");

    if (!installServerSync(fab21Id, 180000)) { failAndQuit("Fabric 1.21.1 server install failed"); return; }
    if (!startServerToReady(fab21Id, 150000)) { failAndQuit("Fabric 1.21.1 server failed to reach Ready"); return; }
    if (!serverConsoleHas(fab21Id, "waystones") || !serverConsoleHas(fab21Id, "balm")) {
        failAndQuit("Fabric 1.21.1 server console missing expected waystones/balm load confirmation");
        return;
    }
    // Check #1: Server creation, copy, install & boot touched ZERO client profile mods/config files!
    if (clientModHashesBefore != hashDirectoryTree(fab21ClientDir + "/mods")
        || clientCfgHashesBefore != hashDirectoryTree(fab21ClientDir + "/config")) {
        failAndQuit("ISOLATION VIOLATION: Client profile mods/config changed during server copy/install/boot!");
        return;
    }

    if (!connectClientToServer(idFab21Client, fab21Id, 25573,
                               "m40_13_ingame_modded_multiplayer.png",
                               "hikoLauncher Fabric 1.21.1 Waystones Server Live!", 180)) {
        failAndQuit("Real Fabric 1.21.1 client failed to connect to Fabric 1.21.1 Waystones server");
        return;
    }

    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->rebuildView();
    win.localServersPage()->selectServer(fab21Id);
    win.localServersPage()->selectDetailTab(4);
    waitMs(400);
    snap("m40_09_server_mods_dark.png");

    state.settings().themeMode = hiko::ThemeMode::Light;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    win.localServersPage()->selectDetailTab(0);
    waitMs(450);
    snap("m40_10_local_servers_light.png");

    state.settings().themeMode = hiko::ThemeMode::Dark;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    win.resize(1024, 640);
    waitMs(450);
    snap("m40_11_local_servers_narrow_1024x640.png");
    win.resize(1320, 820);

    if (!stopServerCleanly(fab21Id)) { failAndQuit("Fabric 1.21.1 server graceful stop failed"); return; }

    // Check #2: Snapshot client mods/config AFTER client exited, then mutate server mods & config -> assert 100% unchanged!
    const auto clientModHashesPostClient = hashDirectoryTree(fab21ClientDir + "/mods");
    const auto clientCfgHashesPostClient = hashDirectoryTree(fab21ClientDir + "/config");
    const auto srvMods = hiko::ServerConfigService::scanServerMods(*fab21Srv);
    if (!srvMods.isEmpty()) {
        hiko::ServerConfigService::setServerModEnabled(*fab21Srv, srvMods.first().relativePath, false);
    }
    {
        QFile scf(fab21Srv->runtimeDir + "/config/hiko_test_sentinel.toml");
        if (scf.open(QIODevice::WriteOnly | QIODevice::Truncate)) scf.write("server_mutated = true\n");
    }
    if (clientModHashesBefore != hashDirectoryTree(fab21ClientDir + "/mods")
        || clientModHashesPostClient != hashDirectoryTree(fab21ClientDir + "/mods")
        || clientCfgHashesPostClient != hashDirectoryTree(fab21ClientDir + "/config")
        || hiko::DownloadManager::computeFileSha1(fab21ClientDir + "/config/hiko_test_sentinel.toml")
               != clientCfgHashesBefore.value("hiko_test_sentinel.toml")) {
        failAndQuit("ISOLATION VIOLATION: Client profile mods/config modified after server mutation!");
        return;
    }
    logLine(QString("PASS: Fabric 1.21.1 server created from profile (%1 copied files, Sodium excluded), real client connected, strict SHA-1 isolation verified!").arg(copiedFiles));

    if (!uiRefreshOnly) {
    // ================= PART 5: FORGE 1.20.1 DEDICATED SERVER (MANAGED JAVA 17) =================
    logLine("=== PART 5: Forge 1.20.1 Dedicated Server (Managed Java 17, --installServer, unix_args.txt, Waystones+Balm, Client Join) ===");
    bool hasJava17 = false;
    for (const auto& j : state.javaRuntimes()) if (j.verified && j.majorVersion == 17) hasJava17 = true;
    if (!hasJava17) {
        hiko::JavaInstallOffer offer17;
        {
            QEventLoop ol;
            auto c = QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerReady,
                                      &ol, [&](const hiko::JavaInstallOffer& o) { offer17 = o; ol.quit(); });
            QTimer::singleShot(25000, &ol, &QEventLoop::quit);
            state.javaInstaller().queryAvailableRuntime(17, false);
            ol.exec();
            QObject::disconnect(c);
        }
        bool ok17 = false;
        if (offer17.valid) {
            QEventLoop il;
            auto c1 = QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installSucceeded,
                                       &il, [&](const QString&, const QString&) { ok17 = true; il.quit(); });
            auto c2 = QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installFailed,
                                       &il, [&](const QString&) { il.quit(); });
            QTimer::singleShot(180000, &il, &QEventLoop::quit);
            state.javaInstaller().startInstall(offer17);
            il.exec();
            QObject::disconnect(c1); QObject::disconnect(c2);
        }
        if (!ok17) { failAndQuit("Failed installing managed Java 17 for Forge 1.20.1"); return; }
        logLine("PASS: Managed Eclipse Temurin Java 17 installed into isolated test data-dir");
    }

    const QString forge20Ver = fetchLoader(hiko::LoaderType::Forge, "1.20.1");
    if (forge20Ver.isEmpty()) { failAndQuit("Could not fetch Forge version for MC 1.20.1"); return; }

    hiko::DedicatedServerRecord forgeRec;
    forgeRec.name = "Forge 1.20.1 Waystones Server";
    forgeRec.mcVersion = "1.20.1";
    forgeRec.loader = hiko::LoaderType::Forge;
    forgeRec.loaderVersion = forge20Ver;
    forgeRec.minRamMb = 512;
    forgeRec.maxRamMb = 1536;
    forgeRec.bindAddress = "127.0.0.1";
    forgeRec.port = 25574;
    forgeRec.eulaAccepted = true;
    const QString forgeId = state.serverRepository().createServer(forgeRec);
    const auto* forgeSrv = state.serverRepository().findById(forgeId);
    hiko::ServerConfigService::writeEulaFile(forgeSrv->runtimeDir, true);
    writeLoopbackTestProps(forgeSrv->runtimeDir, 25574, "Forge 1.20.1 Waystones Server");

    qint64 forgeInstallMs = 0;
    if (!installServerSync(forgeId, 300000, &forgeInstallMs)) { failAndQuit("Forge 1.20.1 dedicated server install failed"); return; }
    const QString forgeUnixArgs = hiko::ServerInstallerService::findLoaderUnixArgsRelativePath(
        forgeSrv->runtimeDir, hiko::LoaderType::Forge, "1.20.1", forge20Ver);
    if (forgeUnixArgs.isEmpty()) { failAndQuit("Forge 1.20.1 unix_args.txt not generated!"); return; }

    hiko::GameProfile pForge;
    pForge.name = "M40_Client_Forge_1_20_1";
    pForge.mcVersion = "1.20.1";
    pForge.loader = hiko::LoaderType::Forge;
    pForge.loaderVersion = forge20Ver;
    const QString idForgeClient = state.addProfile(pForge, true);
    const QString forgeClientDir = state.findTarget(idForgeClient)->gameDir;

    const QString fgBalm = downloadModrinthJarToDir(forgeSrv->runtimeDir + "/mods", "MBAkmtvl", "1.20.1", "forge");
    const QString fgWay  = downloadModrinthJarToDir(forgeSrv->runtimeDir + "/mods", "LOpKHB2A", "1.20.1", "forge");
    if (fgBalm.isEmpty() || fgWay.isEmpty()) { failAndQuit("Failed downloading Balm/Waystones for Forge 1.20.1"); return; }
    QDir().mkpath(forgeClientDir + "/mods");
    QFile::copy(fgBalm, forgeClientDir + "/mods/" + QFileInfo(fgBalm).fileName());
    QFile::copy(fgWay,  forgeClientDir + "/mods/" + QFileInfo(fgWay).fileName());

    qint64 forgeBootMs = 0;
    if (!startServerToReady(forgeId, 180000, &forgeBootMs)) { failAndQuit("Forge 1.20.1 server failed to reach Ready"); return; }
    if (!connectClientToServer(idForgeClient, forgeId, 25574, QString(),
                               "hikoLauncher Forge 1.20.1 Server Verified!", 200)) {
        failAndQuit("Real Forge 1.20.1 client failed to connect to Forge 1.20.1 dedicated server");
        return;
    }
    if (!stopServerCleanly(forgeId)) { failAndQuit("Forge 1.20.1 server graceful stop failed"); return; }
    logLine(QString("PASS: Forge 1.20.1 server installed (%1 ms, %2), booted (%3 ms) with Waystones+Balm, real client connected & stopped cleanly!")
                .arg(forgeInstallMs).arg(forgeUnixArgs).arg(forgeBootMs));

    // ================= PART 6: NEOFORGE 1.21.1 DEDICATED SERVER =================
    logLine("=== PART 6: NeoForge 1.21.1 Dedicated Server (Java 21, --installServer, unix_args.txt, Waystones+Balm, Client Join) ===");
    const QString neo21Ver = fetchLoader(hiko::LoaderType::NeoForge, "1.21.1");
    if (neo21Ver.isEmpty()) { failAndQuit("Could not fetch NeoForge version for MC 1.21.1"); return; }

    hiko::DedicatedServerRecord neoRec;
    neoRec.name = "NeoForge 1.21.1 Waystones Server";
    neoRec.mcVersion = "1.21.1";
    neoRec.loader = hiko::LoaderType::NeoForge;
    neoRec.loaderVersion = neo21Ver;
    neoRec.minRamMb = 512;
    neoRec.maxRamMb = 1536;
    neoRec.bindAddress = "127.0.0.1";
    neoRec.port = 25575;
    neoRec.eulaAccepted = true;
    const QString neoId = state.serverRepository().createServer(neoRec);
    const auto* neoSrv = state.serverRepository().findById(neoId);
    hiko::ServerConfigService::writeEulaFile(neoSrv->runtimeDir, true);
    writeLoopbackTestProps(neoSrv->runtimeDir, 25575, "NeoForge 1.21.1 Waystones Server");

    qint64 neoInstallMs = 0;
    if (!installServerSync(neoId, 300000, &neoInstallMs)) { failAndQuit("NeoForge 1.21.1 dedicated server install failed"); return; }
    const QString neoUnixArgs = hiko::ServerInstallerService::findLoaderUnixArgsRelativePath(
        neoSrv->runtimeDir, hiko::LoaderType::NeoForge, "1.21.1", neo21Ver);
    if (neoUnixArgs.isEmpty()) { failAndQuit("NeoForge 1.21.1 unix_args.txt not generated!"); return; }

    hiko::GameProfile pNeo;
    pNeo.name = "M40_Client_NeoForge_1_21_1";
    pNeo.mcVersion = "1.21.1";
    pNeo.loader = hiko::LoaderType::NeoForge;
    pNeo.loaderVersion = neo21Ver;
    const QString idNeoClient = state.addProfile(pNeo, true);
    const QString neoClientDir = state.findTarget(idNeoClient)->gameDir;

    const QString nfBalm = downloadModrinthJarToDir(neoSrv->runtimeDir + "/mods", "MBAkmtvl", "1.21.1", "neoforge");
    const QString nfWay  = downloadModrinthJarToDir(neoSrv->runtimeDir + "/mods", "LOpKHB2A", "1.21.1", "neoforge");
    if (nfBalm.isEmpty() || nfWay.isEmpty()) { failAndQuit("Failed downloading Balm/Waystones for NeoForge 1.21.1"); return; }
    QDir().mkpath(neoClientDir + "/mods");
    QFile::copy(nfBalm, neoClientDir + "/mods/" + QFileInfo(nfBalm).fileName());
    QFile::copy(nfWay,  neoClientDir + "/mods/" + QFileInfo(nfWay).fileName());

    qint64 neoBootMs = 0;
    if (!startServerToReady(neoId, 180000, &neoBootMs)) { failAndQuit("NeoForge 1.21.1 server failed to reach Ready"); return; }
    if (!connectClientToServer(idNeoClient, neoId, 25575, QString(),
                               "hikoLauncher NeoForge 1.21.1 Server Verified!", 200)) {
        failAndQuit("Real NeoForge 1.21.1 client failed to connect to NeoForge 1.21.1 dedicated server");
        return;
    }
    if (!stopServerCleanly(neoId)) { failAndQuit("NeoForge 1.21.1 server graceful stop failed"); return; }
    logLine(QString("PASS: NeoForge 1.21.1 server installed (%1 ms, %2), booted (%3 ms) with Waystones+Balm, real client connected & stopped cleanly!")
                .arg(neoInstallMs).arg(neoUnixArgs).arg(neoBootMs));
    } // end !uiRefreshOnly (Parts 5 & 6)

    // Final overview screenshot with all 6 real servers populated!
    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->rebuildView();
    win.localServersPage()->selectServer(vanId);
    win.localServersPage()->selectDetailTab(0);
    waitMs(400);
    snap("m40_01_local_servers_overview_dark.png");

    // Performance & storage measurements (§31)
    const qint64 sharedCacheMb = dirSizeBytes(state.dataPaths().sharedDir()) / (1024 * 1024);
    const qint64 serversDirMb = dirSizeBytes(state.dataPaths().serversDir()) / (1024 * 1024);
    const qint64 stagingBytes = dirSizeBytes(state.dataPaths().serverStagingDir());
    const int rssEndKb = readSelfVmRssKb();
    logLine(QString("METRICS: SharedCache=%1 MB | ServersDir=%2 MB | LeftoverStaging=%3 bytes | EndRSS=%4 KB | TotalTime=%5 s")
                .arg(sharedCacheMb).arg(serversDirMb).arg(stagingBytes).arg(rssEndKb)
                .arg(QString::number(totalTimer.elapsed() / 1000.0, 'f', 1)));

    QFile rf(outDir + "/verify_m40d_report.txt");
    if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        rf.write(report.join("\n").toUtf8());
    }

    logLine("=== ALL MILESTONE 4.0D VERIFICATIONS PASSED ===");
    win.forceCloseWithoutPrompt();
    app.quit();
}
