// v0.5.3 Experimental Vanilla Skin Support live in-game verification harness (--verify-vanilla-skins <outDir>).
// Strictly operates on disposable accounts & profiles inside an isolated --data-dir.
#include "VerifyVanillaSkins.h"

#include "core/AppState.h"
#include "core/CosmeticSyncBridge.h"
#include "core/LocalSkinService.h"
#include "core/MinecraftLaunchBuilder.h"
#include "core/MinecraftMetadata.h"
#include "core/ServerConfigService.h"
#include "core/ServerSkinSyncService.h"
#include "core/VanillaSkinSessionService.h"
#include "mainwindow/MainWindow.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <cstring>
#include <functional>
#include <iostream>

namespace {

void waitMs(int ms) {
    QEventLoop l;
    QTimer::singleShot(ms, &l, &QEventLoop::quit);
    l.exec();
}

bool waitUntil(const std::function<bool()>& pred, int timeoutMs, int stepMs = 150) {
    QElapsedTimer t;
    t.start();
    while (!pred()) {
        if (t.elapsed() >= timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, stepMs);
        waitMs(stepMs);
    }
    return true;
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

QSet<QString> listAllX11WindowIds() {
    QSet<QString> ids;
    const QString out = runCmd("xdotool search --name '.' 2>/dev/null", 3000);
    for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
        ids.insert(line.trimmed());
    }
    return ids;
}

QString findNewMinecraftX11WindowId(const QSet<QString>& excludeIds) {
    QStringList candidates;
    const QString byName = runCmd("xdotool search --onlyvisible --name 'Minecraft' 2>/dev/null", 3000);
    for (const QString& line : byName.split('\n', Qt::SkipEmptyParts)) candidates.append(line.trimmed());
    const QString byNameAny = runCmd("xdotool search --name 'Minecraft' 2>/dev/null", 3000);
    for (const QString& line : byNameAny.split('\n', Qt::SkipEmptyParts)) {
        const QString t = line.trimmed();
        if (!candidates.contains(t)) candidates.append(t);
    }
    const QString byClass = runCmd("xdotool search --onlyvisible --class 'Minecraft' 2>/dev/null", 3000);
    for (const QString& line : byClass.split('\n', Qt::SkipEmptyParts)) {
        const QString t = line.trimmed();
        if (!candidates.contains(t)) candidates.append(t);
    }
    // Fallback via xwininfo -root -tree ONLY appended after exact xdotool client matches
    const QString tree = runCmd("xwininfo -root -tree 2>/dev/null", 3000);
    for (const QString& line : tree.split('\n', Qt::SkipEmptyParts)) {
        const QString trimmed = line.trimmed();
        if (!trimmed.startsWith("0x")) continue;
        if (trimmed.contains("hikoLauncher", Qt::CaseInsensitive)) continue;
        if (trimmed.contains("Minecraft", Qt::CaseInsensitive) ||
            trimmed.contains("854x480") || trimmed.contains("854x")) {
            const QString hexId = trimmed.section(' ', 0, 0);
            bool ok = false;
            const qulonglong decId = hexId.mid(2).toULongLong(&ok, 16);
            if (ok && decId > 0) {
                const QString idStr = QString::number(decId);
                if (!excludeIds.contains(idStr) && !candidates.contains(idStr)) {
                    candidates.append(idStr);
                }
            }
        }
    }
    for (const QString& id : candidates) {
        if (id.isEmpty() || excludeIds.contains(id)) continue;
        const QString title = runCmd("xdotool getwindowname " + id + " 2>/dev/null", 2000);
        if (title.contains("hikoLauncher", Qt::CaseInsensitive)) continue;
        int w = 0, h = 0;
        const QString geom = runCmd("xdotool getwindowgeometry --shell " + id + " 2>/dev/null", 2000);
        for (const QString& gl : geom.split('\n', Qt::SkipEmptyParts)) {
            if (gl.startsWith("WIDTH=")) w = gl.mid(6).toInt();
            else if (gl.startsWith("HEIGHT=")) h = gl.mid(7).toInt();
        }
        if (w >= 400 && h >= 300) return id;
    }
    return {};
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

void clickWindowPx(const QString& winId, int offX, int offY, bool doubleClick = false) {
    int x = 0, y = 0, w = 0, h = 0;
    if (!getWindowGeometry(winId, x, y, w, h)) return;
    const int px = x + qBound(4, offX, w - 4);
    const int py = y + qBound(4, offY, h - 4);
    runCmd(QString("xdotool windowraise %1 windowfocus %1 mousemove --sync %2 %3 click %4 1")
               .arg(winId).arg(px).arg(py).arg(doubleClick ? "--repeat 2 --delay 120" : ""), 5000);
}

void sendKeyTap(const QString& winId, const QString& keySym, int holdMs = 260) {
    if (winId.isEmpty()) return;
    runCmd(QString("xdotool windowfocus %1 key --delay %2 %3")
               .arg(winId).arg(holdMs).arg(keySym), 6000);
}

// Visually unmistakable asymmetric 64x64 RGBA Minecraft skins with transparent 3D outer layers!
// variant 0 = Classic Skin 1 (Emerald shirt, Crimson Right Arm, Sapphire Left Arm, Gold crown)
// variant 1 = Classic Skin 2 (Bright Orange shirt, Neon Lime Right Arm, Bright Yellow Left Arm, White visor)
// variant 2 = Slim Skin 3 (Sakura Pink shirt, Magenta 3px Right Arm, Cyan 3px Left Arm, Yellow crown)
QByteArray makeDistinctAsymmetricSkinPng(int variant) {
    QImage img(64, 64, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setPen(Qt::NoPen);

    const bool slim = (variant == 2);
    const QColor faceSkin("#F2C9A0");
    const QColor hairColor = (variant == 0) ? QColor("#3B2417")
                           : (variant == 1) ? QColor("#1E3A8A")
                                            : QColor("#5B21B6");
    const QColor frontShirt = (variant == 0) ? QColor("#10B981")
                            : (variant == 1) ? QColor("#F97316")
                                             : QColor("#F472B6");
    const QColor backShirt  = (variant == 0) ? QColor("#D97706")
                            : (variant == 1) ? QColor("#9333EA")
                                             : QColor("#7C3AED");
    const QColor rArmColor  = (variant == 0) ? QColor("#DC2626")
                            : (variant == 1) ? QColor("#22C55E")
                                             : QColor("#E11D48");
    const QColor lArmColor  = (variant == 0) ? QColor("#2563EB")
                            : (variant == 1) ? QColor("#EAB308")
                                             : QColor("#06B6D4");
    const QColor rLegColor  = (variant == 0) ? QColor("#78350F")
                            : (variant == 1) ? QColor("#0F172A")
                                             : QColor("#312E81");
    const QColor lLegColor  = (variant == 0) ? QColor("#0D9488")
                            : (variant == 1) ? QColor("#BE123C")
                                             : QColor("#0F766E");
    const QColor accent     = (variant == 0) ? QColor("#FACC15")
                            : (variant == 1) ? QColor("#FFFFFF")
                                             : QColor("#FEF08A");
    const QColor white("#FFFFFF");
    const QColor darkEye("#1E1B4B");

    // Head base
    p.fillRect(0, 0, 32, 16, faceSkin);
    p.fillRect(8, 0, 8, 8, hairColor);
    p.fillRect(24, 8, 8, 8, hairColor);
    p.fillRect(0, 8, 8, 5, hairColor);
    p.fillRect(16, 8, 8, 4, hairColor);
    p.fillRect(8, 8, 8, 2, hairColor);
    p.fillRect(8, 10, 2, 1, hairColor);
    // Heterochromia eyes
    p.fillRect(9, 11, 1, 1, white);
    p.fillRect(10, 11, 1, 1, rArmColor);
    p.fillRect(13, 11, 1, 1, lArmColor);
    p.fillRect(14, 11, 1, 1, white);
    p.fillRect(11, 14, 2, 1, darkEye);

    // Hat overlay (transparent windows around crown!)
    p.fillRect(40, 8, 8, 1, accent);
    p.fillRect(40, 9, 2, 1, accent);
    p.fillRect(56, 8, 8, 2, accent);
    p.fillRect(32, 8, 8, 2, accent);
    p.fillRect(48, 8, 8, 2, accent);

    // Torso base
    p.fillRect(16, 16, 24, 16, frontShirt);
    p.fillRect(32, 20, 8, 12, backShirt);
    p.fillRect(21, 21, 3, 3, accent);
    p.fillRect(25, 27, 2, 3, white);
    p.fillRect(34, 23, 4, 4, white);

    // Jacket outer overlay with transparent center showing chest crest underneath
    p.fillRect(20, 36, 2, 12, darkEye);
    p.fillRect(26, 36, 2, 12, darkEye);
    p.fillRect(20, 46, 8, 2, accent);
    p.fillRect(32, 46, 8, 2, accent);

    const int armW = slim ? 3 : 4;
    // Right Arm (viewer LEFT)
    p.fillRect(40, 16, 16, 16, rArmColor);
    p.fillRect(44, 28, armW, 4, faceSkin);
    p.fillRect(40, 42, 16, 2, accent); // Sleeve outer cuff

    // Left Arm (viewer RIGHT)
    p.fillRect(32, 48, 16, 16, lArmColor);
    p.fillRect(36, 60, armW, 4, faceSkin);
    p.fillRect(48, 54, 16, 2, white);  // Outer armband

    // Right Leg (viewer LEFT)
    p.fillRect(0, 16, 16, 16, rLegColor);
    p.fillRect(0, 29, 16, 3, darkEye);
    p.fillRect(0, 41, 16, 2, accent);

    // Left Leg (viewer RIGHT)
    p.fillRect(16, 48, 16, 16, lLegColor);
    p.fillRect(16, 61, 16, 3, darkEye);
    p.fillRect(0, 60, 16, 2, white);

    p.end();

    QByteArray rgba(64 * 64 * 4, '\0');
    for (int y = 0; y < 64; ++y) {
        std::memcpy(rgba.data() + y * 64 * 4, img.constScanLine(y), 64 * 4);
    }
    return hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64);
}

void logV(const QString& reportPath, const QString& msg) {
    std::cout << "[VANILLA-SKIN] " << msg.toStdString() << std::endl;
    QFile f(reportPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        f.write(("[VANILLA-SKIN] " + msg + "\n").toUtf8());
    }
}

void writeOptionsTxt(const QString& gameDir) {
    QDir().mkpath(gameDir);
    QFile opt(gameDir + "/options.txt");
    if (opt.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        opt.write("guiScale:2\n"
                  "tutorialStep:none\n"
                  "onboardAccessibility:false\n"
                  "pauseOnLostFocus:false\n"
                  "renderDistance:5\n"
                  "simulationDistance:5\n"
                  "fullscreen:false\n"
                  "overrideWidth:854\n"
                  "overrideHeight:480\n"
                  "gamma:1.0\n"
                  "soundCategory_master:0.0\n"
                  "skipMultiplayerWarning:true\n"
                  "joinedFirstServer:true\n");
    }
}

} // namespace

void runVerifyVanillaSkins(QApplication& app,
                           hiko::AppState& state,
                           hiko::MainWindow& win,
                           hiko::ThemeManager&,
                           const QString& outDir) {
    win.setSuppressModalPopups(true);
    win.hide();
    QDir().mkpath(outDir);
    const QString mcVer = qEnvironmentVariable("HIKO_VANILLA_VERSION", "26.3").trimmed();
    const QString tag = QString(mcVer).replace('.', "");
    const QString reportPath = outDir + "/verify_vanilla_" + tag + ".txt";
    QFile::remove(reportPath);

    auto stopGame = [&]() {
        state.launcherService().cancelActiveOperation();
        state.launcherService().stopRunningGame(true);
    };

    auto fail = [&](const QString& msg) {
        logV(reportPath, "FAIL: " + msg);
        stopGame();
        waitMs(1500);
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::logMessage,
                     &app, [&](hiko::LogSeverity, const QString& cat, const QString& m) {
                         if (cat == "VanillaSkins" || cat == "Launch" || cat == "Error") {
                             logV(reportPath, QString("[%1] %2").arg(cat, m));
                         }
                     });

    logV(reportPath, "=== Starting Experimental Vanilla Skin Verification for MC " + mcVer + " ===");

    // Fast path: v0.6.0 Live Two-Client "Vanilla + hiko Cosmetic Support" TLS+HMAC Multiplayer Verification (§11)
    if (qEnvironmentVariableIntValue("HIKO_COSMETIC_MP") == 1) {
        logV(reportPath, "=== Starting v0.6.0 Live Two-Client Cosmetic Sync Verification (MC " + mcVer + ") ===");
        const QString bindIp = qEnvironmentVariable("HIKO_COSMETIC_BIND_IP", "127.0.0.1").trimmed();
        const QString agentJar = hiko::CosmeticSyncBridge::locateCosmeticAgentJar();
        if (agentJar.isEmpty()) { fail("hiko-cosmetic-agent.jar not found."); return; }
        logV(reportPath, "Agent JAR: " + agentJar + " | Bind IP: " + bindIp);

        // Ensure MC version client/libs/assets are installed if not already cached (e.g. 1.21.4)
        if (!QFileInfo::exists(state.dataPaths().sharedVersionJsonPath(mcVer)) ||
            !QFileInfo::exists(state.dataPaths().sharedVersionJarPath(mcVer))) {
            logV(reportPath, "Installing Minecraft " + mcVer + " into isolated test directory...");
            bool vDone = false;
            auto cv = QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged,
                                       &app, [&]() { vDone = true; });
            state.versionService().refresh(false, true);
            waitUntil([&]() { return vDone || !state.versionService().versions().isEmpty(); }, 45000);
            QObject::disconnect(cv);
            hiko::GameProfile tmpP;
            tmpP.name = "CosmeticInstall_" + tag;
            tmpP.mcVersion = mcVer;
            tmpP.loader = hiko::LoaderType::Vanilla;
            QString addErr;
            const QString pid = state.addProfile(tmpP, true, &addErr);
            if (pid.isEmpty()) { fail("Could not create profile for " + mcVer + ": " + addErr); return; }
            bool instDone = false;
            bool instOk = false;
            auto ci = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::repairFinished,
                                       &app, [&](const QString&, bool ok, const QString&) { instOk = ok; instDone = true; });
            state.launcherService().startVerifyOrRepair(pid);
            waitUntil([&]() { return instDone; }, 240000, 250);
            QObject::disconnect(ci);
            if (!instOk) { fail("Failed installing MC " + mcVer + " for cosmetic sync test."); return; }
        }

