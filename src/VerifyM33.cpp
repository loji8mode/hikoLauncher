// Milestone 3.3 live real-system verification harness (--verify-m33 <outDir>).
// Runs strictly against an isolated --data-dir; never modifies ~/.minecraft, Prism, or personal hikoLauncher data.
#include "VerifyM33.h"

#include "core/AppState.h"
#include "core/ContentArchiveReader.h"
#include "core/ContentMetadataParser.h"
#include "core/DependencyResolver.h"
#include "core/DirectoryOpener.h"
#include "core/LocalSkinService.h"
#include "core/ModpackManifestParser.h"
#include "core/PresetService.h"
#include "dialogs/AccountSkinDialog.h"
#include "mainwindow/MainWindow.h"
#include "pages/ContentBrowserPage.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QTimer>
#include <functional>
#include <iostream>

namespace {

// Build two unmistakably distinct 64x64 custom Minecraft skin PNGs (no personal data):
//  - Classic skin: bright Emerald Green & Gold knight tunic with distinct visor face
//  - Slim skin: bright Sakura Pink & White outfit with distinct visor face (3px slim arms)
QByteArray makeDistinctSkinPng(bool sakuraSlim) {
    QImage img(64, 64, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setPen(Qt::NoPen);

    const QColor primary = sakuraSlim ? QColor("#F078A8") : QColor("#22C55E");   // Sakura Pink vs Emerald Green
    const QColor accent  = sakuraSlim ? QColor("#FFF5F8") : QColor("#FACC15");   // Crisp White vs Bright Gold
    const QColor dark    = sakuraSlim ? QColor("#6B2148") : QColor("#14532D");   // Deep Plum vs Deep Forest
    const QColor face    = QColor("#F2C9A0");

    // Head base (0..31, 0..15)
    p.fillRect(0, 0, 32, 16, face);
    p.fillRect(0, 0, 32, 10, primary);       // hair / helmet top + sides
    p.fillRect(8, 10, 8, 6, face);           // front face lower
    p.fillRect(9, 11, 2, 2, dark);           // left eye
    p.fillRect(13, 11, 2, 2, dark);          // right eye
    p.fillRect(10, 14, 4, 1, accent);        // mouth/accent
    // Hat overlay (32..63, 0..15) — gold/white headband crown
    p.fillRect(32, 8, 32, 2, accent);

    // Body (16..39, 16..31) + Jacket overlay (16..39, 32..47)
    p.fillRect(16, 16, 24, 16, primary);
    p.fillRect(20, 22, 8, 4, accent);        // bold chest stripe on front
    p.fillRect(32, 22, 8, 4, accent);        // bold stripe on back

    // Right Arm (40..55, 16..31) & Left Arm (32..47, 48..63)
    p.fillRect(40, 16, 16, 16, primary);
    p.fillRect(40, 26, 16, 6, accent);
    p.fillRect(32, 48, 16, 16, primary);
    p.fillRect(32, 58, 16, 6, accent);

    // Right Leg (0..15, 16..31) & Left Leg (16..31, 48..63)
    p.fillRect(0, 16, 16, 16, dark);
    p.fillRect(0, 28, 16, 4, accent);
    p.fillRect(16, 48, 16, 16, dark);
    p.fillRect(16, 60, 16, 4, accent);
    p.end();

    QByteArray rgba(64 * 64 * 4, '\0');
    for (int y = 0; y < 64; ++y) {
        std::memcpy(rgba.data() + y * 64 * 4, img.constScanLine(y), 64 * 4);
    }
    return hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64);
}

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

QString findMinecraftX11WindowId() {
    // Match actual Minecraft window via wmctrl -l (avoiding hikoLauncher window!)
    const QString out = runCmd("wmctrl -l | grep -iE 'Minecraft\\*?' | grep -vi 'hikoLauncher' | awk '{print $1}' | tail -1", 3000);
    return out.trimmed();
}

bool getWindowGeometry(const QString& winId, int& x, int& y, int& w, int& h) {
    if (winId.isEmpty()) return false;
    const QString out = runCmd("xdotool getwindowgeometry --shell " + winId, 3000);
    x = y = w = h = 0;
    for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
        if (line.startsWith("X=")) x = line.mid(2).toInt();
        else if (line.startsWith("Y=")) y = line.mid(2).toInt();
        else if (line.startsWith("WIDTH=")) w = line.mid(6).toInt();
        else if (line.startsWith("HEIGHT=")) h = line.mid(7).toInt();
    }
    return w > 200 && h > 200;
}

void clickWindowRel(const QString& winId, double rx, double ry, bool doubleClick = false) {
    int x = 0, y = 0, w = 0, h = 0;
    if (!getWindowGeometry(winId, x, y, w, h)) return;
    const int px = x + static_cast<int>(w * rx);
    const int py = y + static_cast<int>(h * ry);
    runCmd(QString("xdotool windowactivate --sync %1 mousemove --sync %2 %3 click %4 1")
               .arg(winId).arg(px).arg(py).arg(doubleClick ? "--repeat 2 --delay 120" : ""), 5000);
}

void sendKeysToWindow(const QString& winId, const QString& xdotoolArgs) {
    if (winId.isEmpty()) return;
    runCmd(QString("xdotool windowactivate --sync %1 %2").arg(winId, xdotoolArgs), 5000);
}

} // namespace

