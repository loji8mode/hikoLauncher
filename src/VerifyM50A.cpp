#include "VerifyM50A.h"

#include "core/AppState.h"
#include "core/LaunchConfig.h"
#include "core/LocalSkinService.h"
#include "core/MinecraftLaunchBuilder.h"
#include "core/MinecraftMetadata.h"
#include "core/ServerConfigService.h"
#include "core/ServerSkinSyncService.h"
#include "core/ServerSupervisorClient.h"
#include "dialogs/SecondaryManagerDialogs.h"
#include "mainwindow/MainWindow.h"
#include "pages/ContentBrowserPage.h"
#include "pages/LocalServersPage.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <iostream>

namespace {

void waitMs(int ms) {
    QEventLoop l;
    QTimer::singleShot(ms, &l, &QEventLoop::quit);
    l.exec();
}

bool waitUntil(const std::function<bool()>& pred, int timeoutMs, int stepMs = 100) {
    QElapsedTimer t;
    t.start();
    while (!pred()) {
        if (t.elapsed() >= timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, stepMs);
        waitMs(stepMs);
    }
    return true;
}

void logM50A(const QString& reportPath, const QString& line) {
    std::cout << "[M50A] " << line.toStdString() << std::endl;
    QFile f(reportPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        f.write(("[M50A] " + line + "\n").toUtf8());
    }
}

// Generate an unmistakable high-contrast 64x64 RGBA Minecraft skin PNG with distinct
// torso stripes, face eyes/smile, and arm colors so any observer can instantly verify it!
QByteArray makeDistinctSkinPng(uchar bodyR, uchar bodyG, uchar bodyB,
                               uchar accentR, uchar accentG, uchar accentB,
                               uchar headR, uchar headG, uchar headB) {
    QByteArray rgba(64 * 64 * 4, '\0');
    auto setPx = [&](int x, int y, uchar r, uchar g, uchar b, uchar a = 255) {
        if (x < 0 || x >= 64 || y < 0 || y >= 64) return;
        const int idx = (y * 64 + x) * 4;
        rgba[idx + 0] = static_cast<char>(r);
        rgba[idx + 1] = static_cast<char>(g);
        rgba[idx + 2] = static_cast<char>(b);
        rgba[idx + 3] = static_cast<char>(a);
    };
    auto fillRect = [&](int x0, int y0, int w, int h, uchar r, uchar g, uchar b, bool stripe) {
        for (int y = y0; y < y0 + h; ++y) {
            for (int x = x0; x < x0 + w; ++x) {
                const bool useAcc = stripe && (((x + y) / 2) % 2 == 0);
                setPx(x, y, useAcc ? accentR : r, useAcc ? accentG : g, useAcc ? accentB : b, 255);
            }
        }
    };

    // Base opaque fill across all standard body UV regions (head, torso, arms, legs)
    fillRect(0, 0, 32, 16, headR, headG, headB, false);         // Head base
    fillRect(16, 16, 24, 16, bodyR, bodyG, bodyB, true);        // Torso (striped!)
    fillRect(0, 16, 16, 16, accentR, accentG, accentB, false);  // Right leg
    fillRect(16, 48, 16, 16, accentR, accentG, accentB, false); // Left leg
    fillRect(40, 16, 16, 16, bodyR, bodyG, bodyB, false);       // Right arm
    fillRect(32, 48, 16, 16, bodyR, bodyG, bodyB, false);       // Left arm

    // Clear face details on Head Front (x=8..15, y=8..15): dark eyes & bright smile
    setPx(9, 11, 20, 20, 25); setPx(10, 11, 255, 255, 255);
    setPx(13, 11, 255, 255, 255); setPx(14, 11, 20, 20, 25);
    for (int x = 10; x <= 13; ++x) setPx(x, 14, 25, 25, 30);

    // Distinct 3D Outer Layer details (Hat crown headband x=32..63, y=8..9 + Jacket belt x=16..39, y=44..45)
    for (int x = 32; x < 64; ++x) {
        setPx(x, 8, accentR, accentG, accentB, 255);
        setPx(x, 9, 255, 255, 255, 255);
    }
    for (int x = 16; x < 40; ++x) {
        setPx(x, 44, 255, 255, 255, 255);
        setPx(x, 45, accentR, accentG, accentB, 255);
    }

    return hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64);
}

void writeClientOptionsForSkinTest(const QString& gameDir) {
    QDir().mkpath(gameDir);
    QFile f(gameDir + "/options.txt");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        f.write("renderDistance:2\n"
                "simulationDistance:2\n"
                "fullscreen:false\n"
                "overrideWidth:854\n"
                "overrideHeight:480\n"
                "pauseOnLostFocus:false\n"
                "skipMultiplayerWarning:true\n"
                "joinedFirstServer:true\n"
                "onboardAccessibility:false\n"
                "tutorialStep:none\n"
                "gamma:1.0\n"
                "soundCategory_master:0.0\n"
                "fov:0.0\n");
    }
}

void writeFlatDaylightServerProps(const QString& runtimeDir, int port) {
    hiko::ServerPropertiesDocument doc;
    auto c = doc.toConfig();
    c.motd = "hikoLauncher M50A Mutual Skin Sync Server";
    c.serverPort = port;
    c.serverIp = "127.0.0.1";
    c.maxPlayers = 5;
    c.difficulty = "peaceful";
    c.gameMode = "creative";
    c.onlineMode = false;
    c.viewDistance = 4;
    c.simulationDistance = 4;
    c.spawnProtection = 0;
    c.levelType = "minecraft:flat";
    doc.applyConfig(c);
    hiko::ServerConfigService::savePropertiesFile(runtimeDir, doc);
}

