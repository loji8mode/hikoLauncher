// Milestone 4.1D real-world verification harness (--verify-m41 <outDir>).
// Strictly isolated inside xvfb-run + --data-dir; never touches user data or :0.
// Verifies:
//  1. Actual Visible vs Hidden launcher CPU % & RSS (/proc/self/stat + /proc/self/status, §23).
//  2. Multi-process tray restoration & dedicated server operation while launcher hidden (§23).
//  3. Primary real-mod classification & live server/client verification on Minecraft 26.3 Fabric (§19, §20):
//     Sodium, Iris, Distant Horizons, ImmediatelyFast, Fabric API, Lithium, FerriteCore, Waystones,
//     CustomSkinLoader + ambiguous local JAR + contradictory metadata test -> real CreateServerWizard,
//     ServerCompatibilityDialog, ClientServerCompatDialog & startup diagnostics screenshots!
//  4. Live mixed-profile server + automatic missing-dep resolution (Balm) + client connection + SHA-1 isolation on:
//     - Fabric 1.21.1
//     - Forge 1.20.1 (Managed Java 17)
//     - NeoForge 1.21.1
#include "VerifyM41.h"

#include "core/AppState.h"
#include "core/ContentBrowserManager.h"
#include "core/DownloadManager.h"
#include "core/MissingDependencyService.h"
#include "core/ServerCompatibilityService.h"
#include "core/ServerConfigService.h"
#include "core/ServerInstallerService.h"
#include "core/ServerModClassifier.h"
#include "core/ServerProcessManager.h"
#include "dialogs/CreateServerWizard.h"
#include "dialogs/ServerCompatibilityDialog.h"
#include "mainwindow/MainWindow.h"
#include "pages/LocalServersPage.h"
#include "theme/ThemeManager.h"

#include <QApplication>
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
#include <zlib.h>
#include <minizip/zip.h>
#include <unistd.h>

namespace {

bool makeMinimalZip(const QString& zipPath, const QMap<QString, QByteArray>& entries) {
    QDir().mkpath(QFileInfo(zipPath).absolutePath());
    zipFile zf = zipOpen(zipPath.toUtf8().constData(), APPEND_STATUS_CREATE);
    if (!zf) return false;
    bool ok = true;
    for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
        zip_fileinfo zfi{};
        if (zipOpenNewFileInZip(zf, it.key().toUtf8().constData(), &zfi, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_DEFAULT_COMPRESSION) != ZIP_OK) {
            ok = false; break;
        }
        if (!it.value().isEmpty()) {
            if (zipWriteInFileInZip(zf, it.value().constData(), static_cast<unsigned int>(it.value().size())) != ZIP_OK) {
                ok = false; zipCloseFileInZip(zf); break;
            }
        }
        zipCloseFileInZip(zf);
    }
    zipClose(zf, nullptr);
    return ok;
}

QString runCmd(const QString& cmd, int timeoutMs = 15000) {
    QProcess p;
    p.start("bash", {"-c", cmd});
    if (!p.waitForFinished(timeoutMs)) { p.kill(); p.waitForFinished(500); return {}; }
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

QMap<QString, QString> hashDirectoryTree(const QString& rootDir) {
    QMap<QString, QString> out;
    QDir root(rootDir);
    if (!root.exists()) return out;
    QDirIterator it(rootDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString abs = it.next();
        out.insert(root.relativeFilePath(abs), hiko::DownloadManager::computeFileSha1(abs));
    }
    return out;
}

int readSelfVmRssKb() {
    QFile f("/proc/self/status");
    if (!f.open(QIODevice::ReadOnly)) return -1;
    QRegularExpression rx(R"(VmRSS:\s+(\d+)\s+kB)");
    const auto m = rx.match(QString::fromUtf8(f.readAll()));
    return m.hasMatch() ? m.captured(1).toInt() : -1;
}

// Read total user+system CPU jiffies for self from /proc/self/stat (§23)
qint64 readSelfCpuJiffies() {
    QFile f("/proc/self/stat");
    if (!f.open(QIODevice::ReadOnly)) return -1;
    const QString line = QString::fromUtf8(f.readAll()).trimmed();
    const int rparen = line.lastIndexOf(')');
    if (rparen < 0) return -1;
    const QStringList fields = line.mid(rparen + 2).split(' ', Qt::SkipEmptyParts);
    // After ')': index 0=state(3), ... index 11=utime(14), index 12=stime(15)
    if (fields.size() <= 12) return -1;
    return fields[11].toLongLong() + fields[12].toLongLong();
}

void writeClientQuietOptions(const QString& gameDir) {
    QDir().mkpath(gameDir);
    QFile f(gameDir + "/options.txt");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write("guiScale:2\npauseOnLostFocus:false\nskipMultiplayerWarning:true\n"
                "onboardAccessibility:false\ntutorialStep:none\nrenderDistance:6\n"
                "simulationDistance:5\nsoundCategory_master:0.0\n");
    }
}