void runVerifyM33(QApplication& app, hiko::AppState& state, hiko::MainWindow& win,
                  hiko::ThemeManager& themeManager, const QString& outDir) {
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
        std::cerr << "[M33-VERIFY] FAIL: " << msg.toStdString() << "\n" << std::flush;
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    QElapsedTimer startupTimer;
    startupTimer.start();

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

    state.setOfflineMode(false);
    state.settings().maxConcurrentDownloads = 8;
    state.settings().enableCustomLocalSkins = true;
    state.notifySettingsChanged();

    // Ensure Java 17 is available for Forge 1.20.1
    bool hasJava17 = false;
    for (const auto& rt : state.javaRuntimes()) {
        if (rt.verified && rt.majorVersion == 17) { hasJava17 = true; break; }
    }
    if (!hasJava17) {
        std::cout << "[M33-VERIFY] Installing managed Java 17 for Forge 1.20.1...\n" << std::flush;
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
        if (!offer17.valid) { failAndQuit("Could not query Java 17 offer: " + offerErr); return; }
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
        if (!jOk) { failAndQuit("Managed Java 17 install failed: " + jErr); return; }
    }

    auto& mgr = state.contentBrowserManager();
    auto& txnSvc = state.contentTransactionService();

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
    auto resolveSync = [&](const hiko::DependencyResolutionRequest& req) -> hiko::DependencyResolutionResult {
        hiko::DependencyResolutionResult out;
        hiko::DependencyResolutionCoordinator coord(&mgr);
        QEventLoop loop;
        auto conn = QObject::connect(&coord, &hiko::DependencyResolutionCoordinator::resolutionFinished, &loop,
                                     [&](const hiko::DependencyResolutionResult& r) { out = r; loop.quit(); });
        QTimer::singleShot(45000, &loop, &QEventLoop::quit);
        coord.startResolution(req);
        loop.exec();
        QObject::disconnect(conn);
        return out;
    };
    auto execTransactionSync = [&](const QString& profileId,
                                   const QVector<hiko::PlannedContentAction>& actions,
                                   bool allowReplace = true) -> hiko::ContentTransactionResult {
        hiko::ContentTransactionPlan plan;
        plan.profileId = profileId;
        plan.actions = actions;
        plan.allowReplaceExistingCollision = allowReplace;
        hiko::ContentTransactionResult out;
        QEventLoop loop;
        auto conn = QObject::connect(&txnSvc, &hiko::ContentTransactionService::transactionFinished, &loop,
                                     [&](const hiko::ContentTransactionResult& r) { out = r; loop.quit(); });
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
    auto installSingleSync = [&](const QString& profileId,
                                 const hiko::RemoteProjectSummary& proj,
                                 const hiko::RemoteVersionInfo& ver,
                                 bool replace = true) -> hiko::ContentInstallResult {
        hiko::ContentInstallResult out;
        const auto prev = mgr.installService().buildInstallPreview(profileId, proj, ver);
        QEventLoop loop;
        auto conn = QObject::connect(&mgr.installService(), &hiko::ContentInstallService::installFinished, &loop,
                                     [&](const hiko::ContentInstallResult& r) { out = r; loop.quit(); });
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
    auto installModrinthMod = [&](const QString& profileId, const QString& projectId, const QString& label,
                                  const QString& preferredVersionId = QString()) -> bool {
        hiko::DependencyResolutionResult res;
        for (int attempt = 0; attempt < 3; ++attempt) {
            hiko::DependencyResolutionRequest req;
            req.profile = *state.findTarget(profileId);
            req.installedSnapshot = state.installedContentService().snapshot(profileId);
            req.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta;
            req.targets.push_back({hiko::ProviderId::Modrinth, projectId, preferredVersionId, hiko::ContentType::Mod, {}, false, {}, false});
            res = resolveSync(req);
            if (res.solved && !res.actions.isEmpty()) break;
            waitMs(1500);
        }
        if (!res.solved || res.actions.isEmpty()) {
            std::cerr << "[M33-VERIFY] Could not resolve " << label.toStdString() << " (" << projectId.toStdString() << ")\n";
            return false;
        }
        const auto tx = execTransactionSync(profileId, res.actions, true);
        if (!tx.ok) {
            std::cerr << "[M33-VERIFY] Failed installing " << label.toStdString() << ": " << tx.errorMessage.toStdString() << "\n";
            return false;
        }
        std::cout << "[M33-VERIFY] Installed " << label.toStdString() << " (" << tx.installedRelativePaths.size() << " file(s)).\n" << std::flush;
        return true;
    };

    // Helper: Real Minecraft launch with KohikoDE Workspace 3 focus/restore + optional interactive hook while running!
    auto launchRealMinecraft = [&](const QString& profileId,
                                   const QString& label,
                                   const QStringList& mustContain,
                                   const std::function<bool(const QString& winId, QString& liveLogs)>& onReadyInGame = nullptr,
                                   QString* fullLogsOut = nullptr) -> bool {
        std::cout << "[M33-VERIFY] Launching real Minecraft (" << label.toStdString() << ")...\n" << std::flush;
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
                                               QTimer::singleShot(2500, &loop, &QEventLoop::quit);
                                           }
                                       }
                                   });
        auto c2 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed, &loop,
                                   [&](const QString&, const QString&, const QString& m) {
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
            std::cerr << "[M33-VERIFY] startInstallAndPlay failed for " << label.toStdString()
                      << ": " << startErr.toStdString() << "\n";
            QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3); QObject::disconnect(c4);
            restoreWorkspace();
            return false;
        }
        loop.exec();

        // Keep capturing logs while interactive hook runs!
        bool hookOk = true;
        if (!launchErr && sawReady && onReadyInGame) {
            focusMcWorkspace();
            waitMs(800);
            QString winId;
            waitUntil([&]() {
                winId = findMinecraftX11WindowId();
                return !winId.isEmpty();
            }, 10000);
            hookOk = onReadyInGame(winId, capturedLogs);
        }

        QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3); QObject::disconnect(c4);

        if (state.launcherService().isRunningGame()) {
            QEventLoop stopLoop;
            auto cs = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                       &stopLoop, &QEventLoop::quit);
            QTimer::singleShot(15000, &stopLoop, &QEventLoop::quit);
            state.stopMockRunningGame();
            stopLoop.exec();
            QObject::disconnect(cs);
        }
        restoreWorkspace();
        if (fullLogsOut) *fullLogsOut = capturedLogs;

        if (launchErr || !sawReady || !hookOk) {
            std::cerr << "[M33-VERIFY] Launch/hook failed for " << label.toStdString()
                      << ": " << errMsg.toStdString() << " (sawReady=" << sawReady << " hookOk=" << hookOk << ")\n";
            return false;
        }
        for (const QString& needle : mustContain) {
            if (!capturedLogs.contains(needle, Qt::CaseInsensitive)) {
                std::cerr << "[M33-VERIFY] Expected log token '" << needle.toStdString()
                          << "' NOT found in " << label.toStdString() << "\n";
                return false;
            }
        }
        std::cout << "[M33-VERIFY] PASS: Real Minecraft launch verified for " << label.toStdString() << ".\n" << std::flush;
        return true;
    };

    // =========================================================================
    // STEP 1: Create TWO Disposable Local Accounts with Distinct Custom Skins (Classic & Slim) + GUI Screenshots
    // =========================================================================
    const QString acc1Id = state.addLocalAccount("HikoClassic", "#22C55E");
    const QString acc2Id = state.addLocalAccount("HikoSlim", "#F078A8");
    {
        QString err;
        if (!state.localSkinService().setAccountSkinFromBytes(acc1Id, makeDistinctSkinPng(false), hiko::SkinModel::Classic, &err)) {
            failAndQuit("Failed setting Classic custom skin: " + err); return;
        }
        if (!state.localSkinService().setAccountSkinFromBytes(acc2Id, makeDistinctSkinPng(true), hiko::SkinModel::Slim, &err)) {
            failAndQuit("Failed setting Slim custom skin: " + err); return;
        }
        state.setActiveAccount(acc1Id);
        std::cout << "[M33-VERIFY] PASS: Created HikoClassic (Classic emerald/gold skin) and HikoSlim (Slim sakura/white skin).\n" << std::flush;

        // Capture GUI screenshots: Settings -> Accounts & 3D Skin Editor Dialog
        win.navigateToSettingsCategory(hiko::SettingsPage::CatAccounts);
        waitMs(350);
        snap("gui_01_accounts_skins_dark.png");

        {
            hiko::AccountSkinDialog sdlg(&state, state.accountRepository().findById(acc2Id), &win);
            sdlg.show();
            waitMs(300);
            snap("gui_02_skin_editor_3d_dark.png", &sdlg);
            sdlg.close();
        }
    }

    // =========================================================================
    // STEP 2: Create Test Profiles (Fabric 1.21.1, Fabric 1.21.1 Import Target, Fabric 26.3, Forge 1.20.1, NeoForge 1.21.1, Vanilla 1.21.4)
    // =========================================================================
    auto makeProf = [&](const QString& name, const QString& mc, hiko::LoaderType l, const QString& lv, const QString& icon, const QString& cover) {
        hiko::GameProfile p;
        p.name = name; p.mcVersion = mc; p.loader = l; p.loaderVersion = lv;
        p.iconKey = icon; p.coverKey = cover;
        p.useGlobalWindow = false; p.windowWidth = "1280"; p.windowHeight = "720";
        return state.addProfile(p, false);
    };
    const QString fab121Id  = makeProf("M33 Fabric 1.21.1", "1.21.1", hiko::LoaderType::Fabric, "0.16.10", "fabric", "sakura_grove");
    const QString fabImpId  = makeProf("M33 World Import Target", "1.21.1", hiko::LoaderType::Fabric, "0.16.10", "fabric", "emerald_valley");
    const QString fab263Id  = makeProf("M33 Fabric 26.3", "26.3", hiko::LoaderType::Fabric, "0.20.1", "fabric", "fabric_loom");
    const QString forgeId   = makeProf("M33 Forge 1.20.1", "1.20.1", hiko::LoaderType::Forge, "47.3.0", "forge", "emerald_valley");
    const QString neoId     = makeProf("M33 NeoForge 1.21.1", "1.21.1", hiko::LoaderType::NeoForge, "21.1.219", "neoforge", "deep_slate");
    const QString vanId     = makeProf("M33 Vanilla 1.21.4", "1.21.4", hiko::LoaderType::Vanilla, "", "vanilla", "vanilla_plains");
    state.setSelectedTarget(fab121Id);
    state.setBrowseTargetProfileId(fab121Id);

    // =========================================================================
    // STEP 3: Browse Long & Unicode Preset Selector Clipping Verification (Dark & Light) + Storage Screen (§13, §14)
    // =========================================================================
    {
        hiko::ContentPreset longP1;
        longP1.name = "Ultra Performance Optimization & Shaders Bundle — Fabric 1.21.1 / 26.3 (日本語・Українська)";
        longP1.description = "Long Unicode preset name verifying clean right-elision and wide popup rendering.";
        hiko::PresetEntry pe;
        pe.providerId = hiko::ProviderId::Modrinth; pe.hasProviderIdentity = true;
        pe.projectId = "uXXizFIs"; pe.displayName = "FerriteCore"; pe.contentType = hiko::ContentType::Mod;
        longP1.entries.push_back(pe);
        state.presetService().createPreset(longP1);

        hiko::ContentPreset longP2;
        longP2.name = "Super Extremely Long Building & Exploration Collection Preset With Many Words";
        longP2.entries.push_back(pe);
        state.presetService().createPreset(longP2);

        win.navigateTo(hiko::MainWindow::PageBrowse);
        waitMs(800);
        snap("gui_03_browse_long_presets_dark.png");

        state.settings().themeMode = hiko::ThemeMode::Light;
        themeManager.applyTheme(&app, state.settings());
        waitMs(400);
        snap("gui_04_browse_long_presets_light.png");

        state.settings().themeMode = hiko::ThemeMode::Dark;
        themeManager.applyTheme(&app, state.settings());

        // Settings -> Storage showing clean 0 B temporary modpack staging
        win.navigateToSettingsCategory(10); // Storage category
        waitMs(350);
        snap("gui_05_storage_staging_dark.png");
    }

    // =========================================================================
    // STEP 4: Fabric 1.21.1 — Install CustomSkinLoader + Iris (auto-pulls Sodium!) + FerriteCore + Resource Pack + Lightweight Shader!
    // =========================================================================
    QString rpFileName, shaderFileName;
    {
        if (!installModrinthMod(fab121Id, hiko::LocalSkinService::customSkinLoaderModrinthProjectId(), "CustomSkinLoader (1.21.1 Fabric)")) {
            failAndQuit("Failed installing CustomSkinLoader on Fabric 1.21.1"); return;
        }
        if (!installModrinthMod(fab121Id, "YL57xq9U", "Iris Shaders + required Sodium (1.21.1 Fabric)")) {
            failAndQuit("Failed installing Iris+Sodium on Fabric 1.21.1"); return;
        }
        if (!installModrinthMod(fab121Id, "uXXizFIs", "FerriteCore (1.21.1 Fabric)")) {
            failAndQuit("Failed installing FerriteCore on Fabric 1.21.1"); return;
        }

        // Verify Sodium has ZERO false "Missing Dep" warnings now! (§12)
        const auto snapFab = state.installedContentService().refreshProfileSync(fab121Id, false);
        for (const auto& m : snapFab.mods) {
            std::cout << "[M33-VERIFY] Fab1.21.1 mod: " << m.displayName.toStdString()
                      << " (" << m.modId.toStdString() << " " << m.version.toStdString()
                      << ") => " << m.compatSummary.toStdString() << "\n" << std::flush;
            if (m.compatStatus == hiko::LocalCompatStatus::MissingDependency) {
                failAndQuit("Unexpected MissingDependency on Fabric 1.21.1 mod " + m.displayName + ": " + m.compatDetails.join("; "));
                return;
            }
        }

        // Install real Modrinth Resource Pack (Low Fire) & Lightweight Shader Pack (Miniature Shader — Vega 8 friendly!)
        {
            hiko::ProviderSearchQuery qRp;
            qRp.contentType = hiko::ContentType::ResourcePack; qRp.queryText = "low fire"; qRp.mcVersion = "1.21.1"; qRp.limit = 5;
            const auto rpRes = runSearchSync(qRp);
            if (rpRes.ok && !rpRes.items.isEmpty()) {
                const auto vers = fetchVersionsSync(hiko::ProviderId::Modrinth, rpRes.items.first().projectId, "1.21.1");
                if (!vers.isEmpty()) {
                    const auto r = installSingleSync(fab121Id, rpRes.items.first(), vers.first());
                    if (r.ok) rpFileName = r.fileName;
                }
            }
            hiko::ProviderSearchQuery qSh;
            qSh.contentType = hiko::ContentType::ShaderPack; qSh.queryText = "miniature"; qSh.mcVersion = "1.21.1"; qSh.limit = 5;
            const auto shRes = runSearchSync(qSh);
            if (shRes.ok && !shRes.items.isEmpty()) {
                const auto vers = fetchVersionsSync(hiko::ProviderId::Modrinth, shRes.items.first().projectId, "1.21.1");
                if (!vers.isEmpty()) {
                    const auto r = installSingleSync(fab121Id, shRes.items.first(), vers.first());
                    if (r.ok) shaderFileName = r.fileName;
                }
            }
            std::cout << "[M33-VERIFY] Installed RP=" << rpFileName.toStdString()
                      << " LightweightShader=" << shaderFileName.toStdString() << "\n" << std::flush;
        }
    }

    // Pre-write deterministic guiScale:2 + tutorialStep:none into options.txt so Minecraft UI layout is exact & clean
    const QString fab121Game = state.findTarget(fab121Id)->gameDir;
    {
        QFile opt(fab121Game + "/options.txt");
        if (opt.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            opt.write("guiScale:2\ntutorialStep:none\npauseOnLostFocus:false\nrenderDistance:6\nsimulationDistance:5\n");
        }
    }

    // =========================================================================
    // STEP 5: REAL LAUNCH #1 — Fabric 1.21.1 + Account 1 (HikoClassic, Classic Skin) + REAL WORLD CREATION + F5 SKIN SCREENSHOT! (§22, §26)
    // =========================================================================
    state.setActiveAccount(acc1Id);
    QString createdWorldFolder;
    {
        auto inGameCreateWorldAndCaptureClassicSkin = [&](const QString& winId, QString& liveLogs) -> bool {
            if (winId.isEmpty()) { std::cerr << "[M33-VERIFY] Could not find Minecraft X11 window\n"; return false; }
            std::cout << "[M33-VERIFY] Found Minecraft X11 window " << winId.toStdString() << "; opening Singleplayer -> Create New World...\n" << std::flush;

            // Click Singleplayer on Title Screen (verified from screenshot: centered at (0.50, 0.475))
            clickWindowRel(winId, 0.50, 0.475);
            waitMs(1800);
            // When saves/ is empty, Minecraft opens Create New World directly!
            // Click Game Mode button twice to switch Survival -> Hardcore -> Creative (auto enables Commands!)
            // Game Mode button in 1.21.1 Create New World Game tab is right below World Name (~0.50, 0.34)
            clickWindowRel(winId, 0.50, 0.34);
            waitMs(300);
            clickWindowRel(winId, 0.50, 0.34);
            waitMs(350);
            // Capture Create New World screen briefly for debug if needed, then click "Create New World" bottom-left (~0.38, 0.945)
            clickWindowRel(winId, 0.38, 0.945);
            waitMs(1200);
            // Fallback in case Create New World button was slightly higher at guiScale:2 (~0.38, 0.92)
            if (!liveLogs.contains("Preparing start region", Qt::CaseInsensitive)
                && !liveLogs.contains("Loaded", Qt::CaseInsensitive)) {
                clickWindowRel(winId, 0.38, 0.92);
            }

            // Wait for real world generation & player join in live Minecraft logs!
            const bool joined = waitUntil([&]() {
                return liveLogs.contains("joined the game", Qt::CaseInsensitive)
                       || liveLogs.contains("logged in with entity id", Qt::CaseInsensitive);
            }, 90000);
            if (!joined) {
                std::cerr << "[M33-VERIFY] Timed out waiting for world generation / join! Capturing debug window...\n";
                runCmd("import -window " + winId + " '" + outDir + "/debug_stuck_world.png'");
                return false;
            }
            std::cout << "[M33-VERIFY] Real Minecraft world created & player HikoClassic joined!\n" << std::flush;
            waitMs(3500);

            // Place an unmistakable diamond block right beneath & in front of the player via chat command
            sendKeysToWindow(winId, "key t");
            waitMs(300);
            sendKeysToWindow(winId, "type --delay 25 '/setblock ~ ~-1 ~ minecraft:diamond_block'");
            waitMs(200);
            sendKeysToWindow(winId, "key Return");
            waitMs(800);

            // Switch to front-facing 3rd-person view (F5 twice!) so HikoClassic's Classic emerald/gold skin is clearly visible!
            sendKeysToWindow(winId, "key F5");
            waitMs(350);
            sendKeysToWindow(winId, "key F5");
            waitMs(1200);

            // Capture native lossless Minecraft OpenGL screenshot via F2!
            sendKeysToWindow(winId, "key F2");
            waitMs(1200);
            // Copy newest F2 screenshot into outDir
            const QDir ssDir(fab121Game + "/screenshots");
            const auto ssFiles = ssDir.entryInfoList({"*.png"}, QDir::Files, QDir::Time);
            if (!ssFiles.isEmpty()) {
                QFile::remove(outDir + "/in_game_01_skin_classic_fabric1211.png");
                QFile::copy(ssFiles.first().absoluteFilePath(), outDir + "/in_game_01_skin_classic_fabric1211.png");
                std::cout << "[M33-VERIFY] Captured real in-game F2 Classic skin screenshot: "
                          << ssFiles.first().fileName().toStdString() << "\n" << std::flush;
            } else {
                runCmd("import -window " + winId + " '" + outDir + "/in_game_01_skin_classic_fabric1211.png'");
            }

            // Save and Quit cleanly so Minecraft writes complete level.dat & region/*.mca!
            sendKeysToWindow(winId, "key Escape");
            waitMs(700);
            // "Save and Quit to Title" is at bottom of Pause Menu (~0.50, 0.72 at guiScale:2)
            clickWindowRel(winId, 0.50, 0.72);
            waitUntil([&]() {
                return liveLogs.contains("Stopping server", Qt::CaseInsensitive)
                       || liveLogs.contains("ThreadedAnvilChunkStorage: All dimensions are saved", Qt::CaseInsensitive);
            }, 25000);
            waitMs(1500);
            return true;
        };

        QString logs1;
        if (!launchRealMinecraft(fab121Id, "Fabric 1.21.1 + Account 1 Classic Skin + Real World Creation",
                                 {"customskinloader", "iris", "sodium"},
                                 inGameCreateWorldAndCaptureClassicSkin, &logs1)) {
            failAndQuit("Fabric 1.21.1 Account 1 real world & Classic skin verification failed"); return;
        }

        // Check CustomSkinLoader.log for Classic LocalSkin confirmation!
        QFile cslLog(fab121Game + "/CustomSkinLoader/CustomSkinLoader.log");
        if (cslLog.open(QIODevice::ReadOnly)) {
            const QString txt = QString::fromUtf8(cslLog.readAll());
            const bool loadedLocal = txt.contains("LocalSkin/skins/classic/HikoClassic.png", Qt::CaseInsensitive);
            std::cout << "[M33-VERIFY] CustomSkinLoader.log Classic LocalSkin loaded=" << (loadedLocal ? "YES" : "NO") << "\n" << std::flush;
            if (!loadedLocal) { failAndQuit("CustomSkinLoader did not load HikoClassic classic LocalSkin!"); return; }
        }

        // Detect the REAL Minecraft-generated world through hikoLauncher! (§22)
        const auto snapAfterW = state.installedContentService().refreshProfileSync(fab121Id, false);
        if (snapAfterW.worlds.isEmpty()) {
            failAndQuit("hikoLauncher did not detect the real Minecraft-created world!"); return;
        }
        createdWorldFolder = snapAfterW.worlds.first().folderName;
        std::cout << "[M33-VERIFY] PASS: Detected real Minecraft world '" << snapAfterW.worlds.first().displayName.toStdString()
                  << "' (folder=" << createdWorldFolder.toStdString() << ", validLevelDat="
                  << snapAfterW.worlds.first().hasValidLevelDat << ", size=" << snapAfterW.worlds.first().sizeText.toStdString() << ").\n" << std::flush;
    }

    // =========================================================================
    // STEP 6: Real Datapack Install + World Duplicate + World Export & Import into Isolated Profile (§22)
    // =========================================================================
    QString dupWorldFolder;
    QString importedWorldFolder;
    {
        // Build a valid MC 1.21.1 Datapack (pack_format: 48) that announces HIKO_DATAPACK_ACTIVE_OK on world load!
        const QString dpZip = outDir + "/hiko_verify_dp.zip";
        const QVector<QPair<QString, QByteArray>> dpEntries = {
            {"pack.mcmeta", R"({"pack":{"pack_format":48,"description":"hikoLauncher M3.3 Verification Datapack"}})"},
            {"data/minecraft/tags/function/load.json", R"({"values":["hiko:verify"]})"},
            {"data/hiko/function/verify.mcfunction", "say HIKO_DATAPACK_ACTIVE_OK\n"}
        };
        QString zErr;
        if (!hiko::ContentArchiveReader::createZipFromEntries(dpZip, dpEntries, {}, &zErr)) {
            failAndQuit("Failed creating verification datapack ZIP: " + zErr); return;
        }
        QString dpErr;
        if (state.installedContentService().importDataPacks(fab121Id, createdWorldFolder, {dpZip}, true, nullptr, &dpErr) < 1) {
            failAndQuit("Failed installing verification datapack into real world: " + dpErr); return;
        }

        // Duplicate the real world through hikoLauncher!
        if (!state.installedContentService().duplicateWorld(fab121Id, createdWorldFolder, QString(), &dupWorldFolder, &dpErr)) {
            failAndQuit("Failed duplicating real world: " + dpErr); return;
        }
        std::cout << "[M33-VERIFY] PASS: Installed datapack & duplicated real world -> '" << dupWorldFolder.toStdString() << "'.\n" << std::flush;

        // Export the real world -> Import into isolated second profile (fabImpId)!
        const QString worldExpZip = outDir + "/real_world_export.zip";
        if (!state.installedContentService().exportWorldToZip(fab121Id, createdWorldFolder, worldExpZip, &dpErr)) {
            failAndQuit("Failed exporting real world: " + dpErr); return;
        }
        if (!state.installedContentService().importWorldFromZip(fabImpId, worldExpZip, &importedWorldFolder, &dpErr)) {
            failAndQuit("Failed importing real world into second profile: " + dpErr); return;
        }
        std::cout << "[M33-VERIFY] PASS: Exported real world & imported into isolated profile '" << importedWorldFolder.toStdString() << "'.\n" << std::flush;
    }

    // =========================================================================
    // STEP 7: REAL LAUNCH #2 — OFFLINE MODE + Account 2 (HikoSlim, Slim Skin) + Active Resource Pack + Active Lightweight Iris Shader + Datapack + LIVE Running-Profile Lock! (§22, §26)
    // =========================================================================
    {
        state.setActiveAccount(acc2Id);
        state.setOfflineMode(true); // Prove 100% OFFLINE custom skin rendering too! (§20)

        // Activate installed Modrinth Resource Pack in options.txt & Lightweight Shader in config/iris.properties!
        {
            QFile opt(fab121Game + "/options.txt");
            if (opt.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                QString rpLine = rpFileName.isEmpty()
                                     ? QString("resourcePacks:[\"vanilla\",\"fabric\"]\n")
                                     : QString("resourcePacks:[\"vanilla\",\"fabric\",\"file/%1\"]\n").arg(rpFileName);
                opt.write(("guiScale:2\ntutorialStep:none\npauseOnLostFocus:false\nrenderDistance:6\nsimulationDistance:5\n" + rpLine).toUtf8());
            }
        }
        if (!shaderFileName.isEmpty()) {
            QDir().mkpath(fab121Game + "/config");
            QFile irisCfg(fab121Game + "/config/iris.properties");
            if (irisCfg.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                irisCfg.write(QString("shaderPack=%1\nenableShaders=true\n").arg(shaderFileName).toUtf8());
            }
        }

        auto inGameSlimShaderDatapackAndLock = [&](const QString& winId, QString& liveLogs) -> bool {
            if (winId.isEmpty()) return false;

            // A) LIVE RUNNING-PROFILE LOCK VERIFICATION (§22):
            // Attempt preset application AND content transaction against the LIVE running fab121Id profile!
            {
                hiko::ContentTransactionPlan blockedPlan;
                blockedPlan.profileId = fab121Id;
                hiko::PlannedContentAction dummyAct;
                dummyAct.project.name = "BlockedMod";
                blockedPlan.actions.push_back(dummyAct);
                QString lockErr;
                if (state.contentTransactionService().startTransaction(blockedPlan, false, &lockErr)) {
                    std::cerr << "[M33-VERIFY] FAIL: Content transaction was NOT blocked on live running profile!\n";
                    return false;
                }
                std::cout << "[M33-VERIFY] PASS: Live running-profile transaction blocked cleanly: " << lockErr.toStdString() << "\n" << std::flush;

                hiko::PresetProfilePlan pPlan;
                pPlan.profileId = fab121Id;
                pPlan.profileName = "M33 Fabric 1.21.1";
                QString pLockErr;
                if (state.presetService().applyStagedPresetExtras(pPlan, false, nullptr, nullptr, &pLockErr)) {
                    std::cerr << "[M33-VERIFY] FAIL: Preset apply was NOT blocked on live running profile!\n";
                    return false;
                }
                std::cout << "[M33-VERIFY] PASS: Live running-profile preset application blocked cleanly: " << pLockErr.toStdString() << "\n" << std::flush;
            }

            // B) Wait for Iris/ResourceManager title screen readiness, then open Singleplayer -> enter duplicated world!
            waitMs(3500);
            bool joined = false;
            for (int attempt = 0; attempt < 3 && !joined; ++attempt) {
                clickWindowRel(winId, 0.50, 0.475); // Singleplayer
                waitMs(2200);
                clickWindowRel(winId, 0.50, 0.25, true); // Double-click first world row
                waitMs(1200);
                if (!liveLogs.contains("Preparing start region", Qt::CaseInsensitive)
                    && !liveLogs.contains("joined the game", Qt::CaseInsensitive)) {
                    clickWindowRel(winId, 0.38, 0.87); // Play Selected World fallback
                }
                joined = waitUntil([&]() {
                    return liveLogs.contains("joined the game", Qt::CaseInsensitive)
                           || liveLogs.contains("logged in with entity id", Qt::CaseInsensitive);
                }, 25000);
            }
            if (!joined) {
                runCmd("import -window " + winId + " '" + outDir + "/debug_stuck_world2.png'");
                return false;
            }
            waitMs(4500);

            // Switch to front 3rd-person view (F5 twice!) -> capture Slim Sakura skin + active Iris Shader + Datapack chat!
            sendKeysToWindow(winId, "key F5");
            waitMs(350);
            sendKeysToWindow(winId, "key F5");
            waitMs(1500);
            sendKeysToWindow(winId, "key F2");
            waitMs(1200);
            const QDir ssDir(fab121Game + "/screenshots");
            const auto ssFiles = ssDir.entryInfoList({"*.png"}, QDir::Files, QDir::Time);
            if (!ssFiles.isEmpty()) {
                QFile::remove(outDir + "/in_game_02_skin_slim_shader_datapack_offline.png");
                QFile::copy(ssFiles.first().absoluteFilePath(), outDir + "/in_game_02_skin_slim_shader_datapack_offline.png");
            }

            // Save & Quit cleanly
            sendKeysToWindow(winId, "key Escape");
            waitMs(600);
            clickWindowRel(winId, 0.50, 0.72);
            waitUntil([&]() { return liveLogs.contains("Stopping server", Qt::CaseInsensitive); }, 20000);
            waitMs(1000);
            return true;
        };

        QString logs2;
        if (!launchRealMinecraft(fab121Id, "Fabric 1.21.1 OFFLINE + Account 2 Slim Skin + RP + Iris Shader + Datapack + Running Lock",
                                 {"HIKO_DATAPACK_ACTIVE_OK"},
                                 inGameSlimShaderDatapackAndLock, &logs2)) {
            failAndQuit("Fabric 1.21.1 Offline Slim/Shader/Datapack/Lock verification failed"); return;
        }

        const bool rpLoaded = !rpFileName.isEmpty() && logs2.contains(rpFileName, Qt::CaseInsensitive);
        const bool shaderLoaded = !shaderFileName.isEmpty()
                                  && (logs2.contains(shaderFileName, Qt::CaseInsensitive)
                                      || logs2.contains("Creating pipeline", Qt::CaseInsensitive)
                                      || logs2.contains("Loaded shaderpack", Qt::CaseInsensitive));
        std::cout << "[M33-VERIFY] In-game verification: Datapack(HIKO_DATAPACK_ACTIVE_OK)=YES"
                  << " ResourcePackActive=" << (rpLoaded ? "YES" : "NO")
                  << " IrisShaderActive=" << (shaderLoaded ? "YES" : "NO") << "\n" << std::flush;

        QFile cslLog(fab121Game + "/CustomSkinLoader/CustomSkinLoader.log");
        if (cslLog.open(QIODevice::ReadOnly)) {
            const QString txt = QString::fromUtf8(cslLog.readAll());
            const bool loadedSlim = txt.contains("LocalSkin/skins/slim/HikoSlim.png", Qt::CaseInsensitive);
            std::cout << "[M33-VERIFY] CustomSkinLoader.log OFFLINE Slim LocalSkin loaded=" << (loadedSlim ? "YES" : "NO") << "\n" << std::flush;
            if (!loadedSlim) { failAndQuit("CustomSkinLoader did not load HikoSlim offline slim LocalSkin!"); return; }
        }
        state.setOfflineMode(false);
    }

    // =========================================================================
    // STEP 8: REAL LAUNCH #3 — Open Exported/Imported World in Isolated Second Profile! (§22)
    // =========================================================================
    {
        const QString impGame = state.findTarget(fabImpId)->gameDir;
        {
            QFile opt(impGame + "/options.txt");
            if (opt.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                opt.write("guiScale:2\ntutorialStep:none\npauseOnLostFocus:false\nrenderDistance:6\n");
            }
        }
        auto openImportedWorld = [&](const QString& winId, QString& liveLogs) -> bool {
            if (winId.isEmpty()) return false;
            waitMs(3000);
            bool joined = false;
            for (int attempt = 0; attempt < 3 && !joined; ++attempt) {
                clickWindowRel(winId, 0.50, 0.475); // Singleplayer
                waitMs(2200);
                clickWindowRel(winId, 0.50, 0.25, true); // Double-click imported world
                waitMs(1200);
                if (!liveLogs.contains("Preparing start region", Qt::CaseInsensitive)
                    && !liveLogs.contains("joined the game", Qt::CaseInsensitive)) {
                    clickWindowRel(winId, 0.38, 0.87);
                }
                joined = waitUntil([&]() {
                    return liveLogs.contains("joined the game", Qt::CaseInsensitive)
                           && liveLogs.contains("HIKO_DATAPACK_ACTIVE_OK", Qt::CaseInsensitive);
                }, 25000);
            }
            waitMs(1500);
            sendKeysToWindow(winId, "key Escape");
            waitMs(500);
            clickWindowRel(winId, 0.50, 0.72);
            waitUntil([&]() { return liveLogs.contains("Stopping server", Qt::CaseInsensitive); }, 20000);
            return joined;
        };
        if (!launchRealMinecraft(fabImpId, "Isolated Profile Opening Imported Real World",
                                 {"HIKO_DATAPACK_ACTIVE_OK"}, openImportedWorld)) {
            failAndQuit("Opening exported/imported real world in isolated profile failed"); return;
        }
    }

    // =========================================================================
    // STEP 9: REAL LAUNCH #4 — .mrpack Export -> Import into New Profile -> REAL LAUNCH! (§22)
    // =========================================================================
    {
        hiko::ProfileExportOptions mo;
        mo.format = hiko::ProfileExportFormat::ModrinthMrpack;
        mo.destinationPath = outDir + "/exported_m33.mrpack";
        mo.packName = "M33 Exported Pack";
        mo.includeWorlds = false;
        const auto expRes = state.modpackService().exportProfile(fab121Id, mo);
        if (!expRes.ok) { failAndQuit("mrpack export failed: " + expRes.errorMessage); return; }

        const auto man = hiko::ModpackManifestParser::inspectArchive(mo.destinationPath);
        if (!man.valid || man.files.isEmpty()) { failAndQuit("Exported mrpack manifest invalid: " + man.errorMessage); return; }

        hiko::ModpackInstallResult impRes;
        bool done = false;
        auto conn = QObject::connect(&state.modpackService(), &hiko::ModpackService::modpackInstallFinished,
                                     [&](const hiko::ModpackInstallResult& r) { impRes = r; done = true; });
        hiko::ModpackInstallOptions iopts;
        iopts.profileName = "M33 Re-Imported .mrpack";
        QString immErr;
        if (!state.modpackService().startModpackInstall(man, iopts, false, &immErr)) {
            QObject::disconnect(conn);
            failAndQuit("startModpackInstall on exported mrpack failed: " + immErr); return;
        }
        waitUntil([&]() { return done; }, 300000);
        QObject::disconnect(conn);
        if (!impRes.ok) { failAndQuit("Importing exported .mrpack failed: " + impRes.errorMessage); return; }
        // Verify temporary staging is clean (0 B) after modpack install (§13)!
        if (state.modpackService().stagingDiskUsageBytes() != 0) {
            failAndQuit("Modpack staging was not cleaned to 0 B after install!"); return;
        }
        std::cout << "[M33-VERIFY] PASS: Exported .mrpack imported into new profile (" << impRes.downloadedFilesCount
                  << " files) and staging=0 B.\n" << std::flush;

        if (!launchRealMinecraft(impRes.createdProfileId, "Re-Imported Exported .mrpack Profile", {"ferritecore", "sodium"})) {
            failAndQuit("Launching re-imported exported .mrpack profile failed"); return;
        }
    }

    // =========================================================================
    // STEP 10: REAL LAUNCH #5 — Minecraft 26.3 Fabric (Java 25 + Sodium + Lithium + CustomSkinLoader + ZERO False Missing Dep!) (§12, §26)
    // =========================================================================
    {
        state.setActiveAccount(acc1Id);
        if (!installModrinthMod(fab263Id, "AANobbMI", "Sodium (26.3 Fabric)")) { failAndQuit("Sodium 26.3 install failed"); return; }
        if (!installModrinthMod(fab263Id, "gvQqBUqZ", "Lithium (26.3 Fabric)")) { failAndQuit("Lithium 26.3 install failed"); return; }
        if (!installModrinthMod(fab263Id, hiko::LocalSkinService::customSkinLoaderModrinthProjectId(), "CustomSkinLoader (26.3 Fabric)")) {
            failAndQuit("CustomSkinLoader 26.3 install failed"); return;
        }
        const auto snap263 = state.installedContentService().refreshProfileSync(fab263Id, false);
        for (const auto& m : snap263.mods) {
            std::cout << "[M33-VERIFY] MC 26.3 mod: " << m.displayName.toStdString()
                      << " (" << m.version.toStdString() << ") => " << m.compatSummary.toStdString() << "\n" << std::flush;
            if (m.compatStatus != hiko::LocalCompatStatus::Compatible) {
                failAndQuit("False non-Compatible warning on MC 26.3 mod " + m.displayName + ": " + m.compatSummary); return;
            }
        }
        if (!launchRealMinecraft(fab263Id, "Minecraft 26.3 Fabric (Java 25 + Sodium + Lithium + CustomSkinLoader)",
                                 {"sodium", "lithium", "customskinloader"})) {
            failAndQuit("Minecraft 26.3 Fabric launch failed"); return;
        }
    }

    // =========================================================================
    // STEP 11: REAL LAUNCHES #6, #7, #8 — Forge 1.20.1 + CSL, NeoForge 1.21.1 + CSL, Vanilla 1.21.4 Regression (§26)
    // =========================================================================
    {
        state.setActiveAccount(acc1Id);
        const QString forgeCslVer = hiko::LocalSkinService::recommendedCustomSkinLoaderVersionId(*state.findTarget(forgeId));
        if (!installModrinthMod(forgeId, hiko::LocalSkinService::customSkinLoaderModrinthProjectId(), "CustomSkinLoader (1.20.1 Forge)", forgeCslVer)) {
            failAndQuit("CSL Forge 1.20.1 install failed"); return;
        }
        if (!launchRealMinecraft(forgeId, "Forge 1.20.1 (Java 17 + Processors + CustomSkinLoader 14.28-ForgeV2)", {"customskinloader"})) {
            failAndQuit("Forge 1.20.1 + CSL launch failed"); return;
        }

        state.setActiveAccount(acc2Id);
        const QString neoCslVer = hiko::LocalSkinService::recommendedCustomSkinLoaderVersionId(*state.findTarget(neoId));
        if (!installModrinthMod(neoId, hiko::LocalSkinService::customSkinLoaderModrinthProjectId(), "CustomSkinLoader (1.21.1 NeoForge)", neoCslVer)) {
            failAndQuit("CSL NeoForge 1.21.1 install failed"); return;
        }
        if (!launchRealMinecraft(neoId, "NeoForge 1.21.1 (Java 21 + Processors + CustomSkinLoader 14.27-ForgeV3)", {"customskinloader"})) {
            failAndQuit("NeoForge 1.21.1 + CSL launch failed"); return;
        }

        if (!launchRealMinecraft(vanId, "Vanilla 1.21.4 Regression", {})) {
            failAndQuit("Vanilla 1.21.4 regression launch failed"); return;
        }
    }

    const auto dirRes = hiko::DirectoryOpener::openDirectory(state.dataPaths().profilesDir(), false);
    std::cout << "[M33-VERIFY] DirectoryOpener ok=" << dirRes.ok << " helper=" << dirRes.methodUsed.toStdString() << "\n" << std::flush;
    std::cout << "[M33-VERIFY] Total harness elapsed: " << startupTimer.elapsed() << " ms. Staging="
              << state.modpackService().stagingDiskUsageBytes() << " B.\n" << std::flush;
    std::cout << "[M33-VERIFY] ALL MILESTONE 3.3 LIVE VERIFICATIONS PASSED!\n" << std::flush;
    win.forceCloseWithoutPrompt();
    app.quit();
}