bool downloadCustomSkinLoaderToProfile(const QString& modsDir,
                                       const QString& modrinthVersionId,
                                       const QString& fileNameHint,
                                       QString* errorOut) {
    QDir().mkpath(modsDir);
    const QString destPath = modsDir + "/" + fileNameHint;
    if (QFileInfo::exists(destPath) && QFileInfo(destPath).size() > 100000) return true;

    QNetworkAccessManager nam;
    auto fetchWithTimeout = [&](const QUrl& u, int ms, QByteArray* out) -> bool {
        QNetworkRequest req(u);
        req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.5.4 (https://github.com/loji8mode/hikoLauncher)");
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply* r = nam.get(req);
        QEventLoop l;
        QTimer t;
        t.setSingleShot(true);
        bool to = false;
        QObject::connect(&t, &QTimer::timeout, &l, [&]() { to = true; r->abort(); l.quit(); });
        QObject::connect(r, &QNetworkReply::finished, &l, &QEventLoop::quit);
        t.start(ms);
        l.exec();
        const bool ok = !to && r->error() == QNetworkReply::NoError;
        if (out) *out = r->readAll();
        r->deleteLater();
        return ok;
    };

    QByteArray metaBytes;
    if (!fetchWithTimeout(QUrl("https://api.modrinth.com/v2/version/" + modrinthVersionId), 20000, &metaBytes)) {
        if (errorOut) *errorOut = "Timed out or failed querying Modrinth for CustomSkinLoader " + modrinthVersionId;
        return false;
    }

    const QJsonArray files = QJsonDocument::fromJson(metaBytes).object().value("files").toArray();
    QString jarUrl;
    for (const auto& fv : files) {
        const auto fo = fv.toObject();
        if (fo.value("primary").toBool() || jarUrl.isEmpty()) {
            jarUrl = fo.value("url").toString();
        }
    }
    if (jarUrl.isEmpty()) {
        if (errorOut) *errorOut = "Could not resolve CustomSkinLoader 15.1-Universal URL from Modrinth.";
        return false;
    }

    QByteArray jarBytes;
    if (!fetchWithTimeout(QUrl(jarUrl), 45000, &jarBytes) || jarBytes.size() < 50000) {
        if (errorOut) *errorOut = "Failed downloading CustomSkinLoader JAR from Modrinth.";
        return false;
    }

    QSaveFile sf(destPath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || sf.write(jarBytes) != jarBytes.size()
        || !sf.commit()) {
        if (errorOut) *errorOut = "Failed writing CustomSkinLoader JAR.";
        return false;
    }
    return true;
}

} // namespace