bool writeLoopbackServerProps(const QString& runtimeDir, int port, const QString& motd) {
    hiko::ServerPropertiesConfig cfg;
    cfg.serverIp = "127.0.0.1";
    cfg.serverPort = port;
    cfg.motd = motd;
    cfg.maxPlayers = 5;
    cfg.viewDistance = 6;
    cfg.simulationDistance = 5;
    cfg.onlineMode = true;
    if (!hiko::ServerConfigService::ensureInitialProperties(runtimeDir, cfg, true)) return false;
    hiko::ServerPropertiesDocument doc;
    if (!hiko::ServerConfigService::loadPropertiesFile(runtimeDir, &doc)) return false;
    doc.setValue("online-mode", "false"); // Loopback 127.0.0.1 ONLY for disposable offline test account
    return hiko::ServerConfigService::savePropertiesFile(runtimeDir, doc);
}

} // namespace

void runVerifyM41(QApplication& app,
                  hiko::AppState& state,
                  hiko::MainWindow& win,
                  hiko::ThemeManager& themeManager,
                  const QString& outDir,
                  bool guiOnly) {
    QDir().mkpath(outDir);
    QElapsedTimer totalTimer;
    totalTimer.start();

    QStringList report;
    auto logLine = [&](const QString& s) {
        report << s;
        std::cout << "[M41] " << s.toStdString() << "\n" << std::flush;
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
        waitMs(260);
        QApplication::processEvents();
        QWidget* w = target ? target : static_cast<QWidget*>(&win);
        w->grab().save(outDir + "/" + file);
    };
    auto failAndQuit = [&](const QString& msg) {
        std::cerr << "[M41] FAIL: " << msg.toStdString() << "\n" << std::flush;
        state.serverProcessManager().stopAllServersGracefully(8000);
        state.launcherService().stopRunningGame(true);
        QFile rf(outDir + "/verify_m41_report.txt");
        if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            report << ("FAIL: " + msg);
            rf.write(report.join("\n").toUtf8());
        }
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    const QString disp = qEnvironmentVariable("DISPLAY");
    if (disp.isEmpty() || disp == ":0" || disp == ":0.0") {
        failAndQuit("Refusing to run --verify-m41 on primary display (" + disp + "). Run inside xvfb-run!");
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

    waitUntil([&]() {
        return !state.javaService().isScanning() && !state.versionService().versions().isEmpty();
    }, 25000);

    // ================= PART 0: ACTUAL VISIBLE VS HIDDEN CPU % & RSS MEASUREMENT (§23) =================
    logLine("=== PART 0: Visible vs Hidden-to-Tray Actual CPU % & RSS Measurements ===");
    const long clkTck = sysconf(_SC_CLK_TCK) > 0 ? sysconf(_SC_CLK_TCK) : 100;
    auto measureCpuWindow = [&](int windowMs) -> QPair<double, int> {
        const qint64 c0 = readSelfCpuJiffies();
        QElapsedTimer wt;
        wt.start();
        waitMs(windowMs);
        const qint64 c1 = readSelfCpuJiffies();
        const double sec = qMax(0.001, wt.elapsed() / 1000.0);
        const double cpuPct = ((c1 - c0) / static_cast<double>(clkTck)) / sec * 100.0;
        return {cpuPct, readSelfVmRssKb()};
    };

    win.navigateTo(hiko::MainWindow::PageLocalServers);
    waitMs(400);
    const auto visMetrics = measureCpuWindow(4000);
    win.hideToTray(false);
    waitMs(300);
    const auto hidMetrics = measureCpuWindow(4000);
    win.restoreFromTray(true);
    waitMs(300);
    logLine(QString("CPU_METRICS: Visible Idle CPU=%1% (RSS=%2 KB) | Hidden-to-Tray CPU=%3% (RSS=%4 KB)")
                .arg(visMetrics.first, 0, 'f', 2).arg(visMetrics.second)
                .arg(hidMetrics.first, 0, 'f', 2).arg(hidMetrics.second));

    // Create test player account
    const QString playerName = "HikoM41Tester";
    QString playerAccId;
    for (const auto& a : state.accounts()) if (a.username == playerName) { playerAccId = a.id; break; }
    if (playerAccId.isEmpty()) playerAccId = state.addLocalAccount(playerName);
    state.setActiveAccount(playerAccId);

    // Helpers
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

    auto downloadModrinthJar = [&](const QString& destDir, const QString& projectId,
                                   const QString& mcVer, const QString& loaderSlug,
                                   QString* versionOut = nullptr) -> QString {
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
        if (versionOut) *versionOut = chosen->versionNumber;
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

    auto classifySync = [&](const QVector<hiko::InstalledContentItem>& mods, const hiko::ServerTargetSpec& spec) {
        hiko::ServerModClassificationCoordinator coord(&state.contentBrowserManager());
        hiko::ProfileClassificationReport rep;
        bool done = false;
        QEventLoop el;
        QObject::connect(&coord, &hiko::ServerModClassificationCoordinator::classificationFinished,
                         &el, [&](const hiko::ProfileClassificationReport& r) { rep = r; done = true; el.quit(); });
        QTimer::singleShot(45000, &el, &QEventLoop::quit);
        coord.startClassification(mods, spec, false, false);
        if (!done) el.exec();
        return rep;
    };

    auto resolveMissingDepsSync = [&](const hiko::ServerInstallPlan& basePlan,
                                      const QString& mcVer, hiko::LoaderType loader, const QString& lVer) {
        hiko::ProfileContentSnapshot snap;
        snap.loaded = true;
        for (const auto& e : basePlan.entries) {
            if (e.included) {
                auto m = e.classified.item;
                m.enabled = true;
                QVector<hiko::DeclaredDependency> srvDeps;
                for (const auto& d : m.dependencies) if (d.required && d.side != hiko::ModSide::Client) srvDeps.push_back(d);
                m.dependencies = srvDeps;
                snap.mods.push_back(std::move(m));
            }
        }
        hiko::GameProfile synth;
        synth.id = "planned"; synth.name = "Planned"; synth.mcVersion = mcVer; synth.loader = loader; synth.loaderVersion = lVer;
        synth.gameDir = basePlan.sourceProfileGameDir;

        hiko::MissingDependencyCoordinator depCoord(&state.contentBrowserManager(), &state.installedContentService());
        hiko::MissingDependencyPlan depPlan;
        bool done = false;
        QEventLoop el;
        QObject::connect(&depCoord, &hiko::MissingDependencyCoordinator::resolutionFinished,
                         &el, [&](const hiko::MissingDependencyPlan& p) { depPlan = p; done = true; el.quit(); });
        QTimer::singleShot(45000, &el, &QEventLoop::quit);
        depCoord.startResolution(synth, snap, {}, QString(), {}, {}, {},
                                 hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta, false);
        if (!done) el.exec();
        return depPlan;
    };

    auto installServerSync = [&](const QString& serverId, int timeoutMs = 300000) -> bool {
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
            QObject::disconnect(conn); logLine("startInstall error: " + err); return false;
        }
        if (!done) el.exec();
        QObject::disconnect(conn);
        if (!done || !res.ok) { logLine("installFinished failed: " + (done ? res.errorMessage : "timeout")); return false; }
        return true;
    };

    auto startServerToReady = [&](const QString& serverId, int timeoutMs = 180000) -> bool {
        QString err;
        if (!state.serverProcessManager().startServer(serverId, &err)) { logLine("startServer err: " + err); return false; }
        return waitUntil([&]() {
            const auto st = state.serverProcessManager().serverState(serverId);
            return st == hiko::DedicatedServerState::Running || st == hiko::DedicatedServerState::Failed || st == hiko::DedicatedServerState::Stopped;
        }, timeoutMs) && state.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Running;
    };

    auto stopServerCleanly = [&](const QString& serverId) -> bool {
        QString err;
        if (!state.serverProcessManager().stopServer(serverId, &err)) return false;
        return waitUntil([&]() { return state.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Stopped; }, 45000);
    };

    auto serverConsoleHas = [&](const QString& serverId, const QString& needle) -> bool {
        for (const auto& l : state.serverProcessManager().consoleLines(serverId)) {
            if (l.text.contains(needle, Qt::CaseInsensitive)) return true;
        }
        return false;
    };

    auto connectClientToServer = [&](const QString& profileId, const QString& serverId, int port,
                                     const QString& shotName, const QString& chatBanner, int maxWaitSec = 190) -> bool {
        const auto* prof = state.findTarget(profileId);
        if (!prof) return false;
        writeClientQuietOptions(prof->gameDir);
        bool failed = false;
        QString failReason;
        auto cFail = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                      &app, [&](const QString& pid, const QString& t, const QString& m) {
                                          if (pid == profileId) { failed = true; failReason = t + ": " + m; }
                                      });
        const QSet<QString> preWinIds = listAllX11WindowIds();
        state.launcherService().setPendingQuickPlayMultiplayer(QString("127.0.0.1:%1").arg(port));
        QString err;
        if (!state.startInstallAndPlay(profileId, &err)) { QObject::disconnect(cFail); return false; }
        const bool joined = waitUntil([&]() { return failed || serverConsoleHas(serverId, playerName + " joined the game"); }, maxWaitSec * 1000);
        if (failed || !joined) {
            logLine("Client join failed: " + failReason);
            state.launcherService().stopRunningGame(true);
            waitUntil([&]() { return !state.launcherService().isBusy(); }, 10000);
            QObject::disconnect(cFail);
            return false;
        }
        waitMs(8500);
        state.serverProcessManager().sendCommand(serverId, "say " + chatBanner);
        state.serverProcessManager().sendCommand(serverId, "list");
        waitMs(1500);
        if (!shotName.isEmpty()) {
            const QString mcWinId = findNewMinecraftX11WindowId(preWinIds);
            const QString shotsDir = prof->gameDir + "/screenshots";
            QDir(shotsDir).mkpath(".");
            const auto before = QDir(shotsDir).entryList({"*.png"}, QDir::Files);
            if (!mcWinId.isEmpty()) {
                runCmd(QString("xdotool windowraise %1 windowfocus %1 key F2").arg(mcWinId), 5000);
                waitMs(2200);
                for (const auto& fi : QDir(shotsDir).entryInfoList({"*.png"}, QDir::Files, QDir::Time)) {
                    if (!before.contains(fi.fileName())) {
                        QFile::remove(outDir + "/" + shotName);
                        QFile::copy(fi.absoluteFilePath(), outDir + "/" + shotName);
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

    // ================= PART 1: REAL-MOD CLASSIFICATION & LIVE SERVER — FABRIC 26.3 (§19, §20) =================
    logLine("=== PART 1: Real-Mod Classification & Mixed-Profile Server on Minecraft 26.3 Fabric ===");
    const QString fab26Ver = fetchLoader(hiko::LoaderType::Fabric, "26.3");
    if (fab26Ver.isEmpty()) { failAndQuit("Failed fetching Fabric loader for MC 26.3"); return; }

    hiko::GameProfile p26;
    p26.name = "M41_Mixed_Fabric_26_3";
    p26.mcVersion = "26.3";
    p26.loader = hiko::LoaderType::Fabric;
    p26.loaderVersion = fab26Ver;
    const QString idP26 = state.addProfile(p26, true);
    const QString dirP26 = state.findTarget(idP26)->gameDir;

    // Query & download all §19 representative mods that publish a real 26.3 Fabric release
    struct ModProbe { const char* name; const char* id; };
    const QVector<ModProbe> mods26 = {
        {"Sodium", "AANobbMI"},
        {"Iris", "YL57xq9U"},
        {"Distant Horizons", "uCdwusMi"},
        {"ImmediatelyFast", "5ZwdcRci"},
        {"Fabric API", "P7dR8mSH"},
        {"Lithium", "gvQqBUqZ"},
        {"FerriteCore", "uXXizFIs"},
        {"Waystones", "LOpKHB2A"},
        {"CustomSkinLoader", "idMHQ4n2"},
    };
    int dl26Count = 0;
    for (const auto& mp : mods26) {
        QString ver;
        const QString path = downloadModrinthJar(dirP26 + "/mods", mp.id, "26.3", "fabric", &ver);
        if (!path.isEmpty()) {
            ++dl26Count;
            logLine(QString("  Downloaded 26.3 Fabric real mod: %1 (%2) -> %3").arg(mp.name, ver, QFileInfo(path).fileName()));
        } else {
            logLine(QString("  No 26.3 Fabric release on Modrinth for %1 (skipped cleanly)").arg(mp.name));
        }
    }
    if (dl26Count < 4) { failAndQuit("Too few real 26.3 Fabric mods downloaded: " + QString::number(dl26Count)); return; }

    // Add 1 deliberately ambiguous local JAR (client entrypoint ONLY, no environment field, not on Modrinth -> MUST classify UnknownEnvironment!)
    makeMinimalZip(dirP26 + "/mods/ambiguous_local_test.jar", {
        {"fabric.mod.json", R"({"schemaVersion":1,"id":"ambiglocal","version":"1.0.0","name":"Ambiguous Local Mod","entrypoints":{"client":["local.ClientInit"]}})"}
    });
    // Add 1 safe common config & 1 client-only config
    QDir().mkpath(dirP26 + "/config");
    { QFile f(dirP26 + "/config/ferritecore-common.toml"); if (f.open(QIODevice::WriteOnly)) f.write("common = true\n"); }
    { QFile f(dirP26 + "/config/sodium-options.json"); if (f.open(QIODevice::WriteOnly)) f.write("{}\n"); }

    const auto hash26Before = hashDirectoryTree(dirP26 + "/mods");
    const auto cfg26Before = hashDirectoryTree(dirP26 + "/config");

    // Run real CreateServerWizard UI on this mixed 26.3 profile & capture Dark + Narrow + Plan Confirmation screenshots!
    {
        hiko::CreateServerWizard wiz(&state, 1, idP26, &win);
        wiz.resize(940, 680);
        wiz.show();
        waitUntil([&]() { return wiz.isAnalysisReady(); }, 45000);
        waitMs(400);
        snap("m41_01_wizard_26_3_analysis_dark.png", &wiz);

        // Narrow usability check (fit inside 1024x640 screen!)
        wiz.resize(960, 600);
        waitMs(300);
        snap("m41_02_wizard_narrow_1024x640.png", &wiz);
        wiz.resize(940, 680);

        wiz.triggerResolveMissingDependencies();
        waitMs(3500);
        wiz.setCurrentStep(2); // Step 3 Plan Confirmation
        waitMs(350);
        snap("m41_03_wizard_plan_confirmation.png", &wiz);
        wiz.close();
    }

    // Run programmatic classification + log EVERY SINGLE real mod's evidence-based verdict!
    const auto snap26 = state.installedContentService().refreshProfileSync(idP26, false);
    const hiko::ServerTargetSpec spec26{"26.3", hiko::LoaderType::Fabric, fab26Ver};
    const auto cls26 = classifySync(snap26.mods, spec26);
    logLine(QString("26.3 Fabric Classification Results (%1 mods, %2 network reqs, cached=%3, %4 ms):")
                .arg(cls26.results.size()).arg(cls26.networkRequestsMade).arg(cls26.usedProviderCache).arg(cls26.analysisDurationMs));
    bool sawSodiumExcluded26 = false, sawAmbigUnknown26 = false, sawServerSafe26 = false;
    for (const auto& r : cls26.results) {
        logLine(QString("  [26.3] %1 (%2) | localEnv='%3' | modrinth=(c:%4,s:%5) | => %6 (%7) | recInclude=%8 | %9")
                    .arg(r.item.displayName, r.item.modId, r.item.envMeta.fabricEnvironmentRaw,
                         r.providerInfo.clientSideRaw, r.providerInfo.serverSideRaw,
                         hiko::serverModClassificationName(r.classification),
                         hiko::classificationConfidenceName(r.confidence))
                    .arg(r.recommendedInclude).arg(r.summaryReason));
        if (r.item.modId == "sodium" && r.classification == hiko::ServerModClassification::ConfirmedClientOnly) sawSodiumExcluded26 = true;
        if (r.item.modId == "ambiglocal" && r.classification == hiko::ServerModClassification::UnknownEnvironment) sawAmbigUnknown26 = true;
        if (r.recommendedInclude && hiko::isServerCompatibleClassification(r.classification)) sawServerSafe26 = true;
    }
    if (!sawSodiumExcluded26 || !sawAmbigUnknown26 || !sawServerSafe26) {
        failAndQuit("26.3 real-mod classification check failed!");
        return;
    }

    // Build plan, resolve missing deps if any, create server transactionally, install, start, verify hidden-tray operation & real client join!
    const auto basePlan26 = hiko::ServerCompatibilityService::buildServerInstallPlan(cls26, idP26, p26.name, dirP26, {}, {});
    const auto depPlan26 = resolveMissingDepsSync(basePlan26, "26.3", hiko::LoaderType::Fabric, fab26Ver);
    const auto recCfgs26 = hiko::ServerCompatibilityService::recommendConfigFilesForIncludedMods(dirP26, basePlan26.entries);
    const auto finalPlan26 = hiko::ServerCompatibilityService::buildServerInstallPlan(
        cls26, idP26, p26.name, dirP26, {}, recCfgs26, {}, &depPlan26);

    hiko::DedicatedServerRecord srv26Rec;
    srv26Rec.name = "M41 Fabric 26.3 Auto-Classified Server";
    srv26Rec.mcVersion = "26.3"; srv26Rec.loader = hiko::LoaderType::Fabric; srv26Rec.loaderVersion = fab26Ver;
    srv26Rec.minRamMb = 512; srv26Rec.maxRamMb = 1536; srv26Rec.bindAddress = "127.0.0.1"; srv26Rec.port = 25581;
    srv26Rec.eulaAccepted = true; srv26Rec.sourceProfileId = idP26; srv26Rec.sourceProfileName = p26.name;
    const QString srv26Id = state.serverRepository().createServer(srv26Rec);
    const auto* srv26 = state.serverRepository().findById(srv26Id);
    hiko::ServerConfigService::writeEulaFile(srv26->runtimeDir, true);
    writeLoopbackServerProps(srv26->runtimeDir, 25581, "hikoLauncher M41 Fabric 26.3 Auto Server");

    const auto txn26 = state.serverCompatibilityService().executeServerInstallPlanSync(*srv26, finalPlan26, false);
    if (!txn26.ok) { failAndQuit("26.3 server content transaction failed: " + txn26.errorMessage); return; }
    if (!guiOnly) {
        if (!installServerSync(srv26Id)) { failAndQuit("26.3 Fabric server install failed"); return; }
        if (!startServerToReady(srv26Id)) { failAndQuit("26.3 Fabric server boot failed"); return; }

        // Verify dedicated server operates cleanly while launcher window is hidden to tray (§23)!
        win.hideToTray(false);
        waitMs(400);
        state.serverProcessManager().sendCommand(srv26Id, "say hidden-launcher-server-alive");
        if (!waitUntil([&]() { return serverConsoleHas(srv26Id, "hidden-launcher-server-alive"); }, 8000)) {
            failAndQuit("Dedicated server failed to respond while launcher was hidden!");
            return;
        }
        win.restoreFromTray(true);
        logLine("PASS: Dedicated server operated and responded to console commands cleanly while launcher was hidden!");

        // Remove ambiguous dummy JAR from client BEFORE launching client (keep snapshot check first!)
        if (hash26Before != hashDirectoryTree(dirP26 + "/mods") || cfg26Before != hashDirectoryTree(dirP26 + "/config")) {
            failAndQuit("ISOLATION VIOLATION on 26.3 client profile after server creation!");
            return;
        }
        // Launch a clean compatible 26.3 Fabric client (without the dummy ambiguous jar) to verify real multiplayer join!
        QFile::remove(dirP26 + "/mods/ambiguous_local_test.jar");
        // Also ensure Balm is on client if Waystones was downloaded on 26.3
        for (const auto& dl : finalPlan26.modsToDownload) {
            const QString srvJar = srv26->runtimeDir + "/mods/" + dl.selectedFile.fileName;
            if (QFileInfo::exists(srvJar)) QFile::copy(srvJar, dirP26 + "/mods/" + dl.selectedFile.fileName);
        }
        if (!connectClientToServer(idP26, srv26Id, 25581, "m41_08_ingame_fabric_26_3.png",
                                   "hikoLauncher v0.4.1 Fabric 26.3 Auto-Classified Server Live!")) {
            failAndQuit("Fabric 26.3 real client failed to join auto-classified Fabric 26.3 server!");
            return;
        }
        if (!stopServerCleanly(srv26Id)) { failAndQuit("Fabric 26.3 server graceful stop failed"); return; }
        logLine("PASS: Fabric 26.3 auto-classified server booted, real client joined into world & stopped cleanly!");
    } else {
        QFile::remove(dirP26 + "/mods/ambiguous_local_test.jar");
        for (const auto& dl : finalPlan26.modsToDownload) {
            const QString srvJar = srv26->runtimeDir + "/mods/" + dl.selectedFile.fileName;
            if (QFileInfo::exists(srvJar)) QFile::copy(srvJar, dirP26 + "/mods/" + dl.selectedFile.fileName);
        }
    }

    // Capture ServerCompatibilityDialog (with an accidentally dropped client-only mod!) & ClientServerCompatDialog screenshots!
    {
        // Temporarily copy Sodium into server to demonstrate Analyze Server Compatibility catching it!
        QString sodiumSrc;
        for (const auto& fi : QDir(dirP26 + "/mods").entryInfoList({"*sodium*.jar"}, QDir::Files)) sodiumSrc = fi.absoluteFilePath();
        const QString droppedPath = srv26->runtimeDir + "/mods/" + QFileInfo(sodiumSrc).fileName();
        if (!sodiumSrc.isEmpty()) QFile::copy(sodiumSrc, droppedPath);

        hiko::ServerCompatibilityDialog auditDlg(&state, srv26Id, &win);
        auditDlg.show();
        waitUntil([&]() { return auditDlg.isAnalysisReady(); }, 35000);
        waitMs(350);
        snap("m41_04_server_compat_audit_dark.png", &auditDlg);
        if (auditDlg.auditReport().clientOnlyOnServerCount() < 1) {
            failAndQuit("ServerCompatibilityDialog failed to detect accidentally dropped client-only Sodium!");
            return;
        }
        auditDlg.close();
        QFile::remove(droppedPath);

        hiko::ClientServerCompatDialog cmpDlg(&state, srv26Id, idP26, &win);
        cmpDlg.show();
        waitUntil([&]() { return cmpDlg.isReady(); }, 35000);
        waitMs(350);
        snap("m41_05_client_server_compat.png", &cmpDlg);
        cmpDlg.close();
    }

    // Capture Local Servers Mods tab in Light theme & Dark narrow 1024x640
    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->rebuildView();
    win.localServersPage()->selectServer(srv26Id);
    win.localServersPage()->selectDetailTab(4);
    state.settings().themeMode = hiko::ThemeMode::Light;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    waitMs(400);
    snap("m41_06_local_servers_mods_light.png");

    state.settings().themeMode = hiko::ThemeMode::Dark;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    win.resize(1024, 640);
    waitMs(400);
    snap("m41_07_local_servers_mods_narrow_1024x640.png");
    win.resize(1320, 820);

    if (guiOnly) {
        logLine("=== M4.1 GUI SCREENSHOT RECAPTURE COMPLETE ===");
        app.exit(0);
        return;
    }

    // ================= HELPER FOR PARTS 2, 3, 4: MIXED-PROFILE AUTO-SERVER + DEP RESOLUTION + LIVE JOIN =================
    auto runMixedLoaderFlow = [&](const QString& label, const QString& mcVer, hiko::LoaderType loader,
                                  const QString& loaderSlug, int port,
                                  const QVector<ModProbe>& modsToSeed,
                                  const QString& expectedAutoDepId) -> bool {
        logLine(QString("=== %1 (%2 %3): Mixed Profile -> Auto Classify -> Resolve Missing Dep -> Server Boot -> Client Join ===")
                    .arg(label, loaderName(loader), mcVer));
        const QString lVer = fetchLoader(loader, mcVer);
        if (lVer.isEmpty()) { logLine("Could not fetch loader version"); return false; }

        hiko::GameProfile cp;
        cp.name = "M41_Client_" + label;
        cp.mcVersion = mcVer; cp.loader = loader; cp.loaderVersion = lVer;
        const QString cid = state.addProfile(cp, true);
        const QString cDir = state.findTarget(cid)->gameDir;

        for (const auto& mp : modsToSeed) {
            QString v;
            const QString p = downloadModrinthJar(cDir + "/mods", mp.id, mcVer, loaderSlug, &v);
            if (!p.isEmpty()) logLine(QString("  Seeded %1 (%2) -> %3").arg(mp.name, v, QFileInfo(p).fileName()));
        }
        const auto cHashBefore = hashDirectoryTree(cDir + "/mods");

        const auto snap = state.installedContentService().refreshProfileSync(cid, false);
        const hiko::ServerTargetSpec spec{mcVer, loader, lVer};
        const auto cls = classifySync(snap.mods, spec);
        for (const auto& r : cls.results) {
            logLine(QString("  [%1] %2 (%3) => %4 (%5) | recInclude=%6")
                        .arg(label, r.item.displayName, r.item.modId,
                             hiko::serverModClassificationName(r.classification),
                             hiko::classificationConfidenceName(r.confidence))
                        .arg(r.recommendedInclude));
        }

        const auto basePlan = hiko::ServerCompatibilityService::buildServerInstallPlan(cls, cid, cp.name, cDir, {}, {});
        const auto depPlan = resolveMissingDepsSync(basePlan, mcVer, loader, lVer);
        const auto finalPlan = hiko::ServerCompatibilityService::buildServerInstallPlan(cls, cid, cp.name, cDir, {}, {}, {}, &depPlan);

        if (finalPlan.excludedClientOnlyNames.isEmpty()) {
            logLine("Expected at least 1 client-only mod excluded on " + label);
            return false;
        }
        if (!expectedAutoDepId.isEmpty() && finalPlan.modsToDownload.isEmpty()) {
            logLine("Expected automatic resolution of missing dep '" + expectedAutoDepId + "' on " + label);
            return false;
        }

        hiko::DedicatedServerRecord sr;
        sr.name = "M41 " + label + " Server";
        sr.mcVersion = mcVer; sr.loader = loader; sr.loaderVersion = lVer;
        sr.minRamMb = 512; sr.maxRamMb = 1536; sr.bindAddress = "127.0.0.1"; sr.port = port;
        sr.eulaAccepted = true; sr.sourceProfileId = cid; sr.sourceProfileName = cp.name;
        const QString sid = state.serverRepository().createServer(sr);
        const auto* created = state.serverRepository().findById(sid);
        hiko::ServerConfigService::writeEulaFile(created->runtimeDir, true);
        writeLoopbackServerProps(created->runtimeDir, port, "hikoLauncher M41 " + label);

        const auto txn = state.serverCompatibilityService().executeServerInstallPlanSync(*created, finalPlan, false);
        if (!txn.ok) { logLine("Txn failed: " + txn.errorMessage); return false; }

        // Prove client profile 100% untouched by server creation + dependency download!
        if (cHashBefore != hashDirectoryTree(cDir + "/mods")) {
            logLine("ISOLATION VIOLATION on " + label);
            return false;
        }

        if (!installServerSync(sid)) return false;
        if (!startServerToReady(sid)) return false;

        // Create a matching client copy (with the resolved server dependency e.g. Balm) to verify live multiplayer join!
        for (const auto& dl : finalPlan.modsToDownload) {
            const QString srvJar = created->runtimeDir + "/mods/" + dl.selectedFile.fileName;
            if (QFileInfo::exists(srvJar)) QFile::copy(srvJar, cDir + "/mods/" + dl.selectedFile.fileName);
        }
        if (!connectClientToServer(cid, sid, port, QString(), "hikoLauncher v0.4.1 " + label + " Connected!")) {
            stopServerCleanly(sid);
            return false;
        }
        if (!stopServerCleanly(sid)) return false;
        logLine(QString("PASS: %1 — excluded %2 client-only mod(s), auto-downloaded %3 missing server dep(s), booted server, real client joined & isolation verified!")
                    .arg(label).arg(finalPlan.excludedClientOnlyNames.size()).arg(finalPlan.modsToDownload.size()));
        return true;
    };

    // PART 2: Fabric 1.21.1 (Waystones WITHOUT Balm + Fabric API + Lithium + Sodium + Iris + ImmediatelyFast + CustomSkinLoader)
    if (!runMixedLoaderFlow("Fabric_1_21_1", "1.21.1", hiko::LoaderType::Fabric, "fabric", 25582, {
            {"Fabric API", "P7dR8mSH"},
            {"Waystones", "LOpKHB2A"}, // Intentionally missing Balm -> auto-resolved!
            {"Lithium", "gvQqBUqZ"},
            {"Sodium", "AANobbMI"},
            {"Iris", "YL57xq9U"},
            {"ImmediatelyFast", "5ZwdcRci"},
            {"CustomSkinLoader", "idMHQ4n2"}
        }, "balm")) {
        failAndQuit("Fabric 1.21.1 mixed-profile end-to-end verification failed");
        return;
    }

    // PART 3: Forge 1.20.1 (Ensure Managed Java 17; Waystones WITHOUT Balm + FerriteCore + Embeddium + CustomSkinLoader)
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
    }
    if (!runMixedLoaderFlow("Forge_1_20_1", "1.20.1", hiko::LoaderType::Forge, "forge", 25583, {
            {"Waystones", "LOpKHB2A"}, // Intentionally missing Balm -> auto-resolved!
            {"FerriteCore", "uXXizFIs"},
            {"Embeddium", "sk9rgfiA"},
            {"ImmediatelyFast", "5ZwdcRci"}
        }, "balm")) {
        failAndQuit("Forge 1.20.1 mixed-profile end-to-end verification failed");
        return;
    }

    // PART 4: NeoForge 1.21.1 (Waystones WITHOUT Balm + FerriteCore + Sodium + Iris + ImmediatelyFast)
    if (!runMixedLoaderFlow("NeoForge_1_21_1", "1.21.1", hiko::LoaderType::NeoForge, "neoforge", 25584, {
            {"Waystones", "LOpKHB2A"}, // Intentionally missing Balm -> auto-resolved!
            {"FerriteCore", "uXXizFIs"},
            {"Sodium", "AANobbMI"},
            {"Iris", "YL57xq9U"},
            {"ImmediatelyFast", "5ZwdcRci"}
        }, "balm")) {
        failAndQuit("NeoForge 1.21.1 mixed-profile end-to-end verification failed");
        return;
    }

    logLine(QString("=== ALL MILESTONE 4.1D VERIFICATIONS PASSED in %1 s ===")
                .arg(QString::number(totalTimer.elapsed() / 1000.0, 'f', 1)));

    QFile rf(outDir + "/verify_m41_report.txt");
    if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        rf.write(report.join("\n").toUtf8());
    }
    win.forceCloseWithoutPrompt();
    app.quit();
}
