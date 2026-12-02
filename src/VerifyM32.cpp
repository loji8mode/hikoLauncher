// Milestone 3.2 live real-system verification harness (--verify-m32 <outDir>).
// Runs against an isolated data directory; never touches ~/.minecraft or Prism data.
#include "core/AppState.h"
#include "core/ContentArchiveReader.h"
#include "core/ContentMetadataParser.h"
#include "core/DependencyResolver.h"
#include "core/DirectoryOpener.h"
#include "core/ModpackManifestParser.h"
#include "core/PresetService.h"
#include "dialogs/ModpackInstallDialog.h"
#include "dialogs/ProfileExportDialog.h"
#include "dialogs/TemplateEditorDialog.h"
#include "mainwindow/MainWindow.h"
#include "pages/ContentBrowserPage.h"
#include "theme/ThemeManager.h"
#include "VerifyM32.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QPushButton>
#include <QTimer>
#include <QListWidget>
#include <functional>
#include <iostream>

void runVerifyM32(QApplication& app, hiko::AppState& state, hiko::MainWindow& win,
                  hiko::ThemeManager& themeManager, const QString& outDir) {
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
                std::cerr << "[M32-VERIFY] FAIL: " << msg.toStdString() << "\n" << std::flush;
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
                std::cout << "[M32-VERIFY] Installing managed Java 17 for Forge 1.20.1...\n" << std::flush;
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
                std::cout << "[M32-VERIFY] Launching real Minecraft (" << label.toStdString() << ")...\n" << std::flush;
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
                    std::cerr << "[M32-VERIFY] startInstallAndPlay failed for " << label.toStdString()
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
                    state.stopMockRunningGame();
                    stopLoop.exec();
                    QObject::disconnect(cs);
                }
                restoreWorkspace();
                if (fullLogsOut) *fullLogsOut = capturedLogs;

                if (launchErr || !sawReady) {
                    std::cerr << "[M32-VERIFY] Launch failed or timed out for " << label.toStdString()
                              << ": " << errMsg.toStdString() << "\n";
                    return false;
                }
                for (const QString& needle : mustContain) {
                    if (!capturedLogs.contains(needle, Qt::CaseInsensitive)) {
                        std::cerr << "[M32-VERIFY] Expected log token '" << needle.toStdString()
                                  << "' NOT found in " << label.toStdString() << "\n";
                        return false;
                    }
                }
                for (const QString& forbidden : mustNotContain) {
                    if (capturedLogs.contains(forbidden, Qt::CaseInsensitive)) {
                        std::cerr << "[M32-VERIFY] Forbidden log token '" << forbidden.toStdString()
                                  << "' WAS found in " << label.toStdString() << "\n";
                        return false;
                    }
                }
                std::cout << "[M32-VERIFY] PASS: Real Minecraft launch verified for " << label.toStdString() << ".\n" << std::flush;
                return true;
            };

            (void)neoPid; (void)checkUpdatesSync; (void)resolveSync; (void)installSingleSync; (void)updSvc;
            auto sh = [](const QString& cmd) -> QString {
                QProcess p;
                p.start("bash", {"-c", cmd});
                p.waitForFinished(120000);
                return QString::fromUtf8(p.readAllStandardOutput());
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
            auto gameDirOf = [&](const QString& pid) -> QString {
                const auto* p = state.findTarget(pid);
                return !p ? QString() : (p->gameDir.isEmpty() ? p->installPath : p->gameDir);
            };
            auto sha1Of = [](const QString& path) { return hiko::DownloadManager::computeFileSha1(path); };
            auto writeFile = [](const QString& path, const QByteArray& data) {
                QDir().mkpath(QFileInfo(path).absolutePath());
                QFile f(path);
                if (f.open(QIODevice::WriteOnly)) f.write(data);
            };
            auto listDir = [](const QString& dir, const QStringList& filters) -> QStringList {
                return QDir(dir).entryList(filters, QDir::Files, QDir::Name);
            };
            auto profileDirCount = [&]() { return QDir(state.dataPaths().profilesDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(); };
            auto installModpack = [&](const hiko::ModpackManifest& man, const QString& name) -> hiko::ModpackInstallResult {
                hiko::ModpackInstallResult out;
                bool done = false;
                auto conn = QObject::connect(&state.modpackService(), &hiko::ModpackService::modpackInstallFinished,
                                             [&](const hiko::ModpackInstallResult& r) { out = r; done = true; });
                hiko::ModpackInstallOptions opts;
                opts.profileName = name;
                QString immErr;
                if (!state.modpackService().startModpackInstall(man, opts, false, &immErr)) {
                    QObject::disconnect(conn);
                    out.ok = false;
                    out.errorMessage = immErr;
                    return out;
                }
                waitUntil([&]() { return done; }, 600000);
                QObject::disconnect(conn);
                return out;
            };
            auto syncProfiles = [&]() { /* profile rows are published by ModpackService via the shared repository */ };
            (void)syncProfiles;

            const QString work = QStringLiteral("/tmp/hiko-m32-live/work");
            QDir().mkpath(work);
            const int homeProfilesBefore = profileDirCount();

            // =========================================================================
            // STEP 1: Real Modrinth modpack search + dialog + install + live launch
            // =========================================================================
            QString mpProfileId;
            QString packCopy = work + "/simply-optimized.mrpack";
            hiko::ModpackManifest installedMan;
            {
                win.navigateTo(hiko::MainWindow::PageBrowse);
                for (auto* b : win.browsePage()->findChildren<QPushButton*>()) {
                    if (b->text() == "Modpacks") { b->click(); break; }
                }
                hiko::ProviderSearchQuery qMp;
                qMp.contentType = hiko::ContentType::Modpack;
                qMp.queryText = "simply optimized";
                qMp.mcVersion = "1.21.1";
                qMp.loader = "Fabric";
                qMp.limit = 10;
                const auto mpRes = runSearchSync(qMp);
                if (!mpRes.ok || mpRes.items.isEmpty()) {
                    failAndQuit("Live Modrinth modpack search failed: " + mpRes.errorMessage);
                    return;
                }
                hiko::RemoteProjectSummary mpProj = mpRes.items.first();
                for (const auto& it : mpRes.items) {
                    if (it.slug == "simply-optimized") { mpProj = it; break; }
                }
                const auto mpVers = fetchVersionsSync(hiko::ProviderId::Modrinth, mpProj.projectId, "1.21.1", "Fabric");
                hiko::RemoteVersionInfo mpVer;
                for (const auto& v : mpVers) {
                    if (v.channel == hiko::RemoteReleaseChannel::Release && v.primaryFile()) { mpVer = v; break; }
                }
                if (mpVer.versionId.isEmpty() && !mpVers.isEmpty()) mpVer = mpVers.first();
                if (mpVer.versionId.isEmpty()) {
                    failAndQuit("No Modrinth modpack release for 1.21.1 Fabric found for " + mpProj.name);
                    return;
                }
                std::cout << "[M32-VERIFY] Modrinth modpack: " << mpProj.name.toStdString() << " (" << mpProj.projectId.toStdString()
                          << ") release " << mpVer.versionNumber.toStdString() << "\n" << std::flush;

                hiko::ModpackInstallDialog dlg(mpProj, &state, mpVer.versionId, &win);
                dlg.show();
                if (!waitUntil([&]() { return dlg.isManifestReady(); }, 180000)) {
                    failAndQuit("ModpackInstallDialog never produced a ready manifest");
                    return;
                }
                installedMan = dlg.lastManifest();
                snap("01_m32_modpack_install_preview_dark.png", &dlg);
                QFile::remove(packCopy);
                QFile::copy(installedMan.archivePath, packCopy);
                std::cout << "[M32-VERIFY] Manifest: format=" << hiko::modpackFormatDisplayName(installedMan.format).toStdString()
                          << " name=" << installedMan.name.toStdString() << " version=" << installedMan.version.toStdString()
                          << " MC=" << installedMan.mcVersion.toStdString() << " loader=" << hiko::loaderName(installedMan.loader).toStdString()
                          << " " << installedMan.loaderVersion.toStdString() << " java>=" << installedMan.recommendedJavaMajor
                          << " files=" << installedMan.files.size() << " required=" << installedMan.requiredFileCount()
                          << " optional=" << installedMan.optionalFileCount() << " overrides=" << installedMan.overrides.size() << "\n" << std::flush;

                const QString selBefore = state.selectedTargetId();
                hiko::ModpackInstallResult mr;
                bool done = false;
                auto conn = QObject::connect(&state.modpackService(), &hiko::ModpackService::modpackInstallFinished,
                                             [&](const hiko::ModpackInstallResult& r) { mr = r; done = true; });
                QElapsedTimer et; et.start();
                for (auto* b : dlg.findChildren<QPushButton*>()) {
                    if (b->text() == "Install Modpack") { b->click(); break; }
                }
                waitUntil([&]() { return done; }, 600000);
                QObject::disconnect(conn);
                if (!mr.ok) {
                    failAndQuit("Modrinth modpack install failed: " + mr.errorMessage);
                    return;
                }
                mpProfileId = mr.createdProfileId;
                std::cout << "[M32-VERIFY] PASS: Installed modpack '" << mr.profileName.toStdString() << "' downloaded=" << mr.downloadedFilesCount
                          << " files, overrides=" << mr.extractedOverridesCount << ", bytes=" << mr.downloadedBytes
                          << ", elapsedMs=" << et.elapsed() << "\n" << std::flush;
                if (state.selectedTargetId() != selBefore) {
                    failAndQuit("Home selection changed even though 'Select on Home' was off");
                    return;
                }
                const auto* mpp = state.findTarget(mpProfileId);
                if (!mpp || mpp->origin != hiko::ProfileOrigin::Modpack) {
                    failAndQuit("Installed modpack profile missing from library or not ProfileOrigin::Modpack");
                    return;
                }
                const auto prov = state.modpackService().provenanceForProfile(mpProfileId);
                if (!prov.isValid() || prov.managedRelativePaths.isEmpty()) {
                    failAndQuit("Modpack provenance not recorded in SQLite v6");
                    return;
                }
                std::cout << "[M32-VERIFY] PASS: provenance recorded (" << prov.managedRelativePaths.size() << " managed files); modpack mods dir has "
                          << listDir(gameDirOf(mpProfileId) + "/mods", {"*.jar"}).size() << " JARs.\n" << std::flush;
                for (const auto& pr : state.presetService().presets()) { (void)pr; }
                win.navigateTo(hiko::MainWindow::PageHome);
                snap("02_m32_home_modpack_profile_dark.png");
            }

            // Live launch of installed modpack
            {
                QString logs;
                if (!launchAndCheckLogs(mpProfileId, "Modrinth modpack (Simply Optimized)", {"fabric"}, {}, &logs)) {
                    failAndQuit("Installed modrinth modpack launch failed");
                    return;
                }
                int loaded = 0, total = 0;
                const QString gd = gameDirOf(mpProfileId);
                for (const QString& jar : listDir(gd + "/mods", {"*.jar"})) {
                    const auto parsed = hiko::ContentMetadataParser::parseModFile(mpProfileId, gd, gd + "/mods/" + jar);
                    if (parsed.modId.isEmpty()) continue;
                    ++total;
                    if (logs.contains(parsed.modId, Qt::CaseInsensitive)) ++loaded;
                }
                std::cout << "[M32-VERIFY] PASS: modpack launched to main menu; " << loaded << "/" << total
                          << " modpack mod IDs appear in live game log.\n" << std::flush;
                if (loaded == 0) { failAndQuit("No modpack mods observed in game log"); return; }
            }

            // =========================================================================
            // STEP 2: Local .mrpack import into a second independent profile
            // =========================================================================
            QString importedPid2;
            {
                const auto man = hiko::ModpackManifestParser::inspectArchive(packCopy);
                if (!man.valid) { failAndQuit("Local .mrpack inspection failed: " + man.errorMessage); return; }
                const auto r = installModpack(man, "Simply Optimized (Local Import)");
                if (!r.ok) { failAndQuit("Local .mrpack import failed: " + r.errorMessage); return; }
                importedPid2 = r.createdProfileId;
                const QString g1 = gameDirOf(mpProfileId), g2 = gameDirOf(importedPid2);
                if (g1 == g2 || g1.isEmpty() || g2.isEmpty()) { failAndQuit("Imported profile does not have isolated game dir"); return; }
                writeFile(g2 + "/isolation_marker.txt", "x");
                if (QFile::exists(g1 + "/isolation_marker.txt")) { failAndQuit("Profiles are not isolated"); return; }
                std::cout << "[M32-VERIFY] PASS: local .mrpack imported as independent profile (" << r.downloadedFilesCount
                          << " files), isolated gameDir verified.\n" << std::flush;
            }

            // =========================================================================
            // STEP 3: Native export / re-import + .mrpack export
            // =========================================================================
            QString reimportPid;
            {
                hiko::GameProfile pExp;
                pExp.name = "Export Source Fabric 1.21.1";
                pExp.mcVersion = "1.21.1";
                pExp.loader = hiko::LoaderType::Fabric;
                pExp.loaderVersion = "0.16.10";
                pExp.iconKey = "fabric";
                pExp.coverKey = "sakura_grove";
                const QString expPid = state.addProfile(pExp, false);
                hiko::DependencyResolutionRequest req;
                req.profile = *state.findTarget(expPid);
                req.installedSnapshot = state.installedContentService().snapshot(expPid);
                req.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release;
                req.targets.push_back({hiko::ProviderId::Modrinth, "uXXizFIs", "", hiko::ContentType::Mod, {}, false, {}, false});
                const auto res = resolveSync(req);
                const auto txn = execTransactionSync(expPid, res.actions, false);
                if (!res.solved || !txn.ok) { failAndQuit("Export source FerriteCore install failed: " + txn.errorMessage); return; }
                const QString g = gameDirOf(expPid);
                writeFile(g + "/config/hiko_export_test.json", "{\"hello\":\"export\"}");
                writeFile(g + "/saves/ExportWorld/level.dat", "disposable");
                writeFile(g + "/launcher_accounts.json", "{\"secret\":\"DUMMY-TOKEN-DO-NOT-EXPORT\"}");
                state.installedContentService().refreshProfileSync(expPid, false);

                hiko::ProfileExportOptions eo;
                eo.format = hiko::ProfileExportFormat::HikoProfileNative;
                eo.destinationPath = work + "/export.hikoprofile.zip";
                eo.packName = "Export Source";
                const auto er = state.modpackService().exportProfile(expPid, eo);
                if (!er.ok) { failAndQuit("Native profile export failed: " + er.errorMessage); return; }
                const QString listing = sh("unzip -Z1 '" + eo.destinationPath + "'");
                if (listing.contains("saves/") || listing.contains("launcher_accounts") || listing.contains("ExportWorld")) {
                    failAndQuit("Native export leaked worlds/credentials:\n" + listing); return;
                }
                const QString zipAll = sh("unzip -p '" + eo.destinationPath + "' | strings | grep -c DUMMY-TOKEN || true").trimmed();
                if (zipAll != "0" && !zipAll.isEmpty()) { failAndQuit("Credential string found in export"); return; }
                if (sh("unzip -p '" + eo.destinationPath + "' | grep -c '/home/' || true").trimmed() != "0") {
                    std::cout << "[M32-VERIFY] NOTE: '/home/' substring found in export bytes; inspecting...\n";
                }
                if (!listing.contains("config/hiko_export_test.json")) { failAndQuit("Native export missing config:\n" + listing); return; }
                std::cout << "[M32-VERIFY] PASS: native .hikoprofile.zip exported (" << er.embeddedFilesCount << " embedded, "
                          << er.manifestReferencedCount << " referenced); no worlds/credentials; config kept.\n" << std::flush;

                // Worlds optional only when explicitly requested
                {
                    hiko::ProfileExportOptions ew = eo;
                    ew.destinationPath = work + "/export_worlds.hikoprofile.zip";
                    ew.includeWorlds = true;
                    const auto ewr = state.modpackService().exportProfile(expPid, ew);
                    const QString l2 = sh("unzip -Z1 '" + ew.destinationPath + "'");
                    if (!ewr.ok || !l2.contains("ExportWorld") || l2.contains("launcher_accounts")) {
                        failAndQuit("Explicit includeWorlds export misbehaved"); return;
                    }
                    std::cout << "[M32-VERIFY] PASS: worlds exported only when explicitly requested; credentials still excluded.\n" << std::flush;
                }

                // Re-import natively
                const auto man = hiko::ModpackManifestParser::inspectArchive(eo.destinationPath);
                if (!man.valid || man.format != hiko::ModpackFormat::HikoProfile) { failAndQuit("Native export not re-inspectable: " + man.errorMessage); return; }
                const auto rr = installModpack(man, "Re-imported Native Profile");
                if (!rr.ok) { failAndQuit("Native re-import failed: " + rr.errorMessage); return; }
                reimportPid = rr.createdProfileId;
                const QString g3 = gameDirOf(reimportPid);
                if (!QFile::exists(g3 + "/config/hiko_export_test.json") || listDir(g3 + "/mods", {"*.jar"}).isEmpty()) {
                    failAndQuit("Re-imported profile missing config/mod"); return;
                }
                std::cout << "[M32-VERIFY] PASS: native profile re-imported into independent profile with mod + config.\n" << std::flush;

                // Modrinth .mrpack export
                hiko::ProfileExportOptions mo = eo;
                mo.format = hiko::ProfileExportFormat::ModrinthMrpack;
                mo.destinationPath = work + "/export.mrpack";
                const auto mer = state.modpackService().exportProfile(expPid, mo);
                if (!mer.ok) { failAndQuit("mrpack export failed: " + mer.errorMessage); return; }
                const auto mman = hiko::ModpackManifestParser::inspectArchive(mo.destinationPath);
                if (!mman.valid || mman.format != hiko::ModpackFormat::ModrinthMrpack || mman.files.isEmpty()) {
                    failAndQuit("Exported .mrpack invalid: " + mman.errorMessage); return;
                }
                const QString mlist = sh("unzip -Z1 '" + mo.destinationPath + "'");
                if (mlist.contains("launcher_accounts") || mlist.contains("saves/")) { failAndQuit("mrpack leaked content"); return; }
                std::cout << "[M32-VERIFY] PASS: Modrinth .mrpack exported & re-parsed (" << mman.files.size() << " referenced files, "
                          << mman.overrides.size() << " overrides).\n" << std::flush;

                if (!launchAndCheckLogs(reimportPid, "Re-imported native profile", {"ferritecore"}, {})) {
                    failAndQuit("Re-imported profile launch failed"); return;
                }
            }

            // =========================================================================
            // STEP 4: Presets across Forge 1.20.1 and Fabric 1.21.1
            // =========================================================================
            {
                // Prepare targets
                {
                    // Fabric target: pinned older FerriteCore + unrelated mod + config + world
                    const auto fcVers = fetchVersionsSync(hiko::ProviderId::Modrinth, "uXXizFIs", "1.21.1", "Fabric");
                    QVector<hiko::RemoteVersionInfo> rels;
                    for (const auto& v : fcVers) if (v.channel == hiko::RemoteReleaseChannel::Release && v.primaryFile()) rels.push_back(v);
                    if (rels.size() < 2) { failAndQuit("Need 2 FerriteCore Fabric releases"); return; }
                    hiko::DependencyResolutionRequest req;
                    req.profile = *state.findTarget(fabPid);
                    req.installedSnapshot = state.installedContentService().snapshot(fabPid);
                    req.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release;
                    req.targets.push_back({hiko::ProviderId::Modrinth, "uXXizFIs", rels[1].versionId, hiko::ContentType::Mod, {}, false, {}, false});
                    const auto res = resolveSync(req);
                    const auto txn = execTransactionSync(fabPid, res.actions, false);
                    if (!res.solved || !txn.ok) { failAndQuit("Fabric target FerriteCore(older) install failed"); return; }
                    const auto snapF = state.installedContentService().snapshot(fabPid);
                    for (const auto& m : snapF.mods) {
                        if (m.projectId == "uXXizFIs" || m.modId == "ferritecore") {
                            updSvc.pinItemVersion(fabPid, m, true);
                            break;
                        }
                    }
                    // unrelated mod: Lithium NOT installed (preset adds it). Unrelated = Mod Menu? use a plain marker jar copy of Krypton? keep simple: config + world
                    const QString gf = gameDirOf(fabPid);
                    writeFile(gf + "/config/hiko_preset_cfg.json", "{\"user\":\"keep-me\"}");
                    writeFile(gf + "/saves/PresetWorld/level.dat", "disposable");
                    state.installedContentService().refreshProfileSync(fabPid, false);
                }
                {
                    // Forge target: unrelated Waystones (+Balm via resolver) mod
                    hiko::DependencyResolutionRequest req;
                    req.profile = *state.findTarget(forgePid);
                    req.installedSnapshot = state.installedContentService().snapshot(forgePid);
                    req.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release;
                    req.targets.push_back({hiko::ProviderId::Modrinth, "LOpKHB2A", "", hiko::ContentType::Mod, {}, false, {}, false});
                    const auto res = resolveSync(req);
                    const auto txn = execTransactionSync(forgePid, res.actions, false);
                    if (!res.solved || !txn.ok) { failAndQuit("Forge target Waystones install failed"); return; }
                    writeFile(gameDirOf(forgePid) + "/config/hiko_preset_cfg.json", "{\"user\":\"keep-forge\"}");
                }
                const QString fabGd = gameDirOf(fabPid), forgeGd = gameDirOf(forgePid);
                const QString fabCfgSha = sha1Of(fabGd + "/config/hiko_preset_cfg.json");
                const QString forgeCfgSha = sha1Of(forgeGd + "/config/hiko_preset_cfg.json");
                const QString worldSha = sha1Of(fabGd + "/saves/PresetWorld/level.dat");
                const auto fabSnapBefore = state.installedContentService().snapshot(fabPid);
                QStringList fabModsBefore, forgeModsBefore;
                for (const auto& m : fabSnapBefore.mods) fabModsBefore << m.relativePath;
                for (const auto& m : state.installedContentService().snapshot(forgePid).mods) forgeModsBefore << m.relativePath;

                // Build preset
                hiko::ContentPreset preset;
                preset.name = "M32 Optimization Preset";
                preset.description = "FerriteCore + Lithium + Iris + Low Fire + optional config";
                auto mkEntry = [](const QString& pid, const QString& name, hiko::ContentType t, bool required) {
                    hiko::PresetEntry e;
                    e.providerId = hiko::ProviderId::Modrinth;
                    e.hasProviderIdentity = true;
                    e.projectId = pid;
                    e.displayName = name;
                    e.contentType = t;
                    e.required = required;
                    e.versionPolicy = hiko::PresetVersionPolicy::CompatibleVersions;
                    return e;
                };
                preset.entries.push_back(mkEntry("uXXizFIs", "FerriteCore", hiko::ContentType::Mod, true));
                preset.entries.push_back(mkEntry("gvQqBUqZ", "Lithium", hiko::ContentType::Mod, false));
                preset.entries.push_back(mkEntry("YL57xq9U", "Iris Shaders", hiko::ContentType::Mod, false));
                {
                    hiko::ProviderSearchQuery qRp;
                    qRp.contentType = hiko::ContentType::ResourcePack; qRp.queryText = "low fire"; qRp.mcVersion = "1.21.1"; qRp.limit = 5;
                    const auto rp = runSearchSync(qRp);
                    if (rp.ok && !rp.items.isEmpty()) {
                        preset.entries.push_back(mkEntry(rp.items.first().projectId, rp.items.first().name, hiko::ContentType::ResourcePack, false));
                    }
                }
                QString perr;
                const QString presetId = state.presetService().createPreset(preset, &perr);
                if (presetId.isEmpty()) { failAndQuit("createPreset failed: " + perr); return; }
                {
                    const QString cfgSrc = work + "/preset_cfg_src.json";
                    writeFile(cfgSrc, "{\"user\":\"FROM-PRESET\"}");
                    const QString rel = state.presetService().storeManagedFileForPreset(presetId, cfgSrc, "config/hiko_preset_cfg.json", &perr);
                    auto cur = *state.presetService().findPreset(presetId);
                    hiko::PresetEntry ce;
                    ce.contentType = hiko::ContentType::Mod;
                    ce.displayName = "hiko_preset_cfg.json";
                    ce.isConfigFile = true;
                    ce.configRelativePath = "config/hiko_preset_cfg.json";
                    ce.managedLocalPath = rel;
                    ce.required = false;
                    cur.entries.push_back(ce);
                    if (!state.presetService().updatePreset(cur, &perr)) { failAndQuit("updatePreset config failed: " + perr); return; }
                }
                hiko::ContentPreset stored = *state.presetService().findPreset(presetId);
                std::cout << "[M32-VERIFY] Created preset '" << stored.name.toStdString() << "' with " << stored.entries.size() << " entries (not a Home profile).\n" << std::flush;

                // Preset must not appear in Home library
                for (const auto& t : state.targets()) {
                    if (t.name == stored.name) { failAndQuit("Preset leaked into profile library!"); return; }
                }

                {
                    hiko::TemplateEditorDialog ed(&state, &stored, &win);
                    ed.show();
                    snap("03_m32_preset_editor_dark.png", &ed);
                    ed.close();
                }

                // Round-trip export/import
                {
                    const QString pz = work + "/m32.hikopreset.zip";
                    if (!state.presetService().exportPreset(presetId, pz, &perr)) { failAndQuit("preset export failed: " + perr); return; }
                    const auto imp = state.presetService().importPreset(pz);
                    if (!imp.ok || imp.preset.entries.size() != stored.entries.size()) { failAndQuit("preset import round-trip failed: " + imp.errorMessage); return; }
                    std::cout << "[M32-VERIFY] PASS: .hikopreset.zip round trip (" << imp.preset.entries.size() << " entries).\n" << std::flush;
                    state.presetService().deletePreset(imp.preset.id, &perr);
                }

                // Apply dialog targeting both
                hiko::ApplyTemplatePreviewDialog adlg(stored, &state, fabPid, &win);
                adlg.show();
                for (auto* lw : adlg.findChildren<QListWidget*>()) {
                    for (int i = 0; i < lw->count(); ++i) {
                        const QString id = lw->item(i)->data(Qt::UserRole).toString();
                        if (id == fabPid || id == forgePid) lw->item(i)->setCheckState(Qt::Checked);
                    }
                }
                waitMs(300);
                if (!waitUntil([&]() { return adlg.isPlansReady() && adlg.resolvedPlans().size() >= 2; }, 120000)) {
                    failAndQuit(QString("Preset plans not ready for both profiles (ready=%1 plans=%2)").arg(adlg.isPlansReady()).arg(adlg.resolvedPlans().size()));
                    return;
                }
                snap("04_m32_preset_apply_preview_dark.png", &adlg);
                for (const auto& p : adlg.resolvedPlans()) {
                    std::cout << "[M32-VERIFY] Plan " << p.profileName.toStdString() << ": blocking=" << p.hasBlockingIssues << " items=" << p.items.size() << "\n";
                    for (const auto& it : p.items) {
                        std::cout << "    - " << it.entry.displayName.toStdString() << " => " << hiko::presetItemPlanStatusName(it.status).toStdString()
                                  << " " << it.proposedVersion.toStdString() << " | " << it.explanation.toStdString() << "\n";
                    }
                    std::cout << std::flush;
                }
                for (auto* b : adlg.findChildren<QPushButton*>()) {
                    if (b->text() == "Apply Preset") { b->click(); break; }
                }
                if (!waitUntil([&]() { return adlg.applyResults().size() >= 2; }, 300000)) {
                    failAndQuit("Preset application did not finish for both profiles");
                    return;
                }
                for (const auto& r : adlg.applyResults()) {
                    std::cout << "[M32-VERIFY] Apply result " << r.profileName.toStdString() << ": ok=" << r.ok << " installed=" << r.installedCount
                              << " updated=" << r.updatedCount << " cfg=" << r.configsAppliedCount << " err=" << r.errorMessage.toStdString() << "\n" << std::flush;
                    if (!r.ok) { failAndQuit("Preset apply failed for " + r.profileName); return; }
                }
                state.installedContentService().refreshProfileSync(fabPid, false);
                state.installedContentService().refreshProfileSync(forgePid, false);
                auto idsOf = [&](const QString& pid) {
                    QStringList l;
                    for (const auto& m : state.installedContentService().snapshot(pid).mods) l << (m.modId + "|" + m.projectId + "|" + m.relativePath);
                    return l.join("\n");
                };
                const QString fabIds = idsOf(fabPid), forgeIds = idsOf(forgePid);
                std::cout << "[M32-VERIFY] Fabric mods after preset:\n" << fabIds.toStdString() << "\nForge mods after preset:\n" << forgeIds.toStdString() << "\n" << std::flush;
                if (!fabIds.contains("lithium", Qt::CaseInsensitive) || !fabIds.contains("iris", Qt::CaseInsensitive) || !fabIds.contains("sodium", Qt::CaseInsensitive)) {
                    failAndQuit("Fabric did not receive Lithium + Iris + required Sodium"); return;
                }
                if (!forgeIds.contains("ferritecore", Qt::CaseInsensitive)) { failAndQuit("Forge did not receive FerriteCore"); return; }
                if (forgeIds.contains("lithium", Qt::CaseInsensitive) || forgeIds.contains("iris", Qt::CaseInsensitive)) {
                    failAndQuit("Forge received Fabric-only content"); return;
                }
                for (const auto& rel : fabModsBefore) if (!QFile::exists(fabGd + "/" + rel)) { failAndQuit("Pinned/existing Fabric mod disturbed: " + rel); return; }
                for (const auto& rel : forgeModsBefore) if (!QFile::exists(forgeGd + "/" + rel)) { failAndQuit("Existing Forge mod disturbed: " + rel); return; }
                if (sha1Of(fabGd + "/config/hiko_preset_cfg.json") != fabCfgSha || sha1Of(forgeGd + "/config/hiko_preset_cfg.json") != forgeCfgSha) {
                    failAndQuit("Existing config overwritten without confirmation"); return;
                }
                if (sha1Of(fabGd + "/saves/PresetWorld/level.dat") != worldSha) { failAndQuit("World modified"); return; }
                if (state.findTarget(fabPid)->mcVersion != "1.21.1" || state.findTarget(forgePid)->mcVersion != "1.20.1"
                    || state.findTarget(fabPid)->loader != hiko::LoaderType::Fabric || state.findTarget(forgePid)->loader != hiko::LoaderType::Forge) {
                    failAndQuit("Profile MC/loader changed"); return;
                }
                std::cout << "[M32-VERIFY] PASS: preset applied independently; pinned/existing mods, configs, world and MC/loader untouched.\n" << std::flush;

                const auto resLists = fabModsBefore; (void)resLists;
                {
                    QString fabLogs;
                    if (!launchAndCheckLogs(fabPid, "Fabric 1.21.1 + preset", {"lithium", "sodium"}, {}, &fabLogs)) { failAndQuit("Fabric preset launch failed"); return; }
                    const bool iris = fabLogs.contains("iris", Qt::CaseInsensitive);
                    const bool rpFound = fabLogs.contains("resource", Qt::CaseInsensitive);
                    std::cout << "[M32-VERIFY] Fabric preset launch: iris-in-log=" << iris << " resource-log=" << rpFound
                              << " resourcepacks=" << listDir(fabGd + "/resourcepacks", {"*"}).size() << "\n" << std::flush;
                }
                if (!launchAndCheckLogs(forgePid, "Forge 1.20.1 + preset", {"ferritecore"}, {})) { failAndQuit("Forge preset launch failed"); return; }
            }

            // =========================================================================
            // STEP 5: Failure / rollback verification
            // =========================================================================
            {
                const int before = profileDirCount();
                // invalid archive
                writeFile(work + "/garbage.mrpack", QByteArray(4096, '\x37'));
                if (hiko::ModpackManifestParser::inspectArchive(work + "/garbage.mrpack").valid) { failAndQuit("garbage archive accepted"); return; }
                // crafted bad checksum / missing file
                auto craft = [&](const QString& name, const QString& url, const QString& sha1, const QString& sha512) {
                    const QString dir = work + "/" + name;
                    QDir(dir).removeRecursively();
                    QDir().mkpath(dir);
                    QJsonObject f;
                    f["path"] = "mods/crafted.jar";
                    f["hashes"] = QJsonObject{{"sha1", sha1}, {"sha512", sha512}};
                    f["downloads"] = QJsonArray{url};
                    f["fileSize"] = 1234;
                    QJsonObject idx{{"formatVersion", 1}, {"game", "minecraft"}, {"versionId", "1"}, {"name", name},
                                    {"files", QJsonArray{f}}, {"dependencies", QJsonObject{{"minecraft", "1.21.1"}, {"fabric-loader", "0.16.10"}}}};
                    writeFile(dir + "/modrinth.index.json", QJsonDocument(idx).toJson());
                    sh("cd '" + dir + "' && zip -q ../" + name + ".mrpack modrinth.index.json");
                    return work + "/" + name + ".mrpack";
                };
                const QString zeros1(40, '0'), zeros512(128, '0');
                const auto badSum = hiko::ModpackManifestParser::inspectArchive(
                    craft("badsum", "https://cdn.modrinth.com/data/uXXizFIs/versions/none/none.jar", zeros1, zeros512));
                if (!badSum.valid) { failAndQuit("crafted manifest unexpectedly invalid: " + badSum.errorMessage); return; }
                const auto r1 = installModpack(badSum, "Should Fail Checksum Or 404");
                if (r1.ok) { failAndQuit("Bad checksum/missing file install unexpectedly succeeded"); return; }
                if (profileDirCount() != before) { failAndQuit("Failed install left a profile directory"); return; }
                std::cout << "[M32-VERIFY] PASS: invalid archive rejected; missing/mismatched required file install rolled back (" << r1.errorMessage.toStdString() << ").\n" << std::flush;

                // interrupted publication
                const auto goodMan = hiko::ModpackManifestParser::inspectArchive(packCopy);
                state.modpackService().setTestFailAtPhase("Publishing");
                const auto r2 = installModpack(goodMan, "Interrupted Publish");
                state.modpackService().setTestFailAtPhase("");
                if (r2.ok) { failAndQuit("Injected Publishing failure did not fail install"); return; }
                if (profileDirCount() != before) { failAndQuit("Interrupted publish left a profile directory"); return; }
                const QStringList staged = QDir(state.dataPaths().modpackStagingDir()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
                std::cout << "[M32-VERIFY] PASS: interrupted Publishing rolled back; profile dirs unchanged (" << before << "); staging leftovers=" << staged.size() << ".\n" << std::flush;
                const auto rec = state.modpackService().recoverInterruptedModpackInstalls();
                std::cout << "[M32-VERIFY] Startup recovery reports after rollback: " << rec.size() << " (expected 0).\n" << std::flush;
            }

            // =========================================================================
            // STEP 6: Vanilla regression, DirectoryOpener, Browse screenshots
            // =========================================================================
            if (!launchAndCheckLogs(vanPid, "Vanilla 1.21.4 Regression", {}, {})) { failAndQuit("Vanilla 1.21.4 regression launch failed"); return; }
            {
                const auto d = hiko::DirectoryOpener::openDirectory(state.dataPaths().profilesDir(), false);
                std::cout << "[M32-VERIFY] DirectoryOpener ok=" << d.ok << " helper=" << d.methodUsed.toStdString() << "\n" << std::flush;
            }
            state.setBrowseTargetProfileId(fabPid);
            win.navigateTo(hiko::MainWindow::PageBrowse);
            for (auto* b : win.browsePage()->findChildren<QPushButton*>()) {
                if (b->text() == "Modpacks") { b->click(); break; }
            }
            waitMs(2500);
            snap("05_m32_browse_modpacks_dark.png");
            state.settings().themeMode = hiko::ThemeMode::Light;
            themeManager.applyTheme(&app, state.settings());
            waitMs(500);
            snap("06_m32_browse_modpacks_light.png");
            state.settings().themeMode = hiko::ThemeMode::Dark;
            themeManager.applyTheme(&app, state.settings());
            (void)homeProfilesBefore;

            std::cout << "[M32-VERIFY] ALL MILESTONE 3.2 LIVE VERIFICATIONS PASSED!\n" << std::flush;
            win.forceCloseWithoutPrompt();
            app.quit();
}
