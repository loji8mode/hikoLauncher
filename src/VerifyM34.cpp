// Milestone 3.4 live real-system & visual verification harness (--verify-m34 <outDir>).
// Runs strictly against an isolated --data-dir; never modifies ~/.minecraft, Prism, or personal hikoLauncher data.
#include "VerifyM34.h"

#include "core/AppState.h"
#include "core/ContentArchiveReader.h"
#include "core/ContentMetadataParser.h"
#include "core/DependencyResolver.h"
#include "core/DownloadManager.h"
#include "core/LocalSkinService.h"
#include "core/MissingDependencyService.h"
#include "dialogs/AccountSkinDialog.h"
#include "dialogs/MissingDependenciesDialog.h"
#include "mainwindow/MainWindow.h"
#include "pages/ContentBrowserPage.h"
#include "pages/SettingsPage.h"
#include "theme/ThemeManager.h"
#include "widgets/SkinPreviewWidget.h"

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
#include <QTimer>
#include <functional>
#include <iostream>

namespace {

// Deliberately ASYMMETRIC custom 64x64 Minecraft skins for side-by-side preview vs in-game verification (§6):
//  - Classic: Crimson Right Arm vs Sapphire Left Arm, Emerald chest emblem on Front vs Gold star on Back,
//    Brown Right Leg vs Teal Left Leg, plus asymmetric Hat crown, Jacket lapel, Sleeve cuffs & Trousers with transparent gaps.
//  - Slim (3px arms): Magenta Right Arm vs Cyan Left Arm, Sakura Front vs Violet Back, plus asymmetric Hat visor & outer cuffs.
QByteArray makeAsymmetricCustomSkinPng(bool slimVariant) {
    QImage img(64, 64, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setPen(Qt::NoPen);

    const QColor faceSkin("#F2C9A0");
    const QColor hairColor = slimVariant ? QColor("#5B21B6") : QColor("#3B2417");
    const QColor frontShirt = slimVariant ? QColor("#F472B6") : QColor("#10B981");
    const QColor backShirt  = slimVariant ? QColor("#7C3AED") : QColor("#D97706");
    const QColor rArmColor  = slimVariant ? QColor("#E11D48") : QColor("#DC2626"); // Player Right Arm (viewer LEFT)
    const QColor lArmColor  = slimVariant ? QColor("#06B6D4") : QColor("#2563EB"); // Player Left Arm (viewer RIGHT)
    const QColor rLegColor  = slimVariant ? QColor("#312E81") : QColor("#78350F"); // Player Right Leg (viewer LEFT)
    const QColor lLegColor  = slimVariant ? QColor("#0F766E") : QColor("#0D9488"); // Player Left Leg (viewer RIGHT)
    const QColor accent     = slimVariant ? QColor("#FEF08A") : QColor("#FACC15");
    const QColor white      = QColor("#FFFFFF");
    const QColor darkEye    = QColor("#1E1B4B");

    // Head base (0..31, 0..15): Front (8,8,8,8), Back (24,8,8,8), Right (0,8,8,8), Left (16,8,8,8), Top (8,0,8,8), Bottom (16,0,8,8)
    p.fillRect(0, 0, 32, 16, faceSkin);
    p.fillRect(8, 0, 8, 8, hairColor);        // Top hair
    p.fillRect(24, 8, 8, 8, hairColor);       // Back hair
    p.fillRect(0, 8, 8, 5, hairColor);        // Right side hair
    p.fillRect(16, 8, 8, 4, hairColor);       // Left side hair (shorter -> asymmetric!)
    p.fillRect(8, 8, 8, 2, hairColor);        // Bangs
    p.fillRect(8, 10, 2, 1, hairColor);       // Asymmetric side-swept bang on viewer-left ONLY
    // Distinct eyes (heterochromia for unmistakable left-vs-right orientation check!)
    p.fillRect(9, 11, 1, 1, white);
    p.fillRect(10, 11, 1, 1, rArmColor);      // Viewer-left eye matches right arm (crimson/magenta)
    p.fillRect(13, 11, 1, 1, lArmColor);      // Viewer-right eye matches left arm (blue/cyan)
    p.fillRect(14, 11, 1, 1, white);
    p.fillRect(11, 14, 2, 1, darkEye);        // Mouth

    // Hat overlay (32..63, 0..15) with transparent windows showing face underneath!
    p.fillRect(40, 8, 8, 1, accent);          // Gold/yellow crown band on top of forehead
    p.fillRect(40, 9, 2, 1, accent);          // Asymmetric gem on viewer-left ONLY
    p.fillRect(56, 8, 8, 2, accent);          // Back crown band
    p.fillRect(32, 8, 8, 2, accent);          // Right band
    p.fillRect(48, 8, 8, 2, accent);          // Left band

    // Torso base (16..39, 16..31): Front (20,20,8,12), Back (32,20,8,12), Right (16,20,4,12), Left (28,20,4,12), Top (20,16,8,4), Bottom (28,16,8,4)
    p.fillRect(16, 16, 24, 16, frontShirt);
    p.fillRect(32, 20, 8, 12, backShirt);     // Back is a completely different color!
    p.fillRect(21, 21, 3, 3, accent);         // Asymmetric chest crest on viewer-LEFT side of front torso
    p.fillRect(25, 27, 2, 3, white);          // Asymmetric pocket on viewer-RIGHT lower front
    p.fillRect(34, 23, 4, 4, white);          // Bold white square on back

    // Jacket outer overlay (16..39, 32..47) — diagonal sash + collar leaving transparent gaps
    p.fillRect(20, 36, 2, 12, darkEye);       // Vertical lapel on viewer-LEFT front only
    p.fillRect(26, 36, 2, 12, darkEye);       // Vertical lapel on viewer-RIGHT front
    p.fillRect(20, 46, 8, 2, accent);         // Bottom belt on front jacket
    p.fillRect(32, 46, 8, 2, accent);         // Bottom belt on back jacket

    const int armW = slimVariant ? 3 : 4;
    // Right Arm base (40..55, 16..31) — Crimson / Magenta (viewer LEFT)
    p.fillRect(40, 16, 16, 16, rArmColor);
    p.fillRect(44, 28, armW, 4, faceSkin);    // Exposed hand at bottom
    // Right Sleeve overlay (40..55, 32..47) — bright accent cuff on Right Arm
    p.fillRect(40, 42, 16, 2, accent);

    // Left Arm base (32..47, 48..63) — Sapphire / Cyan (viewer RIGHT)
    p.fillRect(32, 48, 16, 16, lArmColor);
    p.fillRect(36, 60, armW, 4, faceSkin);    // Exposed hand at bottom
    // Left Sleeve overlay (48..63, 48..63) — crisp white armband high on Left Arm (different height -> asymmetric!)
    p.fillRect(48, 54, 16, 2, white);

    // Right Leg base (0..15, 16..31) — Brown / Indigo (viewer LEFT)
    p.fillRect(0, 16, 16, 16, rLegColor);
    p.fillRect(0, 29, 16, 3, darkEye);        // Boot
    // Right Pants overlay (0..15, 32..47) — bright knee stripe on Right Leg ONLY
    p.fillRect(0, 41, 16, 2, accent);

    // Left Leg base (16..31, 48..63) — Teal (viewer RIGHT)
    p.fillRect(16, 48, 16, 16, lLegColor);
    p.fillRect(16, 61, 16, 3, darkEye);       // Boot
    // Left Pants overlay (0..15, 48..63) — white boot cuff on Left Leg
    p.fillRect(0, 60, 16, 2, white);

    p.end();

    QByteArray rgba(64 * 64 * 4, '\0');
    for (int y = 0; y < 64; ++y) {
        std::memcpy(rgba.data() + y * 64 * 4, img.constScanLine(y), 64 * 4);
    }
    return hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64);
}

QImage buildLabeledSheet(const QString& title,
                         const QVector<QPair<QString, QImage>>& panels,
                         int cols) {
    if (panels.isEmpty()) return {};
    const int pw = panels[0].second.width();
    const int ph = panels[0].second.height();
    const int pad = 16;
    const int headerH = 42;
    const int labelH = 26;
    const int rows = (panels.size() + cols - 1) / cols;
    const int totalW = pad + cols * (pw + pad);
    const int totalH = headerH + pad + rows * (ph + labelH + pad);

    QImage out(totalW, totalH, QImage::Format_RGBA8888);
    out.fill(QColor("#14181F"));
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);