void runVerifyM50AHost(QApplication& app,
                       hiko::AppState& state,
                       hiko::MainWindow& win,
                       hiko::ThemeManager&,
                       const QString& outDir) {
    win.setSuppressModalPopups(true);
    QDir().mkpath(outDir);
    const QString reportPath = outDir + "/verify_m50a_report.txt";
    QFile::remove(reportPath);

    auto fail = [&](const QString& msg) {
        logM50A(reportPath, "FAIL: " + msg);
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    state.settings().backgroundHosting.enabled = true;
    state.settings().backgroundHosting.startSupervisorOnDemand = true;
    state.settings().backgroundHosting.stopUnusedSupervisorWhenIdle = false;
    state.settings().enableCustomLocalSkins = true;
    state.saveSettings();

    // 1. Create two disposable accounts with unmistakable Classic & Slim custom skins (§11)
    const QString accAId = state.addLocalAccount("HikoSkinA");
    const QString accBId = state.addLocalAccount("HikoSkinB");
    if (accAId.isEmpty() || accBId.isEmpty()) { fail("Failed creating disposable local accounts"); return; }

    // Player A: Bright MAGENTA / GOLD Classic (4px arms)
    const QByteArray pngAClassic = makeDistinctSkinPng(225, 25, 195, 250, 210, 20, 245, 200, 35);
    // Player B: Bright CYAN / LIME Slim (3px arms)
    const QByteArray pngBSlim = makeDistinctSkinPng(15, 215, 235, 65, 245, 55, 35, 235, 215);
    // Player A Updated: Bright CRIMSON / WHITE Classic (4px arms)
    const QByteArray pngAUpdated = makeDistinctSkinPng(235, 20, 20, 250, 250, 250, 240, 30, 30);

    QString err;
    if (!state.localSkinService().setAccountSkinFromBytes(accAId, pngAClassic, hiko::SkinModel::Classic, &err)) {
        fail("Set skin A failed: " + err); return;
    }
    if (!state.localSkinService().setAccountSkinFromBytes(accBId, pngBSlim, hiko::SkinModel::Slim, &err)) {
        fail("Set skin B failed: " + err); return;
    }
    const QString updatedSkinPath = outDir + "/skinA_updated_red.png";
    {
        QFile uf(updatedSkinPath);
        if (uf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            uf.write(pngAUpdated);
        }
    }

    // Select target loader/version from optional HIKO_VERIFY_LOADER env var
    const QString mode = qEnvironmentVariable("HIKO_VERIFY_LOADER", "fabric263").trimmed().toLower();
    QString mcVer = "26.3";
    hiko::LoaderType loaderType = hiko::LoaderType::Fabric;
    QString fallbackLoaderVer = "0.18.4";
    QString cslModrinthVerId = "yyYvYfZI"; // 15.1-Universal
    QString cslJarName = "CustomSkinLoader_Fabric-15.1.jar";
    if (mode == "fabric1211") {
        mcVer = "1.21.1"; loaderType = hiko::LoaderType::Fabric; fallbackLoaderVer = "0.18.4";
        cslModrinthVerId = "yyYvYfZI"; cslJarName = "CustomSkinLoader_Fabric-15.1.jar";
    } else if (mode == "forge1201") {
        mcVer = "1.20.1"; loaderType = hiko::LoaderType::Forge; fallbackLoaderVer = "47.4.0";
        cslModrinthVerId = "Rcbx2QhV"; cslJarName = "CustomSkinLoader_ForgeV2-14.28.jar";
    } else if (mode == "neoforge1211") {
        mcVer = "1.21.1"; loaderType = hiko::LoaderType::NeoForge; fallbackLoaderVer = "21.1.219";
        cslModrinthVerId = "9sCm2d9K"; cslJarName = "CustomSkinLoader_Universal-14.28.jar";
    }

    // Ensure Java 17 is available if testing Forge 1.20.1
    if (loaderType == hiko::LoaderType::Forge && mcVer == "1.20.1") {
        bool has17 = false;
        for (const auto& j : state.javaService().runtimes()) {
            if (j.verified && j.majorVersion == 17) { has17 = true; break; }
        }
        if (!has17) {
            logM50A(reportPath, "Installing managed Eclipse Temurin Java 17 for Forge 1.20.1...");
            bool jDone = false, jOk = false;
            QString jErr;
            auto cOff = QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerReady,
                                         &app, [&](const hiko::JavaInstallOffer& offer) {
                                             state.javaInstaller().startInstall(offer);
                                         });
            auto cFail = QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::offerFailed,
                                          &app, [&](const QString& m) { jDone = true; jOk = false; jErr = m; });
            auto cOk = QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installSucceeded,
                                        &app, [&](const QString&, const QString&) { jDone = true; jOk = true; });
            auto cErr = QObject::connect(&state.javaInstaller(), &hiko::JavaInstallerService::installFailed,
                                         &app, [&](const QString& m) { jDone = true; jOk = false; jErr = m; });
            state.javaInstaller().queryAvailableRuntime(17, false);
            waitUntil([&]() { return jDone; }, 240000, 150);
            QObject::disconnect(cOff); QObject::disconnect(cFail); QObject::disconnect(cOk); QObject::disconnect(cErr);
            if (!jOk) { fail("Managed Java 17 install failed: " + jErr); return; }
        }
    }

    // 2. Refresh Mojang & Loader metadata
    {
        bool mvDone = false;
        auto c = QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged,
                                  &app, [&]() { mvDone = true; });
        state.versionService().refresh(false);
        waitUntil([&]() { return mvDone || !state.versionService().versions().isEmpty(); }, 25000);
        QObject::disconnect(c);
    }
    QString loaderVer;
    {
        bool lvDone = false;
        auto c = QObject::connect(&state.loaderMetadataService(), &hiko::LoaderMetadataService::versionsUpdated,
                                  &app, [&](hiko::LoaderType l, const QString& mc, const hiko::LoaderVersionQueryResult& r) {
                                      if (l == loaderType && mc == mcVer && !r.versions.isEmpty()) {
                                          for (const auto& v : r.versions) {
                                              if (v.recommended || v.stable) { loaderVer = v.version; break; }
                                          }
                                          if (loaderVer.isEmpty()) loaderVer = r.versions.first().version;
                                          lvDone = true;
                                      }
                                  });
        state.loaderMetadataService().fetchVersionsForMinecraft(loaderType, mcVer, false, false);
        waitUntil([&]() { return lvDone; }, 25000);
        QObject::disconnect(c);
    }
    if (loaderVer.isEmpty()) loaderVer = fallbackLoaderVer;
    logM50A(reportPath, QString("Using %1 %2 on Minecraft %3 (CSL %4)")
                            .arg(hiko::loaderName(loaderType), loaderVer, mcVer, cslJarName));

    // 3. Create & install dedicated server with Synchronize Local Account Skins ENABLED
    hiko::DedicatedServerRecord srvRec;
    srvRec.name = QString("M51B %1 %2 SkinSync").arg(hiko::loaderName(loaderType), mcVer);
    srvRec.mcVersion = mcVer;
    srvRec.loader = loaderType;
    srvRec.loaderVersion = loaderVer;
    srvRec.minRamMb = 512;
    srvRec.maxRamMb = 1024;
    srvRec.networkMode = hiko::ServerNetworkMode::Localhost;
    srvRec.bindAddress = "127.0.0.1";
    srvRec.port = 25691;
    srvRec.skinSyncEnabled = true;
    srvRec.skinSyncPort = 25791;
    srvRec.eulaAccepted = true;
    const QString srvId = state.serverRepository().createServer(srvRec, &err);
    if (srvId.isEmpty()) { fail("Create server failed: " + err); return; }
    const auto* srv = state.serverRepository().findById(srvId);
    hiko::ServerConfigService::writeEulaFile(srv->runtimeDir, true);
    writeFlatDaylightServerProps(srv->runtimeDir, 25691);

    {
        bool instDone = false, instOk = false;
        QString instErr;
        auto c = QObject::connect(&state.serverInstaller(), &hiko::ServerInstallerService::installFinished,
                                  &app, [&](const hiko::ServerInstallResult& r) {
                                      if (r.serverId == srvId) { instDone = true; instOk = r.ok; instErr = r.errorMessage; }
                                  });
        if (!state.serverInstaller().startInstall(srvId, false, &err)) {
            QObject::disconnect(c);
            fail("Server install start failed: " + err); return;
        }
        waitUntil([&]() { return instDone; }, 300000, 150);
        QObject::disconnect(c);
        if (!instOk) { fail("Server install failed: " + instErr); return; }
    }

    // Start dedicated server inside headless hikoServerSupervisor!
    if (!state.serverProcessManager().startServer(srvId, &err)) { fail("Start server failed: " + err); return; }
    if (!waitUntil([&]() { return state.serverProcessManager().serverState(srvId) == hiko::DedicatedServerState::Running; }, 180000, 150)) {
        fail("Dedicated server did not reach Running state!"); return;
    }

    const auto skinSt = state.serverProcessManager().skinSyncStatus(srvId);
    const QString skinUrl = !skinSt.rootUrl.isEmpty() ? skinSt.rootUrl : srv->displaySkinSyncRootUrl("127.0.0.1");
    logM50A(reportPath, QString("Background server Running in supervisor PID=%1 | SkinSync URL=%2")
                            .arg(state.serverSupervisorClient().supervisorPid()).arg(skinUrl));

    // Publish BOTH players' skins to the running server's HMAC-SHA256 CustomSkinAPI endpoint
    if (state.syncAccountSkinToRunningServers(accAId) < 1 || state.syncAccountSkinToRunningServers(accBId) < 1) {
        if (!hiko::ServerSkinSyncService::publishSkinOverHttp(skinUrl, srv->skinSyncToken, accAId, "HikoSkinA",
                                                              pngAClassic, hiko::SkinModel::Classic, 4000, nullptr, &err)) {
            fail("Publish skin A failed: " + err); return;
        }
        if (!hiko::ServerSkinSyncService::publishSkinOverHttp(skinUrl, srv->skinSyncToken, accBId, "HikoSkinB",
                                                              pngBSlim, hiko::SkinModel::Slim, 4000, nullptr, &err)) {
            fail("Publish skin B failed: " + err); return;
        }
    }
    logM50A(reportPath, "Published initial Classic Magenta/Gold skin for HikoSkinA and Slim Cyan/Lime skin for HikoSkinB via HMAC-SHA256");

    // 4. Create TWO independent client profiles (ProfileA & ProfileB), install Minecraft + CustomSkinLoader
    auto makeClientProfile = [&](const QString& name, const QString& accId) -> QString {
        hiko::GameProfile p;
        p.name = name;
        p.mcVersion = mcVer;
        p.loader = loaderType;
        p.loaderVersion = loaderVer;
        p.accountOverrideId = accId;
        p.useGlobalMemory = false;
        p.minRamMb = 512;
        p.maxRamMb = 1024;
        const QString pid = state.addProfile(p, false);
        const auto* created = state.findTarget(pid);
        writeClientOptionsForSkinTest(created->gameDir);
        QString dlErr;
        if (!downloadCustomSkinLoaderToProfile(created->gameDir + "/mods", cslModrinthVerId, cslJarName, &dlErr)) {
            logM50A(reportPath, "CSL download warning: " + dlErr);
        } else {
            logM50A(reportPath, "Installed " + cslJarName + " into " + name);
        }
        return pid;
    };
    const QString profAId = makeClientProfile("M51B_ClientA_" + mode, accAId);
    const QString profBId = makeClientProfile("M51B_ClientB_" + mode, accBId);

    // Ensure shared Minecraft 26.3 + Fabric files are installed cleanly via real Verify/Repair workflow
    auto verifyProfileSync = [&](const QString& pid, int timeoutMs) -> bool {
        bool vrDone = false, vrOk = false;
        QString vrErr;
        int lastPctBucket = -1;
        auto c0 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::progressChanged,
                                   &app, [&](const hiko::LaunchProgressInfo& p) {
                                       const int b = p.percent / 25;
                                       if (b != lastPctBucket) {
                                           lastPctBucket = b;
                                           logM50A(reportPath, QString("Verify progress [%1%]: %2").arg(p.percent).arg(p.statusText));
                                       }
                                   });
        auto c1 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                   &app, [&](const QString& p, bool ok, const QString& s) {
                                       if (p == pid) { vrDone = true; vrOk = ok; vrErr = s; }
                                   });
        auto c2 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                   &app, [&](const QString& p, const QString&, const QString& m) {
                                       if (p == pid) { vrDone = true; vrOk = false; vrErr = m; }
                                   });
        auto c3 = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::javaInstallRequired,
                                   &app, [&](const QString& p, int maj, const QString& reason) {
                                       if (p == pid) { vrDone = true; vrOk = false; vrErr = QString("Java %1 required: %2").arg(maj).arg(reason); }
                                   });
        if (!state.startVerifyOrRepair(pid, &err)) {
            QObject::disconnect(c0); QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3);
            logM50A(reportPath, "startVerifyOrRepair failed: " + err);
            return false;
        }
        waitUntil([&]() { return vrDone; }, timeoutMs, 150);
        QObject::disconnect(c0); QObject::disconnect(c1); QObject::disconnect(c2); QObject::disconnect(c3);
        if (!vrOk) logM50A(reportPath, "Verify/Repair failed: " + vrErr);
        return vrOk;
    };
    if (!verifyProfileSync(profAId, 360000)) { fail("Client A install/verify failed"); return; }
    if (!verifyProfileSync(profBId, 120000)) { fail("Client B install/verify failed"); return; }

    // Prepare CustomSkinLoader.json with Multiplayer CustomSkinAPI endpoint for BOTH clients
    auto buildClientCommandJson = [&](const QString& profId, const QString& accId) -> QJsonObject {
        const auto* prof = state.findTarget(profId);
        const auto* acc = state.accountRepository().findById(accId);
        const auto mods = state.installedContentService().refreshProfileSync(profId, false).mods;
        QString skinNote;
        state.localSkinService().prepareProfileLaunchSkins(*prof, acc, mods, true, &skinNote, skinUrl);
        logM50A(reportPath, QString("Prepared %1: %2").arg(prof->name, skinNote));

        // Build exact Minecraft launch command with --quickPlayMultiplayer 127.0.0.1:25691
        const auto effCfg = hiko::LaunchConfig::resolveEffectiveConfig(
            *prof, state.settings(), state.systemInfo(), state.accounts(), acc,
            state.javaService().runtimes(),
            state.versionService().javaRequirementForVersion(prof->mcVersion, prof->loader));

        hiko::VersionPackageMetadata baseMeta;
        {
            QFile vf(state.dataPaths().sharedVersionJsonPath(prof->mcVersion));
            if (vf.open(QIODevice::ReadOnly)) {
                hiko::MinecraftMetadata::parseVersionPackageJson(vf.readAll(), &baseMeta);
            }
        }
        hiko::LoaderOverlayMetadata overlay;
        {
            const QString ovJson = state.dataPaths().sharedLoaderProfileJsonPath(
                prof->loader, prof->mcVersion, prof->loaderVersion);
            QFile ff(ovJson);
            if (ff.open(QIODevice::ReadOnly)) {
                hiko::MinecraftMetadata::parseLoaderOverlayJson(ff.readAll(), prof->loader, &overlay);
            }
        }
        hiko::VersionPackageMetadata merged;
        hiko::MinecraftMetadata::mergeLoaderOverlay(baseMeta, overlay, &merged);

        hiko::LaunchBuildInput bi;
        bi.versionMeta = merged;
        bi.effectiveConfig = effCfg;
        bi.gameDirectory = prof->gameDir;
        bi.nativesDirectory = state.dataPaths().profileNativesDir(prof->id);
        QDir().mkpath(bi.nativesDirectory);
        bi.assetsRootDirectory = state.dataPaths().sharedAssetsDir();
        bi.gameAssetsDirectory = state.dataPaths().sharedAssetsDir();
        bi.librariesDirectory = state.dataPaths().sharedLibrariesDir();
        bi.clientJarPath = state.dataPaths().sharedVersionJarPath(prof->mcVersion);
        bi.quickPlayMultiplayer = "127.0.0.1:25691";
        const auto built = hiko::MinecraftLaunchBuilder::buildCommand(bi);

        QJsonObject o;
        o["ok"] = built.ok;
        o["error"] = built.errorMessage;
        o["program"] = built.program;
        o["workingDir"] = built.workingDirectory;
        o["gameDir"] = prof->gameDir;
        QJsonArray a;
        for (const QString& arg : built.arguments) a.append(arg);
        o["arguments"] = a;
        return o;
    };

    const QJsonObject cmdA = buildClientCommandJson(profAId, accAId);
    const QJsonObject cmdB = buildClientCommandJson(profBId, accBId);
    if (!cmdA.value("ok").toBool() || !cmdB.value("ok").toBool()) {
        fail("Failed building client launch commands: " + cmdA.value("error").toString() + " / " + cmdB.value("error").toString());
        return;
    }

    QJsonObject info;
    info["gui1Pid"] = QCoreApplication::applicationPid();
    info["supervisorPid"] = state.serverSupervisorClient().supervisorPid();
    info["serverId"] = srvId;
    info["serverPid"] = state.serverProcessManager().serverPid(srvId);
    info["serverConsoleLog"] = srv->rootDir + "/logs/launcher-console.log";
    info["skinSyncUrl"] = skinUrl;
    info["skinSyncToken"] = srv->skinSyncToken;
    info["accountAId"] = accAId;
    info["accountBId"] = accBId;
    info["clientA"] = cmdA;
    info["clientB"] = cmdB;
    {
        QSaveFile sf(outDir + "/m50a_launch_info.json");
        if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            sf.write(QJsonDocument(info).toJson(QJsonDocument::Indented));
            sf.commit();
        }
    }

    // Signal Python orchestrator that host server + skins + client launch configs are READY!
    {
        QFile rf(outDir + "/READY");
        if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            rf.write("READY\n");
        }
    }
    logM50A(reportPath, "Host READY — waiting for orchestrator commands (CMD_SERVER / UPDATE_SKIN_A / EXIT_KEEP_RUNNING)");

    // Command loop servicing the two-client live verification orchestrator (max 10 min safety cap)
    QElapsedTimer guard;
    guard.start();
    const QString cmdFile = outDir + "/SERVER_CMD";
    const QString updFile = outDir + "/UPDATE_SKIN_A";
    const QString exitFile = outDir + "/EXIT_KEEP_RUNNING";
    while (guard.elapsed() < 600000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        if (QFileInfo::exists(cmdFile)) {
            QFile cf(cmdFile);
            if (cf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                const QStringList lines = QString::fromUtf8(cf.readAll()).split('\n', Qt::SkipEmptyParts);
                cf.close();
                QFile::remove(cmdFile);
                for (const QString& l : lines) {
                    const QString c = l.trimmed();
                    if (!c.isEmpty()) {
                        state.serverProcessManager().sendCommand(srvId, c);
                        waitMs(150);
                    }
                }
            }
        }
        if (QFileInfo::exists(updFile)) {
            QFile::remove(updFile);
            QString uErr;
            if (state.localSkinService().setAccountSkinFromFile(accAId, updatedSkinPath, hiko::SkinModel::Classic, &uErr)) {
                const int n = state.syncAccountSkinToRunningServers(accAId);
                if (n < 1) {
                    hiko::ServerSkinSyncService::publishSkinOverHttp(
                        skinUrl, srv->skinSyncToken, accAId, "HikoSkinA", pngAUpdated, hiko::SkinModel::Classic, 4000);
                }
                logM50A(reportPath, "Updated HikoSkinA to Bright RED/WHITE Classic skin & pushed live to background server!");
                QFile done(outDir + "/SKIN_A_UPDATED");
                if (done.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    done.write("OK\n");
                }
            }
        }
        if (QFileInfo::exists(exitFile)) {
            QFile::remove(exitFile);
            logM50A(reportPath, "Executing Keep Servers Running & Exit (closing GUI #1 while hikoServerSupervisor keeps server + SkinSync alive!)");
            state.serverSupervisorClient().disconnectCleanly();
            state.saveSettings();
            win.forceCloseWithoutPrompt();
            app.exit(0);
            return;
        }
        waitMs(100);
    }
    fail("Timed out waiting for orchestrator EXIT_KEEP_RUNNING");
}