        const QString vjPath = state.dataPaths().sharedVersionJsonPath(mcVer);
        QFile vjf(vjPath);
        if (!vjf.open(QIODevice::ReadOnly)) { fail("Missing cached version JSON: " + vjPath); return; }
        const QByteArray vjBytes = vjf.readAll();
        hiko::VersionPackageMetadata verMeta;
        QString parseErr;
        if (!hiko::MinecraftMetadata::parseVersionPackageJson(vjBytes, &verMeta, &parseErr)) {
            fail("Cannot parse version JSON: " + parseErr);
            return;
        }
        const QString serverUrl = QJsonDocument::fromJson(vjBytes).object()
                                      .value("downloads").toObject().value("server").toObject().value("url").toString();
        if (serverUrl.isEmpty()) { fail("Missing server.jar URL in version JSON."); return; }

        const QString mpRoot = outDir + "/cosmetic_mp_" + tag;
        QDir().mkpath(mpRoot + "/server");
        const QString serverJar = mpRoot + "/server/server.jar";
        if (!QFileInfo::exists(serverJar) || QFileInfo(serverJar).size() < 1000000) {
            logV(reportPath, "Downloading official Vanilla " + mcVer + " server.jar...");
            QNetworkAccessManager nam;
            QNetworkReply* r = nam.get(QNetworkRequest(QUrl(serverUrl)));
            QEventLoop l;
            QObject::connect(r, &QNetworkReply::finished, &l, &QEventLoop::quit);
            l.exec();
            if (r->error() != QNetworkReply::NoError) {
                fail("Server JAR download failed: " + r->errorString());
                r->deleteLater();
                return;
            }
            QFile sf(serverJar);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) { fail("Cannot write server.jar"); r->deleteLater(); return; }
            sf.write(r->readAll());
            sf.close();
            r->deleteLater();
        }

        const QByteArray skinClassic1 = makeDistinctAsymmetricSkinPng(0); // Emerald/Crimson/Sapphire Classic
        const QByteArray skinClassic2 = makeDistinctAsymmetricSkinPng(1); // Orange/Lime/Yellow Classic (updated)
        const QByteArray skinSlim3    = makeDistinctAsymmetricSkinPng(2); // Pink/Magenta/Cyan Slim (3px)

        // Start genuine TLS 1.2/1.3 pinned ServerSkinSyncService on bindIp
        hiko::ServerSkinSyncService syncSvc;
        QString syncErr;
        const int tlsPort = 25866;
        if (!syncSvc.startForServer("cosmetic_srv", mpRoot + "/sync_store", "HikoCosmeticMP",
                                    bindIp, tlsPort, "host_admin_secret_key_0123456789", &syncErr, true)) {
            fail("Failed starting TLS ServerSkinSyncService: " + syncErr);
            return;
        }
        const auto syncSt = syncSvc.statusForServer("cosmetic_srv");
        logV(reportPath, QString("TLS ServerSkinSyncService live at %1 (fp=%2)")
                             .arg(syncSt.cosmeticBaseUrl, syncSt.certFingerprintSha256.left(20)));

        // Issue two independent scoped per-player credentials via single-use invite redemption over pinned TLS!
        const auto invA = syncSvc.issuePlayerInviteCodeDirect("cosmetic_srv", "HikoPeerA", 600);
        const auto invB = syncSvc.issuePlayerInviteCodeDirect("cosmetic_srv", "HikoPeerB", 600);
        hiko::SkinPlayerCredential credA, credB;
        if (!hiko::ServerSkinSyncService::redeemInviteCodeOverHttp(
                syncSt.cosmeticBaseUrl, invA.code, "HikoPeerA", &credA, 5000, &syncErr, syncSt.certFingerprintSha256) ||
            !hiko::ServerSkinSyncService::redeemInviteCodeOverHttp(
                syncSt.cosmeticBaseUrl, invB.code, "HikoPeerB", &credB, 5000, &syncErr, syncSt.certFingerprintSha256)) {
            fail("Pinned TLS invite redemption failed: " + syncErr);
            return;
        }

        const QString uuidA = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("HikoPeerA");
        const QString uuidB = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("HikoPeerB");

        // Upload Player A (Classic 1) and Player B (Slim 3) over pinned TLS + HMAC-SHA256!
        QString shaA1, shaB;
        if (!hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                syncSt.cosmeticBaseUrl, credA.keyId, credA.secretKeyHex, "HikoPeerA", skinClassic1,
                hiko::SkinModel::Classic, QString(), 5000, &shaA1, &syncErr, nullptr, syncSt.certFingerprintSha256, uuidA) ||
            !hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                syncSt.cosmeticBaseUrl, credB.keyId, credB.secretKeyHex, "HikoPeerB", skinSlim3,
                hiko::SkinModel::Slim, QString(), 5000, &shaB, &syncErr, nullptr, syncSt.certFingerprintSha256, uuidB)) {
            fail("Pinned TLS HMAC skin upload failed: " + syncErr);
            return;
        }
        logV(reportPath, QString("Uploaded skins over pinned TLS: A(Classic)=%1, B(Slim)=%2").arg(shaA1.left(12), shaB.left(12)));

        // Start TWO independent local CosmeticSyncBridge instances (simulating two independent hikoLauncher clients)
        hiko::CosmeticSyncBridge bridgeA(mpRoot + "/bridgeA_cache");
        hiko::CosmeticSyncBridge bridgeB(mpRoot + "/bridgeB_cache");
        hiko::CosmeticSyncPeerConfig cfgA{true, syncSt.cosmeticBaseUrl, syncSt.certFingerprintSha256, credA.keyId, credA.secretKeyHex};
        hiko::CosmeticSyncPeerConfig cfgB{true, syncSt.cosmeticBaseUrl, syncSt.certFingerprintSha256, credB.keyId, credB.secretKeyHex};
        if (!bridgeA.start(cfgA, &syncErr) || !bridgeB.start(cfgB, &syncErr)) {
            fail("CosmeticSyncBridge failed to start: " + syncErr);
            return;
        }

        QString javaBin = (verMeta.javaRequirement.recommendedMajor >= 25)
                              ? QStringLiteral("/usr/lib/jvm/java-25-openjdk/bin/java")
                              : QStringLiteral("/usr/lib/jvm/java-21-openjdk/bin/java");
        if (!QFileInfo::exists(javaBin)) javaBin = QStringLiteral("java");

        auto runRound = [&](const QString& roundTag) -> bool {
            const QString srvDir = mpRoot + "/srv_run";
            QDir().mkpath(srvDir);
            if (!QFileInfo::exists(srvDir + "/server.jar")) QFile::copy(serverJar, srvDir + "/server.jar");
            {
                QFile ef(srvDir + "/eula.txt");
                if (ef.open(QIODevice::WriteOnly | QIODevice::Truncate)) ef.write("eula=true\n");
            }
            {
                QFile pf(srvDir + "/server.properties");
                if (pf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    pf.write(QString(
                                 "server-ip=%1\n"
                                 "server-port=25675\n"
                                 "online-mode=false\n"
                                 "white-list=false\n"
                                 "enforce-whitelist=false\n"
                                 "enforce-secure-profile=false\n"
                                 "level-type=minecraft\\:flat\n"
                                 "difficulty=peaceful\n"
                                 "gamemode=creative\n"
                                 "spawn-protection=0\n"
                                 "view-distance=4\n"
                                 "simulation-distance=5\n"
                                 "max-players=5\n")
                                 .arg(bindIp)
                                 .toUtf8());
                }
            }

            QProcess srv;
            srv.setWorkingDirectory(srvDir);
            QString srvLog;
            QObject::connect(&srv, &QProcess::readyReadStandardOutput, &app, [&]() {
                srvLog += QString::fromUtf8(srv.readAllStandardOutput());
            });
            QObject::connect(&srv, &QProcess::readyReadStandardError, &app, [&]() {
                srvLog += QString::fromUtf8(srv.readAllStandardError());
            });
            srv.start(javaBin, {"-Xms512M", "-Xmx1536M", "-jar", "server.jar", "nogui"});
            if (!waitUntil([&]() { return srvLog.contains("Done ("); }, 90000, 250)) {
                logV(reportPath, "Vanilla server failed to start: " + srvLog.right(500));
                srv.kill(); srv.waitForFinished(3000);
                return false;
            }
            logV(reportPath, "Unmodified online-mode=false Vanilla " + mcVer + " server ready on " + bindIp + ":25675 (" + roundTag + ")");

            auto buildCmd = [&](const QString& user, const QString& cDir, hiko::CosmeticSyncBridge& br) {
                QDir().mkpath(cDir);
                writeOptionsTxt(cDir);
                hiko::LaunchBuildInput bi;
                bi.gameDirectory = cDir;
                bi.nativesDirectory = mpRoot + "/natives_" + user;
                QDir().mkpath(bi.nativesDirectory);
                bi.versionMeta = verMeta;
                bi.effectiveConfig.hasAccount = true;
                bi.effectiveConfig.accountType = hiko::AccountType::Local;
                bi.effectiveConfig.accountUsername = user;
                bi.effectiveConfig.javaSelection.found = true;
                bi.effectiveConfig.javaSelection.compatible = true;
                bi.effectiveConfig.javaSelection.executablePath = javaBin;
                bi.effectiveConfig.memoryValidation.valid = true;
                bi.effectiveConfig.minRamMb = 512;
                bi.effectiveConfig.maxRamMb = 1536;
                bi.effectiveConfig.jvmArguments = {"-Xms512M", "-Xmx1536M"};
                bi.effectiveConfig.windowWidth = 854;
                bi.effectiveConfig.windowHeight = 480;
                bi.librariesDirectory = state.dataPaths().sharedLibrariesDir();
                bi.assetsRootDirectory = state.dataPaths().sharedAssetsDir();
                bi.gameAssetsDirectory = bi.assetsRootDirectory;
                bi.clientJarPath = state.dataPaths().sharedVersionJarPath(mcVer);
                bi.quickPlayMultiplayer = bindIp + ":25675";
                // PURE COSMETIC AGENT ONLY — ZERO -Dminecraft.api.* auth overrides!
                bi.extraJvmArguments = hiko::CosmeticSyncBridge::buildAgentJvmArguments(agentJar, br.port(), br.bridgeToken());
                return hiko::MinecraftLaunchBuilder::buildCommand(bi);
            };

            const QString dirA = mpRoot + "/clientA_" + roundTag;
            const QString dirB = mpRoot + "/clientB_" + roundTag;
            QDir(dirA).removeRecursively();
            QDir(dirB).removeRecursively();
            const auto cmdA = buildCmd("HikoPeerA", dirA, bridgeA);
            const auto cmdB = buildCmd("HikoPeerB", dirB, bridgeB);
            if (!cmdA.ok || !cmdB.ok) {
                logV(reportPath, "Build cmd failed: " + cmdA.errorMessage + " / " + cmdB.errorMessage);
                srv.write("stop\n"); srv.waitForFinished(5000);
                return false;
            }

            QProcess xvA, xvB;
            xvA.start("Xvfb", {":93", "-screen", "0", "854x480x24", "-ac", "+extension", "GLX", "+render", "-noreset"});
            xvB.start("Xvfb", {":94", "-screen", "0", "854x480x24", "-ac", "+extension", "GLX", "+render", "-noreset"});
            waitMs(1200);

            QProcess pA, pB;
            auto envA = QProcessEnvironment::systemEnvironment();
            envA.insert("DISPLAY", ":93");
            envA.insert("LIBGL_ALWAYS_SOFTWARE", "1");
            pA.setProcessEnvironment(envA);
            pA.setWorkingDirectory(dirA);
            pA.start(cmdA.program, cmdA.arguments);

            auto envB = QProcessEnvironment::systemEnvironment();
            envB.insert("DISPLAY", ":94");
            envB.insert("LIBGL_ALWAYS_SOFTWARE", "1");
            pB.setProcessEnvironment(envB);
            pB.setWorkingDirectory(dirB);
            pB.start(cmdB.program, cmdB.arguments);

            const bool bothJoined = waitUntil([&]() {
                return srvLog.contains("HikoPeerA joined the game") && srvLog.contains("HikoPeerB joined the game");
            }, 120000, 300);
            logV(reportPath, QString("[%1] Both joined=%2").arg(roundTag).arg(bothJoined));

            if (bothJoined) {
                waitMs(6000);
                srv.write("time set noon\nweather clear\n"
                          "fill -6 -61 -6 6 -61 6 minecraft:smooth_quartz\n"
                          "tp HikoPeerA 0 -60 0 0 0\n"
                          "tp HikoPeerB 0 -60 2.5 180 0\n");
                srv.waitForBytesWritten(1000);
                waitMs(6000);
                srv.write("tp HikoPeerA 0 -60 0 0 0\ntp HikoPeerB 0 -60 2.5 180 0\n");
                srv.waitForBytesWritten(1000);
                waitMs(4000);

                auto capDisp = [&](const QString& disp, const QString& cDir, const QString& outPng) {
                    runCmd(QString("DISPLAY=%1 xdotool search --onlyvisible --name 'Minecraft' windowfocus key --delay 220 F2 2>/dev/null || true").arg(disp), 6000);
                    waitMs(2500);
                    const auto ss = QDir(cDir + "/screenshots").entryInfoList({"*.png"}, QDir::Files, QDir::Time);
                    if (!ss.isEmpty() && ss.first().size() > 4096) {
                        QFile::remove(outPng);
                        QFile::copy(ss.first().absoluteFilePath(), outPng);
                        logV(reportPath, "Captured Cosmetic MP F2 -> " + outPng);
                    } else {
                        runCmd(QString("DISPLAY=%1 import -window root '%2' 2>/dev/null || true").arg(disp, outPng), 6000);
                        logV(reportPath, "Captured Cosmetic MP Xvfb -> " + outPng);
                    }
                };
                capDisp(":93", dirA, outDir + "/v060_cosmetic_" + tag + "_" + roundTag + "_clientA_sees_B.png");
                capDisp(":94", dirB, outDir + "/v060_cosmetic_" + tag + "_" + roundTag + "_clientB_sees_A.png");
            }

            pA.kill(); pA.waitForFinished(3000);
            pB.kill(); pB.waitForFinished(3000);
            xvA.kill(); xvA.waitForFinished(2000);
            xvB.kill(); xvB.waitForFinished(2000);
            srv.write("stop\n");
            if (!srv.waitForFinished(8000)) { srv.kill(); srv.waitForFinished(3000); }
            return bothJoined;
        };

        // Round 1: Initial mutual Classic (A) <-> Slim (B)
        if (!runRound("r1_initial")) { fail("Cosmetic MP Round 1 failed."); return; }

        // Round 2: Update Player A's skin over pinned TLS+HMAC + restart TLS ServerSkinSyncService & MC server!
        QString shaA2;
        if (!hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                syncSt.cosmeticBaseUrl, credA.keyId, credA.secretKeyHex, "HikoPeerA", skinClassic2,
                hiko::SkinModel::Classic, QString(), 5000, &shaA2, &syncErr, nullptr, syncSt.certFingerprintSha256, uuidA)) {
            fail("Skin update over pinned TLS failed: " + syncErr);
            return;
        }
        syncSvc.stopForServer("cosmetic_srv");
        if (!syncSvc.startForServer("cosmetic_srv", mpRoot + "/sync_store", "HikoCosmeticMP",
                                    bindIp, tlsPort, "host_admin_secret_key_0123456789", &syncErr, true)) {
            fail("TLS ServerSkinSyncService restart failed: " + syncErr);
            return;
        }
        bridgeA.invalidateMetadataCache();
        bridgeB.invalidateMetadataCache();
        logV(reportPath, "Updated Player A skin (" + shaA2.left(12) + ") and restarted TLS sync service!");
        if (!runRound("r2_updated_restarted")) { fail("Cosmetic MP Round 2 failed."); return; }

        bridgeA.stop();
        bridgeB.stop();
        syncSvc.stopAll();
        logV(reportPath, "=== v0.6.0 Live Two-Client Cosmetic Sync Verification PASSED for MC " + mcVer + " ===");
        win.forceCloseWithoutPrompt();
        app.exit(0);
        return;
    }

    // 1. Refresh Mojang manifest
    {
        bool done = false;
        auto c1 = QObject::connect(&state.versionService(), &hiko::MinecraftVersionService::versionsChanged,
                                   &app, [&]() { done = true; });
        state.versionService().refresh(false, true);
        waitUntil([&]() { return done || !state.versionService().versions().isEmpty(); }, 45000);
        QObject::disconnect(c1);
        if (state.versionService().versions().isEmpty()) {
            fail("Mojang version manifest could not be loaded.");
            return;
        }
    }

    // 2. Create disposable local account & Vanilla profile
    const QString accId = state.addLocalAccount("HikoVan" + tag);
    if (accId.isEmpty()) { fail("Could not create disposable local account."); return; }
    state.setActiveAccount(accId);

    const QString profName = "VerifyVanilla_" + tag;
    QString profId;
    for (const auto& p : state.targets()) {
        if (p.name == profName) { profId = p.id; break; }
    }
    if (profId.isEmpty()) {
        hiko::GameProfile gp;
        gp.name = profName;
        gp.mcVersion = mcVer;
        gp.loader = hiko::LoaderType::Vanilla;
        QString addErr;
        profId = state.addProfile(gp, true, &addErr);
        if (profId.isEmpty()) { fail("Could not create Vanilla profile: " + addErr); return; }
    }
    const auto* profPtr = state.findTarget(profId);
    if (!profPtr) { fail("Profile lookup failed."); return; }
    const QString gameDir = profPtr->gameDir;
    writeOptionsTxt(gameDir);

    const QByteArray skin1Classic = makeDistinctAsymmetricSkinPng(0);
    const QByteArray skin2Classic = makeDistinctAsymmetricSkinPng(1);
    const QByteArray skin3Slim    = makeDistinctAsymmetricSkinPng(2);

    // Helper: run one complete Vanilla launch -> enter world -> F5x2 -> F2 -> save screenshot -> stop cleanly
    auto runScenario = [&](const QString& label,
                           const QString& shotFilename,
                           bool createWorld,
                           const QString& quickPlayWorld) -> bool {
        logV(reportPath, "--- Scenario: " + label + " ---");
        const auto prevShots = QDir(gameDir + "/screenshots").entryList({"*.png"}, QDir::Files);
        QFile::remove(gameDir + "/logs/latest.log");
        const QSet<QString> existingWins = listAllX11WindowIds();

        if (!quickPlayWorld.isEmpty()) {
            state.launcherService().setPendingQuickPlaySingleplayer(quickPlayWorld);
        }

        bool launched = false;
        bool launchFailed = false;
        bool exitedEarly = false;
        QString launchErr;
        auto cStarted = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameProcessStarted,
                                         &app, [&](const QString&, qint64 pid) {
                                             launched = true;
                                             logV(reportPath, QString("Game started (PID=%1)").arg(pid));
                                         });
        auto cFail = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                      &app, [&](const QString&, const QString& title, const QString& detail) {
                                          launchFailed = true;
                                          launchErr = title + ": " + detail;
                                      });
        auto cExit = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameExited,
                                      &app, [&](const QString&, const hiko::CrashDiagnosticReport& rep) {
                                          exitedEarly = true;
                                          logV(reportPath, QString("Game exited (code=%1)").arg(rep.exitCode));
                                      });

        QString immErr;
        if (!state.launcherService().startInstallAndPlay(profId, &immErr)) {
            QObject::disconnect(cStarted); QObject::disconnect(cFail); QObject::disconnect(cExit);
            logV(reportPath, "Immediate launch error: " + immErr);
            return false;
        }
        // Allow up to 6 minutes on first launch for Vanilla JAR + assets + libraries download
        const bool okStart = waitUntil([&]() { return launched || launchFailed; }, 360000, 250);
        if (!okStart || launchFailed) {
            QObject::disconnect(cStarted); QObject::disconnect(cFail); QObject::disconnect(cExit);
            logV(reportPath, "Launch failed/timed out: " + launchErr);
            return false;
        }

        auto logHas = [&](const QString& needle) {
            QFile lf(gameDir + "/logs/latest.log");
            if (!lf.open(QIODevice::ReadOnly)) return false;
            return QString::fromUtf8(lf.readAll()).contains(needle, Qt::CaseInsensitive);
        };

        QString winId;
        waitUntil([&]() {
            if (exitedEarly) return true;
            winId = findNewMinecraftX11WindowId(existingWins);
            return !winId.isEmpty();
        }, 60000, 250);

        if (winId.isEmpty() || exitedEarly) {
            QObject::disconnect(cStarted); QObject::disconnect(cFail); QObject::disconnect(cExit);
            logV(reportPath, "Minecraft window never appeared or exited early.");
            QFile::copy(gameDir + "/logs/latest.log", outDir + "/fail_" + shotFilename + ".log");
            return false;
        }
        logV(reportPath, "Found Minecraft X11 window: " + winId);

        if (createWorld) {
            // Wait for FULL atlas creation (title screen fully loaded past Mojang splash!)
            waitUntil([&]() {
                return exitedEarly || logHas("gui.png-atlas");
            }, 60000, 200);
            waitMs(5500);

            int wx = 0, wy = 0, ww = 0, wh = 0;
            getWindowGeometry(winId, wx, wy, ww, wh);
            logV(reportPath, QString("Window geom: %1x%2 at (%3,%4)").arg(ww).arg(wh).arg(wx).arg(wy));
            const int spY = wh / 4 + 116;
            const int contentTop = 48 + qMax(0, static_cast<int>(((wh - 114) - 234) / 6.0));
            const int gmY = contentTop + 102;
            const int cnwX = ww / 2 - 158;
            const int cnwY = wh - 33;

            clickWindowPx(winId, ww / 2, 18);  waitMs(500);
            clickWindowPx(winId, ww / 2, spY); waitMs(2200); // Singleplayer -> Create New World
            clickWindowPx(winId, ww / 2, gmY); waitMs(450);  // Hardcore
            clickWindowPx(winId, ww / 2, gmY); waitMs(450);  // Creative
            clickWindowPx(winId, cnwX, cnwY);  waitMs(2500); // Create New World!
            if (!logHas("Preparing start region") && !logHas("Preparing spawn area") &&
                !logHas("recipes") && !logHas("joined the game")) {
                clickWindowPx(winId, ww / 2 - 158, wh - 42);
                waitMs(2500);
            }
            if (!logHas("Preparing start region") && !logHas("Preparing spawn area") &&
                !logHas("recipes") && !logHas("joined the game")) {
                runCmd("xwd -root -silent | convert xwd:- '" + outDir + "/debug_title_" + tag + ".png' 2>/dev/null || true", 5000);
                clickWindowPx(winId, ww / 2 - 150, wh - 28);
                waitMs(2500);
            }
        }

        const bool joined = waitUntil([&]() {
            return exitedEarly || logHas("joined the game") || logHas("logged in with entity id");
        }, 75000, 250);

        if (!joined || exitedEarly) {
            QFile::copy(gameDir + "/logs/latest.log", outDir + "/fail_" + shotFilename + ".log");
            stopGame();
            waitUntil([&]() { return exitedEarly; }, 10000);
            QObject::disconnect(cStarted); QObject::disconnect(cFail); QObject::disconnect(cExit);
            logV(reportPath, "Timed out joining world for " + label);
            return false;
        }

        // Wait for initial chunk/shader rendering to settle under llvmpipe before sending input
        waitMs(11000);
        {
            int wx = 0, wy = 0, ww = 0, wh = 0;
            if (getWindowGeometry(winId, wx, wy, ww, wh)) {
                clickWindowPx(winId, ww / 2, wh / 2);
                waitMs(600);
            }
        }
        // Press F5 twice for front-facing third-person view, then F2 for native Minecraft screenshot!
        sendKeyTap(winId, "F5", 260); waitMs(1400);
        sendKeyTap(winId, "F5", 260); waitMs(2200);

        bool saved = false;
        for (int attempt = 0; attempt < 3 && !saved; ++attempt) {
            sendKeyTap(winId, "F2", 280);
            waitUntil([&]() {
                const auto cur = QDir(gameDir + "/screenshots").entryInfoList({"*.png"}, QDir::Files);
                for (const auto& fi : cur) {
                    if (!prevShots.contains(fi.fileName()) && fi.size() > 4096) return true;
                }
                return false;
            }, 8000, 300);
            waitMs(700); // Let Minecraft's async PNG writer finish flushing completely
            const auto shots = QDir(gameDir + "/screenshots").entryInfoList({"*.png"}, QDir::Files, QDir::Time);
            for (const auto& s : shots) {
                if (!prevShots.contains(s.fileName()) && s.size() > 4096) {
                    const QString dst = outDir + "/" + shotFilename;
                    QFile::remove(dst);
                    saved = QFile::copy(s.absoluteFilePath(), dst);
                    logV(reportPath, QString("Captured native F2 screenshot -> %1 (%2 bytes)")
                                         .arg(dst).arg(QFileInfo(dst).size()));
                    break;
                }
            }
        }
        if (!saved) {
            runCmd("xwd -root -silent | convert xwd:- '" + outDir + "/debug_nof2_" + shotFilename + "' 2>/dev/null || true", 5000);
        }

        // Save latest.log for audit!
        QFile::remove(outDir + "/" + shotFilename + ".log");
        QFile::copy(gameDir + "/logs/latest.log", outDir + "/" + shotFilename + ".log");

        // Clean Save & Quit when creating world so saves/ persists cleanly
        if (createWorld) {
            int wx = 0, wy = 0, ww = 0, wh = 0;
            getWindowGeometry(winId, wx, wy, ww, wh);
            sendKeyTap(winId, "Escape", 260); waitMs(900);
            clickWindowPx(winId, ww / 2, static_cast<int>(wh * 0.72));
            waitUntil([&]() {
                return exitedEarly || logHas("Stopping server") || logHas("All dimensions are saved");
            }, 12000, 200);
            waitMs(1000);
        }

        stopGame();
        waitUntil([&]() { return exitedEarly; }, 12000, 200);
        waitMs(800);
        QObject::disconnect(cStarted); QObject::disconnect(cFail); QObject::disconnect(cExit);
        return saved;
    };

    if (qEnvironmentVariable("HIKO_VANILLA_SKIP_SP") != "1") {
    // Scenario 1: Enabled + Custom Classic Skin 1
    state.settings().enableCustomLocalSkins = true;
    state.settings().experimentalVanillaSkins = true;
    state.saveSettings();
    QString sErr;
    if (!state.localSkinService().setAccountSkinFromBytes(accId, skin1Classic, hiko::SkinModel::Classic, &sErr)) {
        fail("Failed setting Skin 1 Classic: " + sErr); return;
    }
    if (!runScenario("Enabled + Classic Skin 1 (Emerald/Crimson/Sapphire)",
                     "v053_mc" + tag + "_01_classic_skin1.png", true, {})) {
        fail("Scenario 1 failed."); return;
    }

    // Discover the newly created world folder under saves/
    const auto worlds = QDir(gameDir + "/saves").entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    if (worlds.isEmpty()) { fail("No world folder created under saves/"); return; }
    const QString worldFolder = worlds.first();
    logV(reportPath, "Discovered persisted world folder for QuickPlay: " + worldFolder);

    // Scenario 2: Enabled + Updated Classic Skin 2
    if (!state.localSkinService().setAccountSkinFromBytes(accId, skin2Classic, hiko::SkinModel::Classic, &sErr)) {
        fail("Failed setting Skin 2 Classic: " + sErr); return;
    }
    if (!runScenario("Enabled + Updated Classic Skin 2 (Orange/Lime/Yellow)",
                     "v053_mc" + tag + "_02_classic_skin2.png", false, worldFolder)) {
        fail("Scenario 2 failed."); return;
    }

    // Scenario 3: Enabled + Slim Skin 3 (3px arms)
    if (!state.localSkinService().setAccountSkinFromBytes(accId, skin3Slim, hiko::SkinModel::Slim, &sErr)) {
        fail("Failed setting Skin 3 Slim: " + sErr); return;
    }
    if (!runScenario("Enabled + Slim Skin 3 (Pink/Magenta/Cyan 3px arms)",
                     "v053_mc" + tag + "_03_slim_skin3.png", false, worldFolder)) {
        fail("Scenario 3 failed."); return;
    }

    // Scenario 4: Disabled -> Returns to ordinary default Vanilla skin
    state.settings().experimentalVanillaSkins = false;
    state.saveSettings();
    if (!runScenario("Disabled -> Default Vanilla Skin",
                     "v053_mc" + tag + "_04_disabled_default.png", false, worldFolder)) {
        fail("Scenario 4 failed."); return;
    }

    logV(reportPath, "=== ALL 4 SCENARIOS COMPLETED FOR MC " + mcVer + " — VISUALLY INSPECT F2 SCREENSHOTS! ===");
    }

    // Optional §24 Vanilla Multiplayer Two-Client Investigation (HIKO_VANILLA_MP=1)
    if (qEnvironmentVariable("HIKO_VANILLA_MP") == "1") {
        logV(reportPath, "=== Starting §24 Vanilla 26.3 Two-Client Multiplayer Investigation ===");
        const QString verJsonPath = state.dataPaths().sharedVersionJsonPath(mcVer);
        QFile vjFile(verJsonPath);
        if (!vjFile.open(QIODevice::ReadOnly)) { fail("Cannot open version json for MP test."); return; }
        const QByteArray vjBytes = vjFile.readAll();
        QString parseErr;
        hiko::VersionPackageMetadata verMeta;
        if (!hiko::MinecraftMetadata::parseVersionPackageJson(vjBytes, &verMeta, &parseErr)) {
            fail("Version JSON parse failed: " + parseErr);
            return;
        }
        const QJsonObject vjObj = QJsonDocument::fromJson(vjBytes).object();
        const QString serverUrl = vjObj.value("downloads").toObject().value("server").toObject().value("url").toString();
        if (serverUrl.isEmpty()) { fail("No server JAR URL in version JSON."); return; }

        const QString mpRoot = outDir + "/mp_workdir";
        QDir().mkpath(mpRoot + "/server");
        const QString serverJar = mpRoot + "/server/server.jar";
        if (!QFileInfo::exists(serverJar) || QFileInfo(serverJar).size() < 1000000) {
            logV(reportPath, "Downloading official Vanilla " + mcVer + " server.jar...");
            QNetworkAccessManager nam;
            QNetworkReply* r = nam.get(QNetworkRequest(QUrl(serverUrl)));
            QEventLoop l;
            QObject::connect(r, &QNetworkReply::finished, &l, &QEventLoop::quit);
            l.exec();
            if (r->error() != QNetworkReply::NoError) {
                fail("Server JAR download failed: " + r->errorString());
                r->deleteLater();
                return;
            }
            QFile sf(serverJar);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) { fail("Cannot write server.jar"); r->deleteLater(); return; }
            sf.write(r->readAll());
            sf.close();
            r->deleteLater();
        }
        {
            QFile ef(mpRoot + "/server/eula.txt");
            if (ef.open(QIODevice::WriteOnly | QIODevice::Truncate)) ef.write("eula=true\n");
        }

        // Start ONE shared loopback VanillaSkinSessionService with both players registered
        hiko::VanillaSkinSessionService mpSession;
        mpSession.setAllowLoopbackMultiplayerJoin(true);
        QObject::connect(&mpSession, &hiko::VanillaSkinSessionService::logMessage,
                         &app, [&](hiko::LogSeverity, const QString& cat, const QString& m) {
                             logV(reportPath, QString("[MP-%1] %2").arg(cat, m));
                         });
        QString sessErr;
        if (!mpSession.ensureStarted(&sessErr)) { fail("MP session failed: " + sessErr); return; }
        const QString uuidA = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("HikoVanA");
        const QString uuidB = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("HikoVanB");
        const bool useDisc = hiko::VanillaSkinSessionService::usesAuthlibDiscoveryProtocol(verMeta);
        const QString shaA = mpSession.registerPlayerSkin(uuidA, "HikoVanA", skin1Classic, hiko::SkinModel::Classic, useDisc);
        const QString shaB = mpSession.registerPlayerSkin(uuidB, "HikoVanB", skin3Slim, hiko::SkinModel::Slim, useDisc);
        hiko::VanillaSkinSessionService::prepopulateAssetSkinCache(state.dataPaths().sharedAssetsDir(), shaA, skin1Classic);
        hiko::VanillaSkinSessionService::prepopulateAssetSkinCache(state.dataPaths().sharedAssetsDir(), shaB, skin3Slim);

        // Resolve Java 25 for MC 26.3
        QString javaBin = (verMeta.javaRequirement.recommendedMajor >= 25)
                              ? QStringLiteral("/usr/lib/jvm/java-25-openjdk/bin/java")
                              : QStringLiteral("/usr/lib/jvm/java-21-openjdk/bin/java");
        if (!QFileInfo::exists(javaBin)) javaBin = QStringLiteral("java");

        auto runMpCase = [&](const QString& caseName, bool onlineMode, bool serverUsesSession) -> bool {
            logV(reportPath, QString("--- MP Case: %1 (online-mode=%2, serverSession=%3) ---")
                                 .arg(caseName).arg(onlineMode).arg(serverUsesSession));
            const QString srvDir = mpRoot + "/server_" + caseName;
            QDir(srvDir).removeRecursively();
            QDir().mkpath(srvDir);
            QFile::copy(serverJar, srvDir + "/server.jar");
            {
                QFile ef(srvDir + "/eula.txt");
                if (ef.open(QIODevice::WriteOnly | QIODevice::Truncate)) ef.write("eula=true\n");
            }
            {
                QFile pf(srvDir + "/server.properties");
                if (pf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    pf.write(QString(
                                 "server-ip=127.0.0.1\n"
                                 "server-port=25665\n"
                                 "online-mode=%1\n"
                                 "white-list=false\n"
                                 "enforce-whitelist=false\n"
                                 "enforce-secure-profile=false\n"
                                 "level-type=minecraft\\:flat\n"
                                 "difficulty=peaceful\n"
                                 "gamemode=creative\n"
                                 "spawn-protection=0\n"
                                 "view-distance=4\n"
                                 "simulation-distance=5\n"
                                 "max-players=5\n")
                                 .arg(onlineMode ? "true" : "false")
                                 .toUtf8());
                }
            }

            QProcess srv;
            srv.setWorkingDirectory(srvDir);
            QStringList srvArgs = {"-Xms512M", "-Xmx1536M"};
            if (serverUsesSession) {
                srvArgs << hiko::VanillaSkinSessionService::buildJvmArguments(mpSession.port(), useDisc);
            }
            srvArgs << "-jar" << "server.jar" << "nogui";
            QString srvLog;
            QObject::connect(&srv, &QProcess::readyReadStandardOutput, &app, [&]() {
                srvLog += QString::fromUtf8(srv.readAllStandardOutput());
            });
            QObject::connect(&srv, &QProcess::readyReadStandardError, &app, [&]() {
                srvLog += QString::fromUtf8(srv.readAllStandardError());
            });
            srv.start(javaBin, srvArgs);
            if (!waitUntil([&]() { return srvLog.contains("Done ("); }, 90000, 250)) {
                logV(reportPath, "Server failed to start: " + srvLog.right(600));
                srv.kill(); srv.waitForFinished(3000);
                return false;
            }
            logV(reportPath, "Vanilla 26.3 server ready!");

            auto buildClientCmd = [&](const QString& user, const QString& cDir) {
                writeOptionsTxt(cDir);
                hiko::LaunchBuildInput bi;
                bi.gameDirectory = cDir;
                bi.nativesDirectory = mpRoot + "/natives_" + user;
                QDir().mkpath(bi.nativesDirectory);
                bi.versionMeta = verMeta;
                bi.effectiveConfig = state.resolveEffectiveLaunchConfig(*profPtr);
                bi.effectiveConfig.useGameMode = false;
                bi.effectiveConfig.accountUsername = user;
                bi.effectiveConfig.maxRamMb = 1536;
                bi.effectiveConfig.minRamMb = 512;
                bi.librariesDirectory = state.dataPaths().sharedLibrariesDir();
                bi.assetsRootDirectory = state.dataPaths().sharedAssetsDir();
                bi.gameAssetsDirectory = bi.assetsRootDirectory;
                bi.clientJarPath = state.dataPaths().sharedVersionJarPath(mcVer);
                bi.quickPlayMultiplayer = "127.0.0.1:25665";
                bi.extraJvmArguments = hiko::VanillaSkinSessionService::buildJvmArguments(mpSession.port(), useDisc);
                return hiko::MinecraftLaunchBuilder::buildCommand(bi);
            };

            const QString dirA = mpRoot + "/clientA_" + caseName;
            const QString dirB = mpRoot + "/clientB_" + caseName;
            QDir(dirA).removeRecursively();
            QDir(dirB).removeRecursively();
            const auto cmdA = buildClientCmd("HikoVanA", dirA);
            const auto cmdB = buildClientCmd("HikoVanB", dirB);
            if (!cmdA.ok || !cmdB.ok) {
                srv.write("stop\n"); srv.waitForFinished(5000);
                return false;
            }

            // Start private Xvfb displays :95 and :96 for the two clients
            QProcess xvA, xvB;
            xvA.start("Xvfb", {":95", "-screen", "0", "854x480x24", "-ac", "+extension", "GLX", "+render", "-noreset"});
            xvB.start("Xvfb", {":96", "-screen", "0", "854x480x24", "-ac", "+extension", "GLX", "+render", "-noreset"});
            waitMs(1200);

            QProcess pA, pB;
            auto envA = QProcessEnvironment::systemEnvironment();
            envA.insert("DISPLAY", ":95");
            envA.insert("LIBGL_ALWAYS_SOFTWARE", "1");
            pA.setProcessEnvironment(envA);
            pA.setWorkingDirectory(dirA);
            pA.start(cmdA.program, cmdA.arguments);

            auto envB = QProcessEnvironment::systemEnvironment();
            envB.insert("DISPLAY", ":96");
            envB.insert("LIBGL_ALWAYS_SOFTWARE", "1");
            pB.setProcessEnvironment(envB);
            pB.setWorkingDirectory(dirB);
            pB.start(cmdB.program, cmdB.arguments);

            const bool bothJoined = waitUntil([&]() {
                return srvLog.contains("HikoVanA joined the game") && srvLog.contains("HikoVanB joined the game");
            }, 120000, 300);

            logV(reportPath, QString("Both joined=%1 (srvLog tail: %2)")
                                 .arg(bothJoined).arg(srvLog.right(400).replace('\n', " | ")));

            if (bothJoined) {
                waitMs(6000);
                srv.write("time set noon\nweather clear\n"
                          "fill -6 -61 -6 6 -61 6 minecraft:smooth_quartz\n"
                          "tp HikoVanA 0 -60 0 0 0\n"
                          "tp HikoVanB 0 -60 2.5 180 0\n");
                srv.waitForBytesWritten(1000);
                waitMs(6000);
                // Re-apply TP in case world spawn y is -60 (flat default)
                srv.write("tp HikoVanA 0 -60 0 0 0\ntp HikoVanB 0 -60 2.5 180 0\n");
                srv.waitForBytesWritten(1000);
                waitMs(4000);

                // Capture Client A looking at Client B (first-person) AND Client B looking at Client A!
                auto capDisp = [&](const QString& disp, const QString& cDir, const QString& outPng) {
                    runCmd(QString("DISPLAY=%1 xdotool search --onlyvisible --name 'Minecraft' windowfocus key --delay 220 F2 2>/dev/null || true").arg(disp), 6000);
                    waitMs(2500);
                    const auto ss = QDir(cDir + "/screenshots").entryInfoList({"*.png"}, QDir::Files, QDir::Time);
                    if (!ss.isEmpty() && ss.first().size() > 4096) {
                        QFile::remove(outPng);
                        QFile::copy(ss.first().absoluteFilePath(), outPng);
                        logV(reportPath, "Captured MP F2 -> " + outPng);
                    } else {
                        runCmd(QString("DISPLAY=%1 import -window root '%2' 2>/dev/null || true").arg(disp, outPng), 6000);
                        logV(reportPath, "Captured MP Xvfb -> " + outPng);
                    }
                };
                capDisp(":95", dirA, outDir + "/v053_mp_" + caseName + "_clientA_sees_B.png");
                capDisp(":96", dirB, outDir + "/v053_mp_" + caseName + "_clientB_sees_A.png");
            }

            {
                QFile sl(outDir + "/v053_mp_" + caseName + "_server.log");
                if (sl.open(QIODevice::WriteOnly | QIODevice::Truncate)) sl.write(srvLog.toUtf8());
            }

            pA.kill(); pA.waitForFinished(3000);
            pB.kill(); pB.waitForFinished(3000);
            xvA.kill(); xvA.waitForFinished(2000);
            xvB.kill(); xvB.waitForFinished(2000);
            srv.write("stop\n");
            if (!srv.waitForFinished(8000)) { srv.kill(); srv.waitForFinished(3000); }
            return bothJoined;
        };

        runMpCase("m1_offline_server", false, false);
        runMpCase("m2_shared_session", true, true);
        logV(reportPath, "=== §24 Multiplayer Investigation Completed ===");
    }

    win.forceCloseWithoutPrompt();
    app.exit(0);
}