    QFont tf = p.font();
    tf.setPointSize(13);
    tf.setBold(true);
    p.setFont(tf);
    p.setPen(QColor("#F3F6FA"));
    p.drawText(QRect(pad, 8, totalW - pad * 2, headerH - 8), Qt::AlignVCenter | Qt::AlignLeft, title);

    QFont lf = p.font();
    lf.setPointSize(10);
    lf.setBold(false);
    p.setFont(lf);

    for (int i = 0; i < panels.size(); ++i) {
        const int r = i / cols;
        const int c = i % cols;
        const int x = pad + c * (pw + pad);
        const int y = headerH + pad + r * (ph + labelH + pad);
        p.setPen(QPen(QColor("#2E3746"), 1));
        p.setBrush(QColor("#1C222D"));
        p.drawRoundedRect(QRect(x, y, pw, ph + labelH), 8, 8);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(x, y, panels[i].second);
        p.setPen(QColor("#D2DCE8"));
        p.drawText(QRect(x + 4, y + ph, pw - 8, labelH), Qt::AlignCenter, panels[i].first);
    }
    p.end();
    return out;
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

bool isVirtualDisplay() {
    const QString disp = qEnvironmentVariable("DISPLAY");
    return !disp.isEmpty() && disp != ":0" && disp != ":0.0";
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
    const QString focusCmd = isVirtualDisplay()
        ? QString("xdotool windowraise %1 windowfocus %1").arg(winId)
        : QString("xdotool windowactivate %1").arg(winId);
    runCmd(QString("%1 mousemove --sync %2 %3 click %4 1")
               .arg(focusCmd).arg(px).arg(py).arg(doubleClick ? "--repeat 2 --delay 120" : ""), 5000);
}

void sendKeysToWindow(const QString& winId, const QString& xdotoolArgs) {
    if (winId.isEmpty()) return;
    const QString focusCmd = isVirtualDisplay()
        ? QString("xdotool windowraise %1 windowfocus %1").arg(winId)
        : QString("xdotool windowactivate %1").arg(winId);
    runCmd(QString("%1 %2").arg(focusCmd, xdotoolArgs), 5000);
}

} // namespace