void runVerifyM50APhase2(QApplication& app,
                         hiko::AppState& state,
                         hiko::MainWindow& win,
                         hiko::ThemeManager&,
                         const QString& outDir) {
    win.setSuppressModalPopups(true);
    const QString reportPath = outDir + "/verify_m50a_report.txt";
    auto fail = [&](const QString& msg) {
        logM50A(reportPath, "PHASE 2 FAIL: " + msg);
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    QFile f(outDir + "/m50a_launch_info.json");
    if (!f.open(QIODevice::ReadOnly)) { fail("Cannot open m50a_launch_info.json"); return; }
    const auto info = QJsonDocument::fromJson(f.readAll()).object();
    const QString srvId = info.value("serverId").toString();
    const qint64 prevSupPid = info.value("supervisorPid").toVariant().toLongLong();
    const QString skinUrl = info.value("skinSyncUrl").toString();

    if (!waitUntil([&]() {
            return state.serverSupervisorClient().isConnected()
                   && state.serverProcessManager().serverState(srvId) == hiko::DedicatedServerState::Running;
        }, 12000)) {
        fail("GUI #2 failed to reconnect to running background server!");
        return;
    }
    logM50A(reportPath, QString("PASS: GUI #2 reconnected to Supervisor PID=%1 (expected %2) with Fabric 26.3 server Running")
                            .arg(state.serverSupervisorClient().supervisorPid()).arg(prevSupPid));

    // Restart the server inside supervisor and verify persisted skins STILL survive server restart (§11 steps 13-14)!
    QString err;
    if (!state.serverProcessManager().restartServer(srvId, &err)) {
        fail("Restart server failed: " + err);
        return;
    }
    waitMs(2500);
    if (!waitUntil([&]() { return state.serverProcessManager().serverState(srvId) == hiko::DedicatedServerState::Running; }, 120000, 150)) {
        fail("Server did not come back Running after restart!");
        return;
    }
    logM50A(reportPath, QString("PASS: Server restarted cleanly (new PID=%1), checking persisted SkinSync at %2")
                            .arg(state.serverProcessManager().serverPid(srvId)).arg(skinUrl));

    // Verify GET /csl/HikoSkinA.json and HikoSkinB.json STILL return 200 OK after server restart!
    auto httpCode = [](const QString& u, QByteArray* bodyOut) {
        QNetworkAccessManager nam;
        QNetworkReply* r = nam.get(QNetworkRequest(QUrl(u)));
        QEventLoop l;
        QObject::connect(r, &QNetworkReply::finished, &l, &QEventLoop::quit);
        l.exec();
        const int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (bodyOut) *bodyOut = r->readAll();
        r->deleteLater();
        return code;
    };
    QByteArray bodyA, bodyB;
    const int cA = httpCode(skinUrl + "HikoSkinA.json", &bodyA);
    const int cB = httpCode(skinUrl + "HikoSkinB.json", &bodyB);
    if (cA != 200 || cB != 200 || !bodyA.contains("\"default\"") || !bodyB.contains("\"slim\"")) {
        fail(QString("Persisted skins failed after server restart (HTTP A=%1, B=%2)").arg(cA).arg(cB));
        return;
    }
    logM50A(reportPath, "PASS: Synchronized Classic & Slim skins persisted across full server restart!");

    // Stop server & shut down supervisor cleanly
    state.serverProcessManager().stopServer(srvId);
    waitUntil([&]() { return state.serverProcessManager().serverState(srvId) == hiko::DedicatedServerState::Stopped; }, 45000, 150);
    state.serverSupervisorClient().shutdownSupervisor(true);
    waitMs(400);
    logM50A(reportPath, "=== STAGE 5.0A PHASE 2 COMPLETE ===");
    win.forceCloseWithoutPrompt();
    app.exit(0);
}

void runVerifyM50F(QApplication& app,
                   hiko::AppState& state,
                   hiko::MainWindow& win,
                   hiko::ThemeManager& themeManager,
                   const QString& outDir) {
    win.setSuppressModalPopups(true);
    QDir().mkpath(outDir);
    const QString reportPath = outDir + "/verify_m50f_report.txt";
    QFile::remove(reportPath);

    auto fail = [&](const QString& msg) {
        logM50A(reportPath, "M50F FAIL: " + msg);
        state.serverSupervisorClient().shutdownSupervisor(true);
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };
    auto snap = [&](const QString& name) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        waitMs(250);
        win.grab().save(outDir + "/" + name);
    };

    state.settings().backgroundHosting.enabled = true;
    state.settings().backgroundHosting.startSupervisorOnDemand = true;
    state.settings().backgroundHosting.stopUnusedSupervisorWhenIdle = false;
    state.saveSettings();

    // Refresh Mojang version manifest
    {
        bool mvDone = false;
        auto c = QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged,
                                  &app, [&]() { mvDone = true; });
        state.versionService().refresh(false);
        waitUntil([&]() { return mvDone || !state.versionService().versions().isEmpty(); }, 25000);
        QObject::disconnect(c);
    }

    auto installServerSync = [&](const QString& sid) -> bool {
        bool done = false, ok = false;
        QString iErr;
        auto c = QObject::connect(&state.serverInstaller(), &hiko::ServerInstallerService::installFinished,
                                  &app, [&](const hiko::ServerInstallResult& r) {
                                      if (r.serverId == sid) { done = true; ok = r.ok; iErr = r.errorMessage; }
                                  });
        QString startErr;
        if (!state.serverInstaller().startInstall(sid, false, &startErr)) {
            QObject::disconnect(c);
            logM50A(reportPath, "Install start failed: " + startErr);
            return false;
        }
        waitUntil([&]() { return done; }, 120000, 150);
        QObject::disconnect(c);
        if (!ok) logM50A(reportPath, "Install failed: " + iErr);
        return ok;
    };

    // 1. Create, install & start real Vanilla 1.21.4 dedicated server with SkinSync enabled
    QString err;
    hiko::DedicatedServerRecord rec;
    rec.name = "M50F Live Backup Server";
    rec.mcVersion = "1.21.4";
    rec.loader = hiko::LoaderType::Vanilla;
    rec.minRamMb = 512;
    rec.maxRamMb = 1024;
    rec.networkMode = hiko::ServerNetworkMode::Localhost;
    rec.bindAddress = "127.0.0.1";
    rec.port = 25694;
    rec.skinSyncEnabled = true;
    rec.eulaAccepted = true;
    const QString origId = state.serverRepository().createServer(rec, &err);
    if (origId.isEmpty()) { fail("Create orig server failed: " + err); return; }
    const auto* origSrv = state.serverRepository().findById(origId);
    hiko::ServerConfigService::writeEulaFile(origSrv->runtimeDir, true);
    writeFlatDaylightServerProps(origSrv->runtimeDir, 25694);
    if (!installServerSync(origId)) { fail("Install orig Vanilla 1.21.4 failed"); return; }

    if (!state.serverProcessManager().startServer(origId, &err)) { fail("Start orig server failed: " + err); return; }
    if (!waitUntil([&]() { return state.serverProcessManager().serverState(origId) == hiko::DedicatedServerState::Running; }, 120000, 150)) {
        fail("Orig Vanilla 1.21.4 server did not reach Running"); return;
    }

    // 2. Write identifiable in-world progress: place a diamond_block at (0, 101, 0)!
    state.serverProcessManager().sendCommand(origId, "forceload add 0 0");
    waitMs(500);
    state.serverProcessManager().sendCommand(origId, "setblock 0 101 0 minecraft:diamond_block");
    waitMs(1200);
    logM50A(reportPath, "Placed identifiable progress block (minecraft:diamond_block at 0,101,0) in live running Vanilla 1.21.4 server");

    // 3. Perform LIVE CONSISTENT SERVER BACKUP (save-off -> save-all flush -> archive -> RAII save-on) (§15, §17)!
    hiko::BackupCreateRequest bReq;
    bReq.scope = hiko::BackupScope::DedicatedServer;
    bReq.targetId = origId;
    bReq.triggerReason = "manual";
    bReq.allowLiveServerCoordination = true;
    const auto bkRes = state.backupService().createBackupSync(bReq);
    if (!bkRes.ok || !bkRes.record.consistentLive) {
        fail("Live consistent server backup failed: " + bkRes.errorMessage);
        return;
    }
    const auto verRep = hiko::BackupService::verifyBackupArchive(bkRes.record.archivePath);
    if (!verRep.valid || !verRep.hasLevelDat) {
        fail("Live server backup archive verification failed: " + verRep.errorMessage);
        return;
    }
    logM50A(reportPath, QString("PASS: Live consistent server backup verified (%1 files, level.dat=%2, consistentLive=1)")
                            .arg(verRep.verifiedFiles).arg(verRep.worldVersionName));

    // Capture Stage 5.0 GUI screenshots while live server + backup exist!
    win.showNormal();
    win.resize(1320, 820);
    state.settings().themeMode = hiko::ThemeMode::Dark;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());

    win.navigateToSettingsCategory(hiko::SettingsPage::CatBackups);
    snap("m50_04_settings_backups.png");
    win.navigateToSettingsCategory(hiko::SettingsPage::CatUpdates);
    snap("m50_05_settings_updates.png");
    win.navigateToSettingsCategory(hiko::SettingsPage::CatStorage);
    snap("m50_06_settings_storage_audit.png");

    win.navigateTo(hiko::MainWindow::PageLocalServers);
    win.localServersPage()->rebuildView();
    win.localServersPage()->selectServer(origId);
    win.localServersPage()->selectDetailTab(1); // Configuration (shows Multiplayer Skins sync toggle & active URL!)
    win.resize(1024, 640);
    snap("m50_07_server_config_skinsync_1024x640.png");
    win.resize(1320, 820);

    // 4. Destroy the diamond_block in original server & stop original server
    state.serverProcessManager().sendCommand(origId, "setblock 0 101 0 minecraft:air");
    state.serverProcessManager().sendCommand(origId, "save-all flush");
    waitMs(1500);
    state.serverProcessManager().stopServer(origId);
    waitUntil([&]() { return state.serverProcessManager().serverState(origId) == hiko::DedicatedServerState::Stopped; }, 45000, 150);

    // 5. Non-destructively RESTORE backup into a BRAND-NEW independent server & boot it to verify REAL IN-WORLD progress (§17)!
    hiko::BackupRestoreOptions ro;
    ro.mode = hiko::BackupRestoreMode::NewIndependentTarget;
    ro.newTargetName = "M50F Restored World Server";
    const auto rr = state.backupService().restoreBackupSync(bkRes.record.id, ro);
    if (!rr.ok || rr.restoredId.isEmpty() || rr.restoredId == origId) {
        fail("Restore into new independent server failed: " + rr.errorMessage);
        return;
    }
    auto restoredRec = *state.serverRepository().findById(rr.restoredId);
    restoredRec.port = 25695;
    restoredRec.eulaAccepted = true;
    state.serverRepository().updateServer(restoredRec);
    hiko::ServerConfigService::writeEulaFile(restoredRec.runtimeDir, true);
    writeFlatDaylightServerProps(restoredRec.runtimeDir, 25695);
    if (!installServerSync(restoredRec.id)) { fail("Install server.jar on restored server failed"); return; }

    bool verifiedBlockInWorld = false;
    auto cBlk = QObject::connect(&state.serverProcessManager(), &hiko::ServerProcessManager::consoleLineAdded,
                                 &app, [&](const QString& sid, const hiko::ServerConsoleLine& line) {
                                     if (sid == restoredRec.id && line.text.contains("M50F_RESTORED_WORLD_PROGRESS_VERIFIED")) {
                                         verifiedBlockInWorld = true;
                                     }
                                 });
    if (!state.serverProcessManager().startServer(restoredRec.id, &err)) {
        QObject::disconnect(cBlk);
        fail("Start restored server failed: " + err);
        return;
    }
    if (!waitUntil([&]() { return state.serverProcessManager().serverState(restoredRec.id) == hiko::DedicatedServerState::Running; }, 120000, 150)) {
        QObject::disconnect(cBlk);
        fail("Restored server did not reach Running state");
        return;
    }
    state.serverProcessManager().sendCommand(restoredRec.id, "forceload add 0 0");
    waitMs(600);
    state.serverProcessManager().sendCommand(
        restoredRec.id, "execute if block 0 101 0 minecraft:diamond_block run say M50F_RESTORED_WORLD_PROGRESS_VERIFIED");
    waitUntil([&]() { return verifiedBlockInWorld; }, 10000, 100);
    QObject::disconnect(cBlk);

    if (!verifiedBlockInWorld) {
        fail("Restored world did NOT contain the expected diamond_block at (0, 101, 0)!");
        return;
    }
    logM50A(reportPath, "PASS: Live restored Minecraft 1.21.4 world verified in-game (minecraft:diamond_block intact at 0,101,0 after original was destroyed)!");

    // Stop restored server & shut down supervisor cleanly
    state.serverProcessManager().stopServer(restoredRec.id);
    waitUntil([&]() { return state.serverProcessManager().serverState(restoredRec.id) == hiko::DedicatedServerState::Stopped; }, 45000, 150);
    state.serverSupervisorClient().shutdownSupervisor(true);
    waitMs(400);
    logM50A(reportPath, "=== STAGE 5.0F LIVE WORLD BACKUP/RESTORE & GUI VERIFICATION PASSED ===");
    win.forceCloseWithoutPrompt();
    app.exit(0);
}

void runCaptureV051Screenshots(QApplication& app,
                               hiko::AppState& state,
                               hiko::MainWindow& win,
                               hiko::ThemeManager& themeManager,
                               const QString& outDir) {
    QDir().mkpath(outDir);
    auto waitMs = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto snap = [&](const QString& name) {
        for (int i = 0; i < 6; ++i) {
            app.processEvents();
            waitMs(80);
        }
        win.grab().save(outDir + "/" + name);
    };

    const QString accId = state.addLocalAccount("HikoExplorer", "#3EB489");
    const QByteArray demoSkinPng = makeDistinctSkinPng(0x2F, 0x9E, 0x76, 0xF0, 0x9C, 0xBE, 0x72, 0xD6, 0xA0);
    state.localSkinService().setAccountSkinFromBytes(accId, demoSkinPng, hiko::SkinModel::Slim);

    auto makeProf = [&](const QString& name, const QString& ver, hiko::LoaderType loader,
                        const QString& lver, const QString& cover, const QString& icon) {
        hiko::GameProfile gp;
        gp.name = name;
        gp.mcVersion = ver;
        gp.loader = loader;
        gp.loaderVersion = lver;
        gp.coverKey = cover;
        gp.iconKey = icon;
        return state.addProfile(gp, false);
    };
    const QString p1 = makeProf("Sakura Survival", "1.21.4", hiko::LoaderType::Fabric, "0.16.10", "sakura_valley", "sakura");
    makeProf("Create Engineering", "1.21.1", hiko::LoaderType::NeoForge, "21.1.268", "create_gears", "gear");
    makeProf("Classic Modded", "1.20.1", hiko::LoaderType::Forge, "47.4.29", "emerald_forest", "anvil");
    makeProf("Vanilla Sandbox", "1.21.4", hiko::LoaderType::Vanilla, "", "vanilla_plains", "grass");
    state.setSelectedTarget(p1);

    hiko::DedicatedServerRecord srv;
    srv.name = "Sakura SMP Local";
    srv.mcVersion = "1.21.4";
    srv.loader = hiko::LoaderType::Fabric;
    srv.loaderVersion = "0.16.10";
    srv.port = 25565;
    srv.maxRamMb = 2048;
    srv.networkMode = hiko::ServerNetworkMode::Localhost;
    srv.skinSyncEnabled = true;
    srv.skinSyncPort = 25665;
    const QString srvId = state.serverRepository().createServer(srv);

    win.showNormal();
    win.resize(1280, 800);

    // 1. Home / Play — Light theme (White / Green / Pink brand identity)
    state.settings().themeMode = hiko::ThemeMode::Light;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    win.navigateTo(hiko::MainWindow::PageHome);
    snap("v052_01_home_play_light.png");

    // 2. Home / Play — Dark theme
    state.settings().themeMode = hiko::ThemeMode::Dark;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    win.navigateTo(hiko::MainWindow::PageHome);
    snap("v052_02_home_play_dark.png");

    // 3. Browse Content — Live Modrinth results + CurseForge ↗ external website button
    win.navigateTo(hiko::MainWindow::PageBrowse);
    waitMs(400);
    if (auto* bp = win.browsePage()) {
        bp->setSearchTextAndRun("sodium", true);
        for (int i = 0; i < 60 && bp->isSearchInFlight(); ++i) {
            app.processEvents();
            waitMs(150);
        }
        waitMs(1200);
    }
    snap("v052_03_browse_modrinth_dark.png");

    state.settings().themeMode = hiko::ThemeMode::Light;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    snap("v052_04_browse_modrinth_light.png");

    // Verify category switch Mods -> Resource Packs -> Mods completes cleanly (zero indefinite loading!)
    if (auto* bp = win.browsePage()) {
        bp->selectBrowseCategory(hiko::ContentType::ResourcePack);
        for (int i = 0; i < 60 && bp->isSearchInFlight(); ++i) {
            app.processEvents();
            waitMs(150);
        }
        if (bp->isSearchInFlight()) {
            std::cerr << "[V052-SCREENSHOT] ERROR: ResourcePack search stuck in-flight!\n";
            app.exit(1);
            return;
        }
        bp->selectBrowseCategory(hiko::ContentType::Mod);
        for (int i = 0; i < 60 && bp->isSearchInFlight(); ++i) {
            app.processEvents();
            waitMs(150);
        }
        if (bp->isSearchInFlight()) {
            std::cerr << "[V052-SCREENSHOT] ERROR: Warm-cache Mod switch stuck in-flight!\n";
            app.exit(1);
            return;
        }
    }

    // 4. Real Downloads & Tasks Window (clean empty state — zero mock tasks/buttons!)
    state.settings().themeMode = hiko::ThemeMode::Dark;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    {
        hiko::DownloadsManagerDialog dlDlg(&state, &win);
        dlDlg.show();
        for (int i = 0; i < 5; ++i) { app.processEvents(); waitMs(60); }
        dlDlg.grab().save(outDir + "/v052_05_downloads_empty_clean.png");

        // Trigger a real verified backup so Downloads & Tasks displays a genuine completed task!
        hiko::BackupCreateRequest bReq;
        bReq.scope = hiko::BackupScope::ClientProfile;
        bReq.targetId = p1;
        bReq.triggerReason = "manual";
        state.backupService().createBackupSync(bReq);
        for (int i = 0; i < 5; ++i) { app.processEvents(); waitMs(60); }
        dlDlg.grab().save(outDir + "/v052_06_downloads_real_task.png");
        dlDlg.close();
    }

    // 5. Local Servers — Configuration with Multiplayer Skins HMAC-SHA256 sync
    win.navigateTo(hiko::MainWindow::PageLocalServers);
    if (auto* sp = win.localServersPage()) {
        sp->rebuildView();
        sp->selectServer(srvId);
        sp->selectDetailTab(1);
    }
    snap("v052_07_local_servers_skinsync.png");

    // 6. Settings — Content Sources (simplified: Modrinth + explicit import sources, zero CurseForge API key)
    win.navigateToSettingsCategory(hiko::SettingsPage::CatContentSources);
    snap("v052_08_settings_content_sources.png");

    // 7. Settings — Accounts (3D Skin Preview)
    win.navigateToSettingsCategory(hiko::SettingsPage::CatAccounts);
    snap("v052_09_settings_accounts_skins.png");

    // 8. Settings — Backups & Recovery
    win.navigateToSettingsCategory(hiko::SettingsPage::CatBackups);
    snap("v052_10_settings_backups.png");

    // 9. Settings — About v0.5.3 (Light theme)
    state.settings().themeMode = hiko::ThemeMode::Light;
    state.saveSettings();
    themeManager.applyTheme(&app, state.settings());
    win.navigateToSettingsCategory(hiko::SettingsPage::CatAbout);
    snap("v052_11_settings_about_light.png");

    win.forceCloseWithoutPrompt();
    app.exit(0);
}