void runVerifyM34(QApplication& app, hiko::AppState& state, hiko::MainWindow& win,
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
        std::cerr << "[M34-VERIFY] FAIL: " << msg.toStdString() << "\n" << std::flush;
        win.forceCloseWithoutPrompt();
        app.exit(1);
    };

    QElapsedTimer totalTimer;
    totalTimer.start();

    state.setOfflineMode(false);
    win.setSuppressModalPopups(true);
    win.resize(1320, 820);
    themeManager.applyTheme(&app, state.settings());
    QApplication::processEvents();

    // Wait for Java scan + Mojang version manifest
    waitUntil([&]() {
        return !state.javaService().isScanning() && !state.versionService().versions().isEmpty();
    }, 20000);
    std::cout << "[M34-VERIFY] Java runtimes: " << state.javaRuntimes().size()
              << ", Mojang versions: " << state.versionService().versions().size() << "\n" << std::flush;

    // Fetch loader metadata for Fabric 26.3, Fabric 1.21.1, Forge 1.20.1, NeoForge 1.21.1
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
        el.exec();
        QObject::disconnect(conn);
        return ver;
    };

    // Helper: download a single Modrinth JAR directly into mods/ (WITHOUT its dependencies, simulating manual import!)
    auto downloadSingleModrinthJar = [&](const QString& profId,
                                         const QString& projectId,
                                         const QString& mcVer,
                                         const QString& loaderStr,
                                         const QString& exactVersionId = QString()) -> QString {
        QVector<hiko::RemoteVersionInfo> vers;
        {
            QEventLoop vl;
            auto c = QObject::connect(&state.contentBrowserManager(), &hiko::ContentBrowserManager::versionsFinished,
                                      &vl, [&](hiko::ProviderId pid, const QString& rpid, const QVector<hiko::RemoteVersionInfo>& v, bool, bool, const QString&) {
                                          if (pid == hiko::ProviderId::Modrinth && rpid == projectId) { vers = v; vl.quit(); }
                                      });
            QTimer::singleShot(25000, &vl, &QEventLoop::quit);
            state.contentBrowserManager().fetchVersions(hiko::ProviderId::Modrinth, projectId, mcVer, loaderStr, true);
            vl.exec();
            QObject::disconnect(c);
        }
        const hiko::RemoteVersionInfo* chosen = nullptr;
        for (const auto& v : vers) {
            if (!exactVersionId.isEmpty() && v.versionId == exactVersionId) { chosen = &v; break; }
        }
        if (!chosen) {
            for (const auto& v : vers) {
                if (v.channel == hiko::RemoteReleaseChannel::Release && v.allowsDirectDownload && v.primaryFile()) {
                    chosen = &v;
                    break;
                }
            }
        }
        if (!chosen && !vers.isEmpty()) {
            for (const auto& v : vers) {
                if (v.allowsDirectDownload && v.primaryFile()) { chosen = &v; break; }
            }
        }
        if (!chosen || !chosen->primaryFile()) return {};

        const auto* pf = chosen->primaryFile();
        const auto* prof = state.findTarget(profId);
        if (!prof) return {};
        const QString destPath = prof->gameDir + "/mods/" + pf->fileName;
        QDir().mkpath(prof->gameDir + "/mods");

        hiko::DownloadManager dm;
        hiko::DownloadRequest req;
        req.url = pf->downloadUrl;
        req.destPath = destPath;
        req.expectedSha512 = pf->sha512;
        req.expectedSha1 = pf->sha1;
        req.expectedSize = pf->sizeBytes;
        req.label = pf->fileName;
        bool dlOk = false;
        {
            QEventLoop dl;
            QObject::connect(&dm, &hiko::DownloadManager::batchFinished, &dl, [&](const hiko::DownloadBatchResult& r) {
                dlOk = r.ok;
                dl.quit();
            });
            QTimer::singleShot(60000, &dl, &QEventLoop::quit);
            dm.startBatch({req}, false);
            dl.exec();
        }
        return dlOk ? destPath : QString();
    };

    // Helper: run MissingDependencyCoordinator + ContentTransactionService end-to-end
    auto runMissingDepInstall = [&](const QString& profId,
                                    const QString& singleModRel,
                                    hiko::MissingDependencyPlan* planOut,
                                    bool executeTransaction) -> bool {
        const auto* prof = state.findTarget(profId);
        if (!prof) return false;
        const auto snapNow = state.installedContentService().refreshProfileSync(profId, false);

        hiko::MissingDependencyCoordinator coord(&state.contentBrowserManager(), &state.installedContentService());
        hiko::MissingDependencyPlan plan;
        {
            QEventLoop rl;
            QObject::connect(&coord, &hiko::MissingDependencyCoordinator::resolutionFinished,
                             &rl, [&](const hiko::MissingDependencyPlan& p) { plan = p; rl.quit(); });
            QTimer::singleShot(45000, &rl, &QEventLoop::quit);
            coord.startResolution(*prof, snapNow, {}, singleModRel, {}, {}, {},
                                  hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta,
                                  state.isOfflineMode());
            rl.exec();
        }
        if (planOut) *planOut = plan;
        if (!plan.completed) return false;
        if (!executeTransaction) return true;
        if (plan.solverResult.hasBlockingConflicts || !plan.hasExecutableActions()) return false;

        hiko::ContentTransactionPlan txPlan;
        txPlan.profileId = profId;
        txPlan.summaryLabel = "Install Missing Dependencies";
        for (const auto& en : plan.localEnableActions) {
            if (!en.selected) continue;
            hiko::PlannedContentAction act;
            act.kind = hiko::PlannedActionKind::EnableDisabledDependency;
            act.project.contentType = hiko::ContentType::Mod;
            act.project.name = en.displayName;
            act.existingRelativePath = en.relativePath;
            act.existingVersion = en.version;
            act.existingWasDisabled = true;
            txPlan.actions.push_back(std::move(act));
        }
        for (const auto& act : plan.solverResult.actions) txPlan.actions.push_back(act);

        bool txOk = false;
        {
            QEventLoop tl;
            auto c = QObject::connect(&state.contentTransactionService(), &hiko::ContentTransactionService::transactionFinished,
                                      &tl, [&](const hiko::ContentTransactionResult& r) { txOk = r.ok; tl.quit(); });
            QTimer::singleShot(90000, &tl, &QEventLoop::quit);
            QString immErr;
            if (!state.contentTransactionService().startTransaction(txPlan, state.isOfflineMode(), &immErr)) {
                std::cerr << "[M34-VERIFY] startTransaction error: " << immErr.toStdString() << "\n";
                QObject::disconnect(c);
                return false;
            }
            tl.exec();
            QObject::disconnect(c);
        }
        if (txOk) state.installedContentService().refreshProfileSync(profId, false);
        return txOk;
    };

    // Helper: launch real Minecraft with KohikoDE kohikoctl Workspace 3 focus/restore, wait for ready marker, run optional live callback, stop cleanly
    auto launchRealMinecraft = [&](const QString& profId,
                                   const QStringList& expectedMarkers,
                                   int maxWaitSec,
                                   const std::function<void(const QString& winId, const QString& gameDir)>& onRunning = {}) -> bool {
        const auto* prof = state.findTarget(profId);
        if (!prof) return false;
        const QString gameDir = prof->gameDir;

        QString savedWs;
        bool switchedWs = false;
        auto focusMcWorkspace = [&]() {
            if (isVirtualDisplay()) return;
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
            if (!isVirtualDisplay()) QProcess::execute("kohikoctl", {"dispatch", "workspace", "3"});
        };
        auto restoreWorkspace = [&]() {
            if (isVirtualDisplay()) return;
            if (switchedWs && !savedWs.isEmpty() && savedWs != "0") {
                QProcess::execute("kohikoctl", {"dispatch", "workspace", savedWs});
                switchedWs = false;
            }
        };

        QString fullLog;
        bool failed = false;
        QString failReason;
        auto cLog = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::gameLogAdded,
                                     &app, [&](const QString& pid, const hiko::LogEntry& e) {
                                         if (pid == profId) {
                                             fullLog += e.message + "\n";
                                             if (e.message.contains("Backend library: LWJGL")
                                                 || e.message.contains("ImmediateWindowProvider")
                                                 || e.message.contains("Requested GL version")
                                                 || e.message.contains("Created window using SDL")) {
                                                 focusMcWorkspace();
                                             }
                                         }
                                     });
        auto cFail = QObject::connect(&state.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                                      &app, [&](const QString& pid, const QString& title, const QString& msg) {
                                          if (pid == profId) { failed = true; failReason = title + ": " + msg; }
                                      });

        const QSet<QString> preExistingWinIds = listAllX11WindowIds();

        QString err;
        if (!state.startInstallAndPlay(profId, &err)) {
            QObject::disconnect(cLog); QObject::disconnect(cFail);
            restoreWorkspace();
            std::cerr << "[M34-VERIFY] startInstallAndPlay failed: " << err.toStdString() << "\n";
            return false;
        }

        QString newMcWinId;
        const bool started = waitUntil([&]() {
            if (failed) return true;
            if (!state.launcherService().isRunningGame()) return false;
            const bool hasMenu = fullLog.contains("gui.png-atlas", Qt::CaseInsensitive)
                                 || fullLog.contains("mob_effects.png-atlas", Qt::CaseInsensitive)
                                 || fullLog.contains("Sound engine started", Qt::CaseInsensitive)
                                 || fullLog.contains("Creating pipeline for dimension", Qt::CaseInsensitive);
            if (!hasMenu) return false;
            if (!onRunning) return true;
            newMcWinId = findNewMinecraftX11WindowId(preExistingWinIds);
            return !newMcWinId.isEmpty();
        }, maxWaitSec * 1000);

        if (failed || !started) {
            std::cerr << "[M34-VERIFY] Launch failed/timeout for " << prof->name.toStdString()
                      << ": " << failReason.toStdString() << "\n";
            state.launcherService().stopRunningGame();
            waitUntil([&]() { return !state.launcherService().isBusy(); }, 10000);
            QObject::disconnect(cLog); QObject::disconnect(cFail);
            restoreWorkspace();
            return false;
        }

        focusMcWorkspace();
        waitMs(3000);
        if (onRunning) {
            if (newMcWinId.isEmpty()) newMcWinId = findNewMinecraftX11WindowId(preExistingWinIds);
            int wx = 0, wy = 0, ww = 0, wh = 0;
            getWindowGeometry(newMcWinId, wx, wy, ww, wh);
            std::cout << "[M34-VERIFY] Targeted NEW Minecraft window " << newMcWinId.toStdString()
                      << " (" << wx << "," << wy << " " << ww << "x" << wh << ")\n" << std::flush;
            onRunning(newMcWinId, gameDir);
        }

        // Read latest.log too in case markers appeared there
        QFile lf(gameDir + "/logs/latest.log");
        if (lf.open(QIODevice::ReadOnly)) {
            fullLog += "\n" + QString::fromUtf8(lf.readAll());
        }

        bool allMarkers = true;
        for (const QString& m : expectedMarkers) {
            if (!fullLog.contains(m, Qt::CaseInsensitive)) {
                std::cerr << "[M34-VERIFY] Missing expected game log marker '" << m.toStdString()
                          << "' for " << prof->name.toStdString() << "\n";
                allMarkers = false;
            }
        }

        state.launcherService().stopRunningGame();
        waitUntil([&]() { return !state.launcherService().isBusy(); }, 15000);
        QObject::disconnect(cLog); QObject::disconnect(cFail);
        restoreWorkspace();
        return allMarkers;
    };

    // ================= PART 1: AUTHENTIC DEFAULT SKINS & VISUAL VERIFICATION (§6) =================
    std::cout << "[M34-VERIFY] === PART 1: Acquire Official Default Minecraft Skins & Visual Skin Verification ===\n" << std::flush;
    {
        QString fetchErr;
        if (state.localSkinService().availableDefaultSkinCount() < 18) {
            bool done = false;
            QEventLoop fl;
            auto c1 = QObject::connect(&state.localSkinService(), &hiko::LocalSkinService::defaultSkinsUpdated,
                                       &fl, [&](int) { done = true; fl.quit(); });
            auto c2 = QObject::connect(&state.localSkinService(), &hiko::LocalSkinService::defaultSkinsFetchFailed,
                                       &fl, [&](const QString& e) { fetchErr = e; fl.quit(); });
            QTimer::singleShot(120000, &fl, &QEventLoop::quit);
            if (!state.localSkinService().acquireDefaultSkinsFromOfficialMinecraft(&state.versionService(), false, &fetchErr)) {
                QObject::disconnect(c1); QObject::disconnect(c2);
                failAndQuit("acquireDefaultSkinsFromOfficialMinecraft failed immediately: " + fetchErr);
                return;
            }
            fl.exec();
            QObject::disconnect(c1); QObject::disconnect(c2);
            if (!done || state.localSkinService().availableDefaultSkinCount() < 18) {
                failAndQuit("Failed extracting all 18 official default Minecraft skins: " + fetchErr);
                return;
            }
        }
        std::cout << "[M34-VERIFY] PASS: Extracted " << state.localSkinService().availableDefaultSkinCount()
                  << "/18 authentic official Minecraft default skins into isolated managed cache.\n" << std::flush;
    }

    // Create accounts: Steve default, Alex default, Asymmetric Classic custom, Asymmetric Slim custom
    const QString accSteveId = state.addLocalAccount("SteveVerify", "#72D6A0");
    const QString accAlexId  = state.addLocalAccount("AlexVerify", "#E99ABB");
    const QString accAsymCId = state.addLocalAccount("HikoAsymC", "#72D6A0");
    const QString accAsymSId = state.addLocalAccount("HikoAsymS", "#E99ABB");

    QString skErr;
    if (!state.localSkinService().setAccountStandardDefaultSkin(accSteveId, "steve", hiko::SkinModel::Classic, &skErr)
        || !state.localSkinService().setAccountStandardDefaultSkin(accAlexId, "alex", hiko::SkinModel::Slim, &skErr)) {
        failAndQuit("Failed setting standard default skins: " + skErr);
        return;
    }
    const QByteArray asymClassicPng = makeAsymmetricCustomSkinPng(false);
    const QByteArray asymSlimPng    = makeAsymmetricCustomSkinPng(true);
    if (!state.localSkinService().setAccountSkinFromBytes(accAsymCId, asymClassicPng, hiko::SkinModel::Classic, &skErr)
        || !state.localSkinService().setAccountSkinFromBytes(accAsymSId, asymSlimPng, hiko::SkinModel::Slim, &skErr)) {
        failAndQuit("Failed saving asymmetric custom skins: " + skErr);
        return;
    }

    // Capture authentic Steve & authentic Alex inside the real AccountSkinDialog!
    {
        hiko::AccountSkinDialog steveDlg(&state, state.accountRepository().findById(accSteveId), &win);
        steveDlg.show();
        snap("skin_01_authentic_steve_editor.png", &steveDlg);
        steveDlg.close();
    }
    {
        hiko::AccountSkinDialog alexDlg(&state, state.accountRepository().findById(accAlexId), &win);
        alexDlg.show();
        snap("skin_02_authentic_alex_editor.png", &alexDlg);
        alexDlg.close();
    }

    // Capture authentic default characters showcase (Steve, Alex, Ari, Kai, Noor, Zuri — all from official Mojang client JAR!)
    {
        struct DefSpec { QString id; QString label; hiko::SkinModel model; };
        const QVector<DefSpec> defs = {
            {"steve", "Steve (Classic 4px)", hiko::SkinModel::Classic},
            {"alex",  "Alex (Slim 3px)",     hiko::SkinModel::Slim},
            {"ari",   "Ari (Slim 3px)",      hiko::SkinModel::Slim},
            {"kai",   "Kai (Classic 4px)",   hiko::SkinModel::Classic},
            {"noor",  "Noor (Slim 3px)",     hiko::SkinModel::Slim},
            {"zuri",  "Zuri (Classic 4px)",  hiko::SkinModel::Classic}
        };
        QVector<QPair<QString, QImage>> panels;
        for (const auto& d : defs) {
            const QString pngPath = state.localSkinService().defaultSkinFilePath(d.id, d.model);
            QImage tex(pngPath);
            if (tex.isNull()) { failAndQuit("Missing authentic default texture for " + d.id); return; }
            QImage ren = hiko::SkinPreviewWidget::renderSkinToImage(tex, d.model, true, -26.0, 10.0, 220, 300, QColor("#1C222D"));
            panels.push_back({d.label, ren});
        }
        buildLabeledSheet("Authentic Official Minecraft Default Skins (v0.3.4 Z-Buffered 3D Renderer)", panels, 3)
            .save(outDir + "/skin_03_defaults_showcase.png");
    }

    // Capture Deliberately Asymmetric Custom Classic & Slim views (Front, 3/4, Back, Outer Layers OFF)
    auto saveViewSheet = [&](const QByteArray& pngBytes, hiko::SkinModel model, const QString& title, const QString& file) {
        QImage tex;
        tex.loadFromData(pngBytes, "PNG");
        QVector<QPair<QString, QImage>> panels = {
            {"Front (Outer Layers ON)",  hiko::SkinPreviewWidget::renderSkinToImage(tex, model, true,   0.0,  6.0, 220, 300, QColor("#1C222D"))},
            {"3/4 View (Outer Layers ON)", hiko::SkinPreviewWidget::renderSkinToImage(tex, model, true, -28.0, 10.0, 220, 300, QColor("#1C222D"))},
            {"Back (Outer Layers ON)",   hiko::SkinPreviewWidget::renderSkinToImage(tex, model, true, 180.0,  8.0, 220, 300, QColor("#1C222D"))},
            {"3/4 View (Outer Layers OFF)", hiko::SkinPreviewWidget::renderSkinToImage(tex, model, false,-28.0, 10.0, 220, 300, QColor("#1C222D"))}
        };
        buildLabeledSheet(title, panels, 4).save(outDir + "/" + file);
    };
    saveViewSheet(asymClassicPng, hiko::SkinModel::Classic,
                  "Asymmetric Custom Classic Skin (4px Arms) — Front / 3/4 / Back / Outer Layers Toggle",
                  "skin_04_asymmetric_classic_views_and_layers.png");
    saveViewSheet(asymSlimPng, hiko::SkinModel::Slim,
                  "Asymmetric Custom Slim Skin (3px Arms) — Front / 3/4 / Back / Outer Layers Toggle",
                  "skin_05_asymmetric_slim_views_and_layers.png");

    std::cout << "[M34-VERIFY] PASS: Saved all 5 authentic default & asymmetric custom skin preview screenshots.\n" << std::flush;

    // ================= PART 2: FABRIC 26.3 MISSING DEPENDENCY INSTALL + BROWSE SCREENSHOTS + LAUNCH =================
    std::cout << "[M34-VERIFY] === PART 2: Fabric 26.3 Missing Dependency Install & Live Launch ===\n" << std::flush;
    const QString fab26Ver = fetchLoader(hiko::LoaderType::Fabric, "26.3");
    if (fab26Ver.isEmpty()) { failAndQuit("Could not fetch Fabric loader version for MC 26.3"); return; }

    hiko::GameProfile pFab26;
    pFab26.name = "M34_Fabric_26_3";
    pFab26.mcVersion = "26.3";
    pFab26.loader = hiko::LoaderType::Fabric;
    pFab26.loaderVersion = fab26Ver;
    const QString idFab26 = state.addProfile(pFab26, true);
    state.setActiveAccount(accSteveId);

    // Import ONLY Iris Shaders for MC 26.3 (intentionally missing Sodium!)
    const QString iris26Path = downloadSingleModrinthJar(idFab26, "YL57xq9U", "26.3", "fabric");
    if (iris26Path.isEmpty()) { failAndQuit("Failed downloading Iris 26.3 JAR"); return; }

    const auto snap26Before = state.installedContentService().refreshProfileSync(idFab26, false);
    const auto miss26Before = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idFab26), snap26Before);
    if (miss26Before.missingCount() < 1) {
        failAndQuit("Expected Iris 26.3 to report missing dependency (sodium), found 0");
        return;
    }

    // Navigate Browse to Fabric 26.3 profile -> capture BEFORE screenshot + real MissingDependenciesDialog!
    state.setBrowseTargetProfileId(idFab26);
    win.navigateTo(hiko::MainWindow::PageBrowse);
    waitMs(700);
    snap("browse_01_missing_deps_detected.png");

    {
        hiko::MissingDependenciesDialog missDlg(&state, idFab26, QString(), &win);
        missDlg.show();
        waitUntil([&]() { return missDlg.isPlanReady(); }, 35000);
        snap("browse_02_missing_deps_dialog.png", &missDlg);
        missDlg.close();
    }

    hiko::MissingDependencyPlan plan26;
    if (!runMissingDepInstall(idFab26, QString(), &plan26, true)) {
        failAndQuit("Fabric 26.3 missing dependency installation failed");
        return;
    }
    const auto snap26After = state.installedContentService().refreshProfileSync(idFab26, false);
    const auto miss26After = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idFab26), snap26After);
    if (miss26After.hasAnyIssues()) {
        failAndQuit("Fabric 26.3 still reports missing dependencies after install!");
        return;
    }
    waitMs(400);
    snap("browse_03_missing_deps_resolved.png");
    std::cout << "[M34-VERIFY] PASS: Fabric 26.3 missing Sodium auto-installed; Missing Dep cleared ("
              << snap26After.mods.size() << " mods compatible).\n" << std::flush;

    if (!launchRealMinecraft(idFab26, {"iris", "sodium"}, 150)) {
        failAndQuit("Fabric 26.3 live Minecraft launch failed after missing-dependency install");
        return;
    }
    std::cout << "[M34-VERIFY] PASS: Fabric 26.3 real Minecraft launch verified (Iris + Sodium loaded).\n" << std::flush;

    // ================= PART 3: FABRIC 1.21.1 SHARED DEPENDENCY + CONFLICT CHECK + IN-GAME ASYMMETRIC SKINS =================
    std::cout << "[M34-VERIFY] === PART 3: Fabric 1.21.1 Shared Dependency, Conflict Safety & Real In-Game Skins ===\n" << std::flush;
    const QString fab21Ver = fetchLoader(hiko::LoaderType::Fabric, "1.21.1");
    if (fab21Ver.isEmpty()) { failAndQuit("Could not fetch Fabric loader version for MC 1.21.1"); return; }

    hiko::GameProfile pFab21;
    pFab21.name = "M34_Fabric_1_21_1";
    pFab21.mcVersion = "1.21.1";
    pFab21.loader = hiko::LoaderType::Fabric;
    pFab21.loaderVersion = fab21Ver;
    const QString idFab21 = state.addProfile(pFab21, true);

    // Import TWO real mods sharing Sodium: Iris (YL57xq9U) + Reese's Sodium Options (Bh37bMuy) WITHOUT Sodium!
    const QString iris21Path = downloadSingleModrinthJar(idFab21, "YL57xq9U", "1.21.1", "fabric");
    const QString rso21Path  = downloadSingleModrinthJar(idFab21, "Bh37bMuy", "1.21.1", "fabric");
    if (iris21Path.isEmpty() || rso21Path.isEmpty()) {
        failAndQuit("Failed downloading Iris / Reese's Sodium Options for Fabric 1.21.1");
        return;
    }

    const auto snap21Before = state.installedContentService().refreshProfileSync(idFab21, false);
    const auto miss21Before = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idFab21), snap21Before);
    bool sharedSodiumDetected = false;
    for (const auto& r : miss21Before.requirements) {
        if (r.depModId == "sodium" && r.requiredByDisplayNames.size() >= 2) sharedSodiumDetected = true;
    }
    if (!sharedSodiumDetected) {
        failAndQuit("Expected shared missing dependency 'sodium' required by both Iris and Reese's Sodium Options");
        return;
    }

    hiko::MissingDependencyPlan plan21;
    if (!runMissingDepInstall(idFab21, QString(), &plan21, true)) {
        failAndQuit("Fabric 1.21.1 shared missing-dependency installation failed");
        return;
    }
    const auto snap21After = state.installedContentService().refreshProfileSync(idFab21, false);
    const auto miss21After = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idFab21), snap21After);
    if (miss21After.hasAnyIssues()) {
        failAndQuit("Fabric 1.21.1 still reports missing dependencies after installing shared Sodium!");
        return;
    }
    std::cout << "[M34-VERIFY] PASS: Fabric 1.21.1 shared dependency (Iris + Reese's -> single Sodium) installed & cleared.\n" << std::flush;

    // Live Dependency Conflict Safety Check: drop synthetic mod requiring sodium >=99.0.0 + user config
    {
        const QString gDir = state.findTarget(idFab21)->gameDir;
        QDir().mkpath(gDir + "/config");
        const QString cfgFile = gDir + "/config/hiko_m34_safe.cfg";
        {
            QFile cf(cfgFile);
            if (cf.open(QIODevice::WriteOnly)) cf.write("safe=1\n");
        }
        const QString badModPath = gDir + "/mods/conflict_test.jar";
        hiko::ContentArchiveReader::createZipFromEntries(
            badModPath,
            {{"fabric.mod.json", R"({"schemaVersion":1,"id":"conflict_test","version":"1.0.0","name":"ConflictTest","depends":{"sodium":">=99.0.0"}})"}},
            {});

        hiko::MissingDependencyPlan conflictPlan;
        runMissingDepInstall(idFab21, QString(), &conflictPlan, false);
        if (!conflictPlan.solverResult.hasBlockingConflicts) {
            QFile::remove(badModPath);
            failAndQuit("Expected blocking conflict when mod requires sodium >=99.0.0!");
            return;
        }
        if (!QFileInfo::exists(cfgFile) || !QFileInfo::exists(iris21Path) || !QFileInfo::exists(rso21Path)) {
            QFile::remove(badModPath);
            failAndQuit("Conflict check altered existing mods or configs!");
            return;
        }
        QFile::remove(badModPath);
        state.installedContentService().refreshProfileSync(idFab21, false);
        std::cout << "[M34-VERIFY] PASS: Dependency conflict detected cleanly with existing mods & config preserved.\n" << std::flush;
    }

    // Install CustomSkinLoader 15.1-Universal so we can verify real in-game third-person rendering of BOTH asymmetric skins!
    const QString csl21Path = downloadSingleModrinthJar(idFab21, hiko::LocalSkinService::customSkinLoaderModrinthProjectId(), "1.21.1", "fabric");
    if (csl21Path.isEmpty()) { failAndQuit("Failed downloading CustomSkinLoader for Fabric 1.21.1"); return; }
    state.installedContentService().refreshProfileSync(idFab21, false);

    // Pre-write deterministic guiScale:2 + tutorialStep:none + onboardAccessibility:false into options.txt
    {
        QFile opt(state.findTarget(idFab21)->gameDir + "/options.txt");
        if (opt.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            opt.write("guiScale:2\ntutorialStep:none\nonboardAccessibility:false\npauseOnLostFocus:false\nrenderDistance:4\nsimulationDistance:4\n");
        }
    }

    // Launch #2A: Asymmetric Custom Classic Skin (HikoAsymC) — create world, clear foliage, F5 front third-person F2 screenshot!
    state.setActiveAccount(accAsymCId);
    bool classicShotSaved = false;
    if (!launchRealMinecraft(idFab21, {"iris", "reeses-sodium-options", "sodium"}, 160,
                             [&](const QString& winId, const QString& gDir) {
        auto logHas = [&](const QString& needle) {
            QFile lf(gDir + "/logs/latest.log");
            if (!lf.open(QIODevice::ReadOnly)) return false;
            return QString::fromUtf8(lf.readAll()).contains(needle, Qt::CaseInsensitive);
        };
        waitUntil([&]() { return logHas("Creating pipeline for dimension") || logHas("gui.png-atlas"); }, 25000);
        waitMs(2200);
        if (!isVirtualDisplay()) QProcess::execute("kohikoctl", {"dispatch", "workspace", "3"});
        waitMs(450);
        int wx = 0, wy = 0, ww = 0, wh = 0;
        getWindowGeometry(winId, wx, wy, ww, wh);
        const int spY = wh / 4 + 116; // Exact TitleScreen Singleplayer Y at guiScale:2
        const int contentTop = 48 + qMax(0, static_cast<int>(((wh - 114) - 234) / 6.0));
        const int gmY = contentTop + 102; // Exact CreateWorldScreen Game Mode Y at guiScale:2
        const int cnwX = ww / 2 - 158;
        const int cnwY = wh - 33;

        clickWindowPx(winId, ww / 2, 18);  waitMs(300);  // Focus window safely without hitting buttons
        clickWindowPx(winId, ww / 2, spY); waitMs(1500); // Singleplayer -> Create New World
        clickWindowPx(winId, ww / 2, gmY); waitMs(350);  // Game Mode: Hardcore
        clickWindowPx(winId, ww / 2, gmY); waitMs(350);  // Game Mode: Creative
        clickWindowPx(winId, cnwX, cnwY);  waitMs(2000); // Create New World!
        if (!logHas("Preparing start region") && !logHas("recipes")) {
            clickWindowPx(winId, ww / 2 - 158, wh - 42);
            waitMs(2000);
        }
        if (!logHas("Preparing start region") && !logHas("recipes") && !logHas("joined the game")) {
            runCmd("scrot -o '" + outDir + "/debug_stuck_classic.png'", 5000);
        }
        const bool startedGen = waitUntil([&]() {
            return logHas("Preparing start region") || logHas("recipes") || logHas("joined the game");
        }, 12000);
        const bool joined = startedGen && waitUntil([&]() {
            return logHas("joined the game") || logHas("logged in with entity id");
        }, 55000);
        if (!joined) {
            std::cerr << "[M34-VERIFY] Timed out joining Classic skin world! Saved debug_stuck_classic.png\n";
            return;
        }
        waitUntil([&]() { return logHas("Started 1 worker threads"); }, 12000);
        waitMs(2500);
        if (!isVirtualDisplay()) QProcess::execute("kohikoctl", {"dispatch", "workspace", "3"});
        waitMs(350);

        auto sendChat = [&](const QString& cmd) {
            sendKeysToWindow(winId, "key t"); waitMs(400);
            sendKeysToWindow(winId, QString("type --delay 20 '%1'").arg(cmd)); waitMs(250);
            sendKeysToWindow(winId, "key Return"); waitMs(650);
        };

        // Clear a wide 21x9x21 sunlit stone stage around player & 3rd-person camera so skin is 100% unobstructed head-to-toe!
        sendChat("/time set noon");
        sendChat("/weather clear");
        sendChat("/fill ~-10 ~ ~-10 ~10 ~8 ~10 minecraft:air");
        sendChat("/fill ~-10 ~-1 ~-10 ~10 ~-1 ~10 minecraft:smooth_stone");
        sendChat("/clear @s");
        sendChat("/tp @s ~ ~ ~ 0 0");
        waitMs(600);

        // Press F5 twice for front-facing third-person view, then F2 for Minecraft screenshot!
        sendKeysToWindow(winId, "key F5"); waitMs(700);
        sendKeysToWindow(winId, "key F5"); waitMs(1200);
        sendKeysToWindow(winId, "key F2"); waitMs(1800);

        const auto shots = QDir(gDir + "/screenshots").entryInfoList({"*.png"}, QDir::Files, QDir::Time);
        if (!shots.isEmpty()) {
            QFile::remove(outDir + "/in_game_01_asymmetric_classic_comparison.png");
            classicShotSaved = QFile::copy(shots.first().absoluteFilePath(),
                                           outDir + "/in_game_01_asymmetric_classic_comparison.png");
        }

        // Save and Quit cleanly so the cleared world is persisted for the Slim skin launch
        sendKeysToWindow(winId, "key Escape"); waitMs(700);
        clickWindowPx(winId, ww / 2, static_cast<int>(wh * 0.72));
        waitUntil([&]() {
            return logHas("Stopping server") || logHas("All dimensions are saved");
        }, 12000);
        waitMs(1000);
    })) {
        failAndQuit("Fabric 1.21.1 Classic asymmetric skin launch failed");
        return;
    }
    if (!classicShotSaved) { failAndQuit("Failed capturing in-game F2 screenshot for Asymmetric Classic skin"); return; }

    // Launch #2B: Asymmetric Custom Slim Skin (HikoAsymS) — open the same cleared world, F5 front third-person F2!
    state.setActiveAccount(accAsymSId);
    bool slimShotSaved = false;
    if (!launchRealMinecraft(idFab21, {"iris", "sodium"}, 120,
                             [&](const QString& winId, const QString& gDir) {
        auto logHas = [&](const QString& needle) {
            QFile lf(gDir + "/logs/latest.log");
            if (!lf.open(QIODevice::ReadOnly)) return false;
            return QString::fromUtf8(lf.readAll()).contains(needle, Qt::CaseInsensitive);
        };
        const auto prevShots = QDir(gDir + "/screenshots").entryList({"*.png"}, QDir::Files);
        waitUntil([&]() { return logHas("Creating pipeline for dimension") || logHas("gui.png-atlas"); }, 25000);
        waitMs(2200);
        if (!isVirtualDisplay()) QProcess::execute("kohikoctl", {"dispatch", "workspace", "3"});
        waitMs(450);
        int wx = 0, wy = 0, ww = 0, wh = 0;
        getWindowGeometry(winId, wx, wy, ww, wh);
        const int spY = wh / 4 + 116;
        for (int attempt = 0; attempt < 3; ++attempt) {
            clickWindowPx(winId, ww / 2, 18); waitMs(250);
            clickWindowPx(winId, ww / 2, spY); waitMs(1600); // Singleplayer
            clickWindowPx(winId, ww / 2, 132, true); waitMs(1400); // Double-click top world row!
            if (logHas("Preparing start region") || logHas("joined the game")) break;
            clickWindowPx(winId, ww / 2 - 154, wh - 56); waitMs(1000); // Fallback "Play Selected World"
            if (logHas("Preparing start region") || logHas("joined the game")) break;
        }
        const bool joined = waitUntil([&]() {
            return logHas("joined the game") || logHas("logged in with entity id");
        }, 55000);
        if (!joined) {
            runCmd("scrot -o '" + outDir + "/debug_stuck_slim.png'", 5000);
            std::cerr << "[M34-VERIFY] Timed out joining Slim skin world!\n";
            return;
        }
        waitUntil([&]() { return logHas("Started 1 worker threads"); }, 12000);
        waitMs(2500);
        if (!isVirtualDisplay()) QProcess::execute("kohikoctl", {"dispatch", "workspace", "3"});
        waitMs(350);

        auto sendChat = [&](const QString& cmd) {
            sendKeysToWindow(winId, "key t"); waitMs(400);
            sendKeysToWindow(winId, QString("type --delay 20 '%1'").arg(cmd)); waitMs(250);
            sendKeysToWindow(winId, "key Return"); waitMs(650);
        };
        sendChat("/time set noon");
        sendChat("/weather clear");
        sendChat("/fill ~-10 ~ ~-10 ~10 ~8 ~10 minecraft:air");
        sendChat("/fill ~-10 ~-1 ~-10 ~10 ~-1 ~10 minecraft:smooth_stone");
        sendChat("/clear @s");
        sendChat("/tp @s ~ ~ ~ 0 0");
        waitMs(600);

        sendKeysToWindow(winId, "key F5"); waitMs(700);
        sendKeysToWindow(winId, "key F5"); waitMs(1200);
        sendKeysToWindow(winId, "key F2"); waitMs(1800);

        const auto shots = QDir(gDir + "/screenshots").entryInfoList({"*.png"}, QDir::Files, QDir::Time);
        for (const auto& s : shots) {
            if (!prevShots.contains(s.fileName())) {
                QFile::remove(outDir + "/in_game_02_asymmetric_slim_comparison.png");
                slimShotSaved = QFile::copy(s.absoluteFilePath(),
                                            outDir + "/in_game_02_asymmetric_slim_comparison.png");
                break;
            }
        }
    })) {
        failAndQuit("Fabric 1.21.1 Slim asymmetric skin launch failed");
        return;
    }
    if (!slimShotSaved) { failAndQuit("Failed capturing in-game F2 screenshot for Asymmetric Slim skin"); return; }
    std::cout << "[M34-VERIFY] PASS: Real in-game third-person screenshots saved for both Asymmetric Classic & Slim skins.\n" << std::flush;

    // ================= PART 4: FORGE 1.20.1 MISSING DEPENDENCY INSTALL + LIVE LAUNCH =================
    std::cout << "[M34-VERIFY] === PART 4: Forge 1.20.1 Missing Dependency Install & Live Launch ===\n" << std::flush;
    // Ensure managed Java 17 is available if no system Java 17 exists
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

    const QString forge20Ver = fetchLoader(hiko::LoaderType::Forge, "1.20.1");
    if (forge20Ver.isEmpty()) { failAndQuit("Could not fetch Forge version for 1.20.1"); return; }

    hiko::GameProfile pForge20;
    pForge20.name = "M34_Forge_1_20_1";
    pForge20.mcVersion = "1.20.1";
    pForge20.loader = hiko::LoaderType::Forge;
    pForge20.loaderVersion = forge20Ver;
    const QString idForge20 = state.addProfile(pForge20, true);
    state.setActiveAccount(accSteveId);

    // Import Waystones Forge 1.20.1 WITHOUT Balm!
    if (downloadSingleModrinthJar(idForge20, "LOpKHB2A", "1.20.1", "forge").isEmpty()) {
        failAndQuit("Failed downloading Waystones Forge 1.20.1");
        return;
    }
    const auto snapFBefore = state.installedContentService().refreshProfileSync(idForge20, false);
    const auto missFBefore = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idForge20), snapFBefore);
    if (missFBefore.missingCount() < 1) {
        failAndQuit("Expected Waystones Forge 1.20.1 to report missing Balm");
        return;
    }
    if (!runMissingDepInstall(idForge20, QString(), nullptr, true)) {
        failAndQuit("Forge 1.20.1 missing dependency (Balm) installation failed");
        return;
    }
    const auto snapFAfter = state.installedContentService().refreshProfileSync(idForge20, false);
    if (hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idForge20), snapFAfter).hasAnyIssues()) {
        failAndQuit("Forge 1.20.1 still reports missing dependencies after Balm install");
        return;
    }
    if (!launchRealMinecraft(idForge20, {"waystones", "balm"}, 180)) {
        failAndQuit("Forge 1.20.1 live Minecraft launch failed after missing-dependency install");
        return;
    }
    std::cout << "[M34-VERIFY] PASS: Forge 1.20.1 missing Balm auto-installed & real launch verified.\n" << std::flush;

    // ================= PART 5: NEOFORGE 1.21.1 MISSING DEPENDENCY INSTALL + LIVE LAUNCH =================
    std::cout << "[M34-VERIFY] === PART 5: NeoForge 1.21.1 Missing Dependency Install & Live Launch ===\n" << std::flush;
    const QString neo21Ver = fetchLoader(hiko::LoaderType::NeoForge, "1.21.1");
    if (neo21Ver.isEmpty()) { failAndQuit("Could not fetch NeoForge version for 1.21.1"); return; }

    hiko::GameProfile pNeo21;
    pNeo21.name = "M34_NeoForge_1_21_1";
    pNeo21.mcVersion = "1.21.1";
    pNeo21.loader = hiko::LoaderType::NeoForge;
    pNeo21.loaderVersion = neo21Ver;
    const QString idNeo21 = state.addProfile(pNeo21, true);

    // Import Waystones NeoForge 1.21.1 WITHOUT Balm!
    if (downloadSingleModrinthJar(idNeo21, "LOpKHB2A", "1.21.1", "neoforge").isEmpty()) {
        failAndQuit("Failed downloading Waystones NeoForge 1.21.1");
        return;
    }
    const auto snapNBefore = state.installedContentService().refreshProfileSync(idNeo21, false);
    const auto missNBefore = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idNeo21), snapNBefore);
    if (missNBefore.missingCount() < 1) {
        failAndQuit("Expected Waystones NeoForge 1.21.1 to report missing Balm");
        return;
    }
    if (!runMissingDepInstall(idNeo21, QString(), nullptr, true)) {
        failAndQuit("NeoForge 1.21.1 missing dependency (Balm) installation failed");
        return;
    }
    const auto snapNAfter = state.installedContentService().refreshProfileSync(idNeo21, false);
    if (hiko::MissingDependencyService::analyzeProfileMissingDependencies(*state.findTarget(idNeo21), snapNAfter).hasAnyIssues()) {
        failAndQuit("NeoForge 1.21.1 still reports missing dependencies after Balm install");
        return;
    }
    if (!launchRealMinecraft(idNeo21, {"waystones", "balm"}, 180)) {
        failAndQuit("NeoForge 1.21.1 live Minecraft launch failed after missing-dependency install");
        return;
    }
    std::cout << "[M34-VERIFY] PASS: NeoForge 1.21.1 missing Balm auto-installed & real launch verified.\n" << std::flush;

    std::cout << "[M34-VERIFY] === ALL v0.3.4 VERIFICATIONS PASSED in "
              << QString::number(totalTimer.elapsed() / 1000.0, 'f', 1).toStdString()
              << "s ===\n" << std::flush;

    win.forceCloseWithoutPrompt();
    app.quit();
}
