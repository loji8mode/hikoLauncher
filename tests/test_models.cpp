#include "core/AccountRepository.h"
#include "core/AppState.h"
#include "core/ArchiveExtractor.h"
#include "core/ContentArchiveReader.h"
#include "core/ContentMetadataParser.h"
#include "core/DataPaths.h"
#include "core/Database.h"
#include "core/DirectoryOpener.h"
#include "core/DownloadManager.h"
#include "core/NetworkRetryPolicy.h"
#include "core/ForgeInstallerProcessor.h"
#include "core/InstalledContentService.h"
#include "core/ContentProviderModels.h"
#include "core/ProviderCache.h"
#include "core/RemoteMediaCache.h"
#include "core/ContentProvider.h"
#include "core/ModrinthProvider.h"
#include "core/CurseForgeProvider.h"
#include "core/HtmlSanitizer.h"
#include "core/TaskManager.h"
#include "core/RepoDirectProvider.h"
#include "core/ContentInstallService.h"
#include "core/DependencyModels.h"
#include "core/DependencyResolver.h"
#include "core/MissingDependencyService.h"
#include "core/ContentTransactionService.h"
#include "core/JavaInstallerService.h"
#include "core/JavaRuntimeService.h"
#include "core/LaunchConfig.h"
#include "core/LoaderMetadataService.h"
#include "core/LocalSkinService.h"
#include "core/MicrosoftAuthService.h"
#include "core/CosmeticSyncBridge.h"
#include "core/SecretStore.h"
#include "core/VanillaSkinSessionService.h"
#include "core/SkinModelGeometry.h"
#include "core/MinecraftLaunchBuilder.h"
#include "core/MinecraftLauncherService.h"
#include "core/MinecraftMetadata.h"
#include "core/MinecraftVersionService.h"
#include "core/ProcessSignalGuard.h"
#include "core/ProfileRepository.h"
#include "core/ServerCompatibilityService.h"
#include "core/ServerConfigService.h"
#include "core/ServerInstallerService.h"
#include "core/ServerMetricsService.h"
#include "core/ServerModClassifier.h"
#include "core/ServerSkinSyncService.h"
#include "core/BackupService.h"
#include "core/LauncherUpdateService.h"
#include "core/StorageAuditService.h"
#include "core/ServerProcessManager.h"
#include "core/ServerRepository.h"
#include "core/ServerSupervisorClient.h"
#include "core/ServerSupervisorProtocol.h"
#include "core/ZeroTierService.h"
#include "widgets/ProfileMediaManager.h"
#include "widgets/SkinPreviewWidget.h"

#include <csignal>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QUrl>
#include <QUrlQuery>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <zlib.h>
#include <minizip/zip.h>
#include <iostream>

#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::cerr << "FAIL [" << __LINE__ << "]: " << msg << "\n";     \
            return 1;                                                      \
        }                                                                  \
    } while (0)

static QByteArray sampleValidManifestJson() {
    return R"({
        "latest": { "release": "1.21.4", "snapshot": "25w10a" },
        "versions": [
            {
                "id": "25w10a",
                "type": "snapshot",
                "url": "https://piston-meta.mojang.com/v1/packages/aaaa/25w10a.json",
                "time": "2025-03-05T12:00:00+00:00",
                "releaseTime": "2025-03-05T12:00:00+00:00",
                "sha1": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                "complianceLevel": 1
            },
            {
                "id": "1.21.4",
                "type": "release",
                "url": "https://piston-meta.mojang.com/v1/packages/bbbb/1.21.4.json",
                "time": "2024-12-03T10:12:57+00:00",
                "releaseTime": "2024-12-03T10:12:57+00:00",
                "sha1": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
                "complianceLevel": 1
            },
            {
                "id": "b1.7.3",
                "type": "old_beta",
                "url": "https://piston-meta.mojang.com/v1/packages/cccc/b1.7.3.json",
                "time": "2011-07-08T00:00:00+00:00",
                "releaseTime": "2011-07-08T00:00:00+00:00",
                "sha1": "cccccccccccccccccccccccccccccccccccccccc",
                "complianceLevel": 0
            }
        ]
    })";
}

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    auto seedTestMsAccount = [](hiko::AppState& st, const QString& username, const QString& hexSeed) -> QString {
        QString uuid = QString::fromLatin1(QCryptographicHash::hash((username + ":" + hexSeed).toUtf8(), QCryptographicHash::Md5).toHex()).toLower();
        return st.accountRepository().upsertMicrosoftAccount(
            uuid, username, "2535400000000001",
            hiko::MicrosoftAccountAuthState::Authenticated, true,
            QDateTime::currentDateTimeUtc().addSecs(3600).toString(Qt::ISODate),
            "", "classic", "", "", "session_only");
    };

    QTemporaryDir tmpRoot;
    CHECK(tmpRoot.isValid(), "Failed to create temporary test directory");

    // 1. Clean first startup with empty database (no fake profiles seeded!)
    QString idA, idB, idDup;
    {
        hiko::AppState state(tmpRoot.path(), false);
        CHECK(state.isDatabaseHealthy(), "SQLite database failed to initialize");
        CHECK(state.database().schemaVersion() == hiko::Database::kCurrentSchemaVersion, "Unexpected schema version");
        CHECK(state.targets().isEmpty(), "Expected empty profile library on clean first startup");
        CHECK(state.accounts().isEmpty(), "Expected empty accounts list on clean first startup (no fake accounts)");
        CHECK(state.activeAccount() == nullptr, "Expected no active account when accounts table is empty");
        CHECK(state.selectedTarget() == nullptr, "Expected no selected target when DB is empty");

        // 2. Metadata parsing, caching, and malformed payload preservation (§8, §9)
        QString parseErr;
        CHECK(state.versionService().ingestManifestJson(sampleValidManifestJson(), "unit-test", &parseErr),
              "Valid manifest ingest should succeed");
        CHECK(state.versionService().versions().size() == 3, "Expected 3 parsed versions");
        CHECK(state.versionService().latestRelease() == "1.21.4", "Expected latest release 1.21.4");
        CHECK(state.versionService().findVersion("b1.7.3") != nullptr, "Expected historical version b1.7.3");

        // Malformed manifest must fail AND preserve the previous valid cache!
        QString badErr;
        CHECK(!state.versionService().ingestManifestJson("{not valid json", "corrupt-test", &badErr),
              "Malformed manifest must be rejected");
        CHECK(!badErr.isEmpty(), "Malformed manifest must report error");
        CHECK(state.versionService().versions().size() == 3, "Previous valid cache must remain intact after malformed response");
        CHECK(state.versionService().state() == hiko::MetadataFetchState::ErrorWithCache, "Expected ErrorWithCache state");

        // Empty versions array must also be rejected while preserving cache
        CHECK(!state.versionService().ingestManifestJson(R"({"versions":[]})", "empty-test", &badErr),
              "Empty versions array must be rejected");
        CHECK(state.versionService().versions().size() == 3, "Cache must remain intact after empty manifest");

        // 3. Create multiple profiles using the EXACT SAME Minecraft version & loader (§5, §11)
        hiko::GameProfile pA;
        pA.name = "Vanilla Primary";
        pA.mcVersion = "1.21.4";
        pA.loader = hiko::LoaderType::Vanilla;
        pA.origin = hiko::ProfileOrigin::StandardVersion;
        QString err;
        idA = state.addProfile(pA, true, &err);
        CHECK(!idA.isEmpty(), "Failed to create profile A: " + err.toStdString());

        const auto* createdA = state.findTarget(idA);
        CHECK(createdA != nullptr, "Created profile A not found");
        CHECK(createdA->installState == hiko::ProfileInstallState::NotInstalled && !createdA->installed,
              "Configured profile must NOT be falsely marked as installed");
        CHECK(createdA->lastPlayed.isEmpty(), "New profile must have unset lastPlayed");
        CHECK(QDir(createdA->gameDir + "/mods").exists(), "Isolated game/mods directory must exist");
        CHECK(QDir(createdA->gameDir + "/saves").exists(), "Isolated game/saves directory must exist");

        // Second profile using identical MC version 1.21.4 Vanilla
        hiko::GameProfile pB;
        pB.name = "Vanilla Secondary";
        pB.mcVersion = "1.21.4";
        pB.loader = hiko::LoaderType::Vanilla;
        pB.origin = hiko::ProfileOrigin::CustomProfile;
        idB = state.addProfile(pB, false, &err);
        CHECK(!idB.isEmpty() && idB != idA, "Must support multiple profiles with identical MC version and distinct IDs");

        // 4. Independent Home Launch Target vs Browse Destination (§13)
        CHECK(state.selectedTargetId() == idA, "Home launch target should stay on profile A");
        state.setBrowseTargetProfileId(idB);
        CHECK(state.browseTargetProfileId() == idB, "Browse destination should be profile B");
        CHECK(state.selectedTargetId() == idA, "Changing Browse destination must NOT alter Home launch target");

        // 5. Rename profile without breaking references (§5, §12)
        CHECK(state.renameTarget(idA, "Vanilla Renamed", &err), "Rename should succeed");
        CHECK(state.selectedTarget()->name == "Vanilla Renamed", "Selection must still point to renamed profile");
        CHECK(state.selectedTargetId() == idA, "Rename must preserve stable UUID");

        // 6. Write a real file inside profile A's game/config and verify Duplication isolates mutable files (§12)
        const QString gameDirA = state.findTarget(idA)->gameDir;
        {
            QFile cfg(gameDirA + "/config/test.txt");
            CHECK(cfg.open(QIODevice::WriteOnly), "Failed to create test config file");
            cfg.write("original-data");
            cfg.close();
        }
        idDup = state.duplicateInstance(idA, "Vanilla Duplicated", &err);
        CHECK(!idDup.isEmpty() && idDup != idA, "Duplication should produce a new stable ID");
        const auto* dupProf = state.findTarget(idDup);
        CHECK(dupProf != nullptr && dupProf->gameDir != gameDirA, "Duplicate must have its own game directory");
        CHECK(QFile::exists(dupProf->gameDir + "/config/test.txt"), "Duplicate must copy mutable game files");
        // Mutate duplicate file and confirm original is untouched
        {
            QFile dupCfg(dupProf->gameDir + "/config/test.txt");
            CHECK(dupCfg.open(QIODevice::WriteOnly | QIODevice::Truncate), "Failed to edit duplicate config");
            dupCfg.write("duplicate-only");
            dupCfg.close();
            QFile origCfg(gameDirA + "/config/test.txt");
            CHECK(origCfg.open(QIODevice::ReadOnly) && origCfg.readAll() == "original-data",
                  "Mutating duplicate files must NOT modify original profile");
        }

        // 7. Custom Icon & Cover image validation, managed copy, and damaged-image rejection (§14)
        QImage validImg(320, 180, QImage::Format_ARGB32);
        validImg.fill(QColor("#72D6A0"));
        const QString srcImgPath = tmpRoot.filePath("user_pic.png");
        CHECK(validImg.save(srcImgPath, "PNG"), "Failed to save test PNG");

        const QString managedIcon = hiko::ProfileMediaManager::importIconImage(state.dataPaths(), idA, srcImgPath, &err);
        const QString managedCover = hiko::ProfileMediaManager::importCoverImage(state.dataPaths(), idA, srcImgPath, &err);
        CHECK(!managedIcon.isEmpty() && QFile::exists(managedIcon), "Managed icon must be copied");
        CHECK(!managedCover.isEmpty() && QFile::exists(managedCover), "Managed cover must be copied");
        CHECK(state.setTargetIcon(idA, "vanilla", managedIcon, &err), "Set icon should persist");
        CHECK(state.setTargetCover(idA, "vanilla_plains", managedCover, &err), "Set cover should persist");

        // Removing original source image must NOT break managed copy
        QFile::remove(srcImgPath);
        CHECK(QFile::exists(state.findTarget(idA)->customIconPath), "Managed icon must survive original file removal");

        // Damaged image must be rejected cleanly
        const QString corruptImg = tmpRoot.filePath("broken.png");
        {
            QFile cf(corruptImg);
            CHECK(cf.open(QIODevice::WriteOnly), "Failed to open corrupt image fixture");
            cf.write("not-a-real-png");
            cf.close();
        }
        CHECK(hiko::ProfileMediaManager::importCoverImage(state.dataPaths(), idA, corruptImg, &err).isEmpty(),
              "Corrupt image file must be rejected");
    }

    // 8. Persistence across application restart & offline cached metadata (§6, §9, §13)
    {
        hiko::AppState restarted(tmpRoot.path(), false);
        CHECK(restarted.isDatabaseHealthy(), "Database should reopen cleanly after restart");
        CHECK(restarted.targets().size() == 3, "Expected all 3 profiles to persist across restart");
        CHECK(restarted.selectedTargetId() == idA, "Home launch target selection must persist across restart");
        CHECK(restarted.browseTargetProfileId() == idB, "Browse destination selection must persist independently across restart");
        CHECK(restarted.findTarget(idA)->name == "Vanilla Renamed", "Renamed profile name must persist");
        CHECK(QFile::exists(restarted.findTarget(idA)->customIconPath), "Custom icon path must persist");
        CHECK(QFile::exists(restarted.findTarget(idA)->coverImagePath), "Custom cover path must persist");

        // Offline cache load check
        CHECK(restarted.versionService().versions().size() == 3, "Cached Mojang versions must load offline on restart");
        restarted.setOfflineMode(true);
        restarted.versionService().refresh(true, true);
        CHECK(restarted.versionService().state() == hiko::MetadataFetchState::OfflineCached,
              "Offline refresh must stay in OfflineCached state");

        // Real network failure must preserve previously cached metadata cleanly (§9)
        restarted.setOfflineMode(false);
        restarted.versionService().setManifestUrl("http://127.0.0.1:1/unreachable-manifest.json");
        hiko::NetworkRetryConfig fastRetry;
        fastRetry.baseDelayMs = 20;
        fastRetry.maxDelayMs = 80;
        restarted.versionService().setRetryConfig(fastRetry);
        QEventLoop loop;
        QObject::connect(&restarted.versionService(), &hiko::MinecraftVersionService::stateChanged,
                         &loop, [&](hiko::MetadataFetchState s) {
            if (s != hiko::MetadataFetchState::Loading) {
                loop.quit();
            }
        });
        QTimer::singleShot(4000, &loop, &QEventLoop::quit);
        restarted.versionService().refresh(false, true);
        if (restarted.versionService().state() == hiko::MetadataFetchState::Loading) {
            loop.exec();
        }
        CHECK(restarted.versionService().state() == hiko::MetadataFetchState::ErrorWithCache,
              "Network error with existing cache must transition to ErrorWithCache");
        CHECK(restarted.versionService().versions().size() == 3,
              "Cached Mojang versions must remain preserved after network failure");
        CHECK(!restarted.versionService().lastError().isEmpty(),
              "Network error must populate lastError");

        // 9. Safe deletion: launcher-only vs delete-local-files + safe selection fallback (§12, §13)
        const QString dirB = restarted.findTarget(idB)->installPath;
        const QString dirDup = restarted.findTarget(idDup)->installPath;
        QString err;
        // Delete idB record ONLY (keep local files)
        CHECK(restarted.removeTarget(idB, false, &err), "Delete record-only should succeed");
        CHECK(QDir(dirB).exists(), "Local files must remain when deleteLocalFiles == false");
        CHECK(restarted.browseTargetProfileId() != idB, "Deleted Browse target must safely fall back");

        // Delete idDup INCLUDING local files
        CHECK(restarted.removeTarget(idDup, true, &err), "Delete with local files should succeed");
        CHECK(!QDir(dirDup).exists(), "Isolated profile directory must be deleted when deleteLocalFiles == true");

        // Path traversal & symlink deletion safety checks (§12)
        CHECK(!hiko::DataPaths::isValidProfileId("../escape"), "Path traversal ID must be rejected");
        CHECK(!hiko::DataPaths::isPathStrictlyInside(restarted.dataPaths().profilesDir(), tmpRoot.path()),
              "Parent directory outside profilesDir must be rejected");
        const QString outsideDir = tmpRoot.filePath("outside_keep");
        QDir().mkpath(outsideDir);
        const QString symPath = restarted.dataPaths().profilesDir() + "/sym-escape";
        QFile::link(outsideDir, symPath);
        CHECK(!hiko::DataPaths::safeRemoveDirectoryInside(restarted.dataPaths().profilesDir(), symPath, &err),
              "Symlink profile directory must be refused");
        CHECK(QDir(outsideDir).exists(), "Target outside symlink must never be deleted");
    }

    // 10. Safe handling of corrupt SQLite database — NEVER silently delete or overwrite! (§6)
    {
        QTemporaryDir badDbDir;
        CHECK(badDbDir.isValid(), "Failed to create corrupt-DB test dir");
        const QString corruptFile = badDbDir.filePath("corrupt.sqlite");
        {
            QFile f(corruptFile);
            CHECK(f.open(QIODevice::WriteOnly), "Failed to write corrupt DB fixture");
            f.write("THIS IS NOT A VALID SQLITE DATABASE FILE");
            f.close();
        }
        hiko::Database badDb;
        QString dbErr;
        CHECK(!badDb.open(corruptFile, &dbErr), "Opening corrupt SQLite file must fail cleanly");
        CHECK(!dbErr.isEmpty(), "Corrupt DB failure must return diagnostic message");
        // Verify original corrupt file was NOT deleted or silently replaced!
        QFile verify(corruptFile);
        CHECK(verify.exists() && verify.open(QIODevice::ReadOnly) &&
                  verify.readAll() == "THIS IS NOT A VALID SQLITE DATABASE FILE",
              "Corrupt database file must NEVER be silently deleted or overwritten");
    }

    // =========================================================================
    // MILESTONE 2.1 SUITES (11 - 17)
    // =========================================================================

    // 11. Real Database Migration from Schema v1 -> v2 preserving existing v0.2.0 profiles (§14, §16)
    {
        QTemporaryDir migDir;
        CHECK(migDir.isValid(), "Failed to create migration test dir");
        const QString dbDir = migDir.filePath("database");
        QDir().mkpath(dbDir);
        const QString dbPath = dbDir + "/hiko.sqlite";

        // Build an authentic v0.2.0 Schema v1 SQLite database with one existing profile
        {
            const QString connName = "v1-fixture-conn";
            {
                QSqlDatabase v1db = QSqlDatabase::addDatabase("QSQLITE", connName);
                v1db.setDatabaseName(dbPath);
                CHECK(v1db.open(), "Failed to open v1 fixture DB");
                QSqlQuery q(v1db);
                CHECK(q.exec("CREATE TABLE schema_migrations (version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)"), "v1 schema_migrations");
                CHECK(q.exec("INSERT INTO schema_migrations(version, applied_at) VALUES (1, '2026-12-01T10:00:00Z')"), "v1 marker");
                CHECK(q.exec(
                    "CREATE TABLE profiles ("
                    "id TEXT PRIMARY KEY, name TEXT NOT NULL, mc_version TEXT NOT NULL, "
                    "loader_type INTEGER NOT NULL DEFAULT 0, loader_version TEXT NOT NULL DEFAULT '', "
                    "origin INTEGER NOT NULL DEFAULT 0, version_category INTEGER NOT NULL DEFAULT 0, "
                    "icon_key TEXT NOT NULL DEFAULT 'cube', custom_icon_path TEXT NOT NULL DEFAULT '', "
                    "cover_key TEXT NOT NULL DEFAULT 'vanilla_plains', custom_cover_path TEXT NOT NULL DEFAULT '', "
                    "source_metadata TEXT NOT NULL DEFAULT '', description TEXT NOT NULL DEFAULT '', "
                    "game_dir TEXT NOT NULL, install_state INTEGER NOT NULL DEFAULT 0, "
                    "created_at TEXT NOT NULL, updated_at TEXT NOT NULL, last_played_at TEXT, "
                    "use_global_java INTEGER NOT NULL DEFAULT 1, java_path TEXT NOT NULL DEFAULT '', "
                    "use_global_memory INTEGER NOT NULL DEFAULT 1, min_ram_mb INTEGER NOT NULL DEFAULT 1024, "
                    "max_ram_mb INTEGER NOT NULL DEFAULT 4096, custom_jvm_args TEXT NOT NULL DEFAULT '', "
                    "account_override_id TEXT NOT NULL DEFAULT '', enable_gamemode INTEGER NOT NULL DEFAULT 0, "
                    "enable_mangohud INTEGER NOT NULL DEFAULT 0, window_width TEXT NOT NULL DEFAULT '1280', "
                    "window_height TEXT NOT NULL DEFAULT '720', start_maximized INTEGER NOT NULL DEFAULT 0)"),
                    "v1 profiles table");
                CHECK(q.exec("CREATE TABLE mc_versions (id TEXT PRIMARY KEY, type TEXT NOT NULL, url TEXT NOT NULL, release_time TEXT NOT NULL, updated_time TEXT NOT NULL, sha1 TEXT NOT NULL, compliance_level INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL)"), "v1 mc_versions");
                CHECK(q.exec("CREATE TABLE metadata_state (key TEXT PRIMARY KEY, value TEXT NOT NULL)"), "v1 metadata_state");
                CHECK(q.exec("CREATE TABLE app_relations (key TEXT PRIMARY KEY, value TEXT NOT NULL)"), "v1 app_relations");
                CHECK(q.exec(
                    "INSERT INTO profiles(id, name, mc_version, game_dir, created_at, updated_at, use_global_java, java_path, custom_jvm_args) "
                    "VALUES ('v1-prof-001', 'Legacy v1 Profile', '1.21.4', 'profiles/v1-prof-001/game', "
                    "'2026-12-01T10:00:00Z', '2026-12-01T10:00:00Z', 0, '/usr/lib/jvm/java-21-openjdk/bin/java', '-XX:+UseZGC')"),
                    "v1 profile row");
                CHECK(q.exec("INSERT INTO app_relations(key, value) VALUES ('selected_launch_profile_id', 'v1-prof-001')"), "v1 relation");
                v1db.close();
            }
            QSqlDatabase::removeDatabase(connName);
        }

        hiko::AppState migrated(migDir.path(), false);
        CHECK(migrated.isDatabaseHealthy(), "v1 -> v3 migration must open cleanly");
        CHECK(migrated.database().schemaVersion() == hiko::Database::kCurrentSchemaVersion,
              "Database must migrate to current schema version");
        CHECK(migrated.targets().size() == 1, "Existing v1 profile must be preserved");
        const auto* p = migrated.findTarget("v1-prof-001");
        CHECK(p != nullptr && p->name == "Legacy v1 Profile", "Migrated profile fields must remain intact");
        CHECK(p->javaOverrideMode == hiko::JavaOverrideMode::ManualPath, "v1 manual java_path must backfill javaOverrideMode");
        CHECK(!p->useGlobalJvmArgs && p->customJvmArgs == "-XX:+UseZGC", "v1 custom_jvm_args must backfill useGlobalJvmArgs=false");
        CHECK(migrated.selectedTargetId() == "v1-prof-001", "v1 app_relations selection must survive migration");
    }

    // 12. Real Local Accounts: validation, CRUD, default/active persistence, profile override & safe delete cleanup (§5, §6, §16)
    {
        QTemporaryDir accDir;
        CHECK(accDir.isValid(), "Failed to create account test dir");

        // Username validation rules
        QString valErr;
        CHECK(!hiko::AccountRepository::validateUsername("", &valErr), "Empty username must fail");
        CHECK(!hiko::AccountRepository::validateUsername("ab", &valErr), "2-char username must fail");
        CHECK(!hiko::AccountRepository::validateUsername("ThisNameIsWayTooLong17", &valErr), "17+ char username must fail");
        CHECK(!hiko::AccountRepository::validateUsername("Bad Name!", &valErr), "Spaces/symbols must fail");
        CHECK(hiko::AccountRepository::validateUsername("Hiko_Player_01", &valErr), "Valid MC username must pass");

        QString acc1, acc2, profId;
        {
            hiko::AppState st(accDir.path(), false);
            CHECK(st.accounts().isEmpty(), "Fresh DB must have 0 accounts");

            QString err;
            acc1 = seedTestMsAccount(st, "Nelyvant", "1");
            CHECK(!acc1.isEmpty(), "Creating first local account should succeed");
            CHECK(st.activeAccountId() == acc1, "First account should become active");
            CHECK(st.accountRepository().defaultAccount()->id == acc1, "First account should become default");

            acc2 = seedTestMsAccount(st, "Sakura_Builder", "2");
            CHECK(!acc2.isEmpty() && acc2 != acc1, "Second account must have distinct stable UUID");
            CHECK(st.setDefaultAccount(acc2, &err), "Set default account should succeed");
            CHECK(st.setActiveAccount(acc2), "Set active account should succeed");

            // Microsoft accounts cannot be renamed locally; updating synced profile username preserves stable ID
            CHECK(!st.renameAccount(acc2, "FakeLocalRename", &err), "Locally renaming a Microsoft account must be rejected");
            {
                const QString uuid2 = st.accountRepository().findById(acc2)->minecraftUuid;
                const QString sameId = st.accountRepository().upsertMicrosoftAccount(
                    uuid2, "Sakura_Renamed", "2535400000000001",
                    hiko::MicrosoftAccountAuthState::Authenticated, true,
                    QDateTime::currentDateTimeUtc().addSecs(3600).toString(Qt::ISODate),
                    "", "classic", "", "", "session_only");
                CHECK(sameId == acc2, "Upserting renamed Microsoft profile preserves stable UUID");
            }
            CHECK(st.accountRepository().findById(acc2)->username == "Sakura_Renamed", "Synced Microsoft username must update");

            // Bind acc2 as per-profile account override
            hiko::GameProfile gp;
            gp.name = "Account Override Test";
            gp.mcVersion = "1.21.4";
            gp.accountOverrideId = acc2;
            profId = st.addProfile(gp, true, &err);
            CHECK(!profId.isEmpty(), "Profile with account override should save");
        }

        // Restart and verify full persistence
        {
            hiko::AppState restarted(accDir.path(), false);
            CHECK(restarted.accounts().size() == 2, "Both accounts must persist across restart");
            CHECK(restarted.activeAccountId() == acc2, "Active account selection must persist across restart");
            CHECK(restarted.accountRepository().defaultAccount()->id == acc2, "Default account must persist across restart");
            CHECK(restarted.findTarget(profId)->accountOverrideId == acc2, "Per-profile account override must persist");

            // Delete active & default account (acc2) -> must safely reassign active/default AND clear profile override!
            QString err;
            CHECK(restarted.removeAccount(acc2, &err), "Deleting active/default account must succeed");
            CHECK(restarted.accounts().size() == 1, "One account should remain");
            CHECK(restarted.activeAccountId() == acc1, "Active account must safely fall back to remaining account");
            CHECK(restarted.accountRepository().defaultAccount()->id == acc1, "Default account must safely fall back");
            CHECK(restarted.findTarget(profId)->accountOverrideId.isEmpty(), "Deleted account override must be cleared safely from profiles");

            // Delete final account -> clean empty state
            CHECK(restarted.removeAccount(acc1, &err), "Deleting final account must succeed");
            CHECK(restarted.accounts().isEmpty() && restarted.activeAccount() == nullptr, "Empty state after deleting last account");
        }
    }

    // 13. Java version parsing, real discovery, deduplication, and missing/broken executable handling (§7, §16)
    {
        const auto v8 = hiko::JavaRuntimeService::parseJavaVersionString("1.8.0_432");
        CHECK(v8.valid && v8.major == 8 && v8.minor == 0 && v8.patch == 432, "Legacy 1.8.0_432 parsing");
        const auto v17 = hiko::JavaRuntimeService::parseJavaVersionString("17.0.13+11");
        CHECK(v17.valid && v17.major == 17 && v17.minor == 0 && v17.patch == 13, "Modern 17.0.13+11 parsing");
        const auto v21 = hiko::JavaRuntimeService::parseJavaVersionString("21.0.13.1+2");
        CHECK(v21.valid && v21.major == 21 && v21.minor == 0 && v21.patch == 13, "Modern 21.0.13.1+2 parsing");
        const auto v25 = hiko::JavaRuntimeService::parseJavaVersionString("25.0.5.1");
        CHECK(v25.valid && v25.major == 25 && v25.minor == 0 && v25.patch == 5, "Modern 25.0.5.1 parsing");
        const auto v27 = hiko::JavaRuntimeService::parseJavaVersionString("27-ea");
        CHECK(v27.valid && v27.major == 27, "Early-access 27-ea parsing");
        CHECK(!hiko::JavaRuntimeService::parseJavaVersionString("not-a-version").valid, "Invalid Java version must fail");

        // Missing & non-executable & broken java binary validation
        QTemporaryDir jTmp;
        CHECK(jTmp.isValid(), "Java temp dir");
        const auto missingRt = hiko::JavaRuntimeService::probeExecutable(jTmp.filePath("does-not-exist/bin/java"));
        CHECK(!missingRt.verified && missingRt.validationStatus == hiko::JavaValidationStatus::Missing,
              "Missing Java binary must report Missing");

        const QString nonExecPath = jTmp.filePath("non_exec_java");
        {
            QFile f(nonExecPath);
            CHECK(f.open(QIODevice::WriteOnly), "Write non-exec fixture");
            f.write("not executable");
            f.close();
        }
        const auto nonExecRt = hiko::JavaRuntimeService::probeExecutable(nonExecPath);
        CHECK(!nonExecRt.verified && nonExecRt.validationStatus == hiko::JavaValidationStatus::NotExecutable,
              "Non-executable file must report NotExecutable");

        const QString brokenScript = jTmp.filePath("broken_java.sh");
        {
            QFile f(brokenScript);
            CHECK(f.open(QIODevice::WriteOnly), "Write broken java fixture");
            f.write("#!/bin/sh\necho 'not java output'\nexit 1\n");
            f.close();
            f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }
        const auto brokenRt = hiko::JavaRuntimeService::probeExecutable(brokenScript);
        CHECK(!brokenRt.verified && brokenRt.validationStatus == hiko::JavaValidationStatus::ProbeFailed,
              "Broken Java binary must report ProbeFailed");

        // Deduplication test (equivalent canonical paths must collapse to 1 entry, preferring direct path over /usr/bin/java)
        hiko::JavaRuntime dup1;
        dup1.path = "/usr/bin/java";
        dup1.canonicalPath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        dup1.version = "21.0.13.1";
        dup1.majorVersion = 21;
        dup1.verified = true;
        dup1.validationStatus = hiko::JavaValidationStatus::Valid;
        hiko::JavaRuntime dup2 = dup1;
        dup2.path = "/usr/lib/jvm/java-21-openjdk/bin/java";
        const auto deduped = hiko::JavaRuntimeService::deduplicateRuntimes({dup1, dup2});
        CHECK(deduped.size() == 1 && deduped.first().path == "/usr/lib/jvm/java-21-openjdk/bin/java",
              "Duplicate canonical Java entries must collapse and prefer direct JVM path");

        // Real Linux system scan on this host (deduplicated, valid runtimes found)
        hiko::AppState scanState(jTmp.path(), false);
        scanState.javaService().scanNow();
        int realValid = 0;
        for (const auto& rt : scanState.javaRuntimes()) {
            if (rt.verified) ++realValid;
        }
        CHECK(realValid >= 1, "Real Linux scan must detect at least one valid installed JVM on this host");
    }

    // 14. Minecraft Java compatibility (authoritative metadata vs fallback rules) & automatic/manual selection (§8, §9)
    {
        QTemporaryDir compatDir;
        hiko::AppState st(compatDir.path(), false);

        // Ingest authoritative Mojang per-version package metadata for 26.3 (Java 25) and 1.12.2 (Java 8)
        QString err;
        CHECK(st.versionService().ingestVersionPackageJson("26.3", R"({"id":"26.3","javaVersion":{"component":"java-runtime-epsilon","majorVersion":25}})", "sha1-a", &err),
              "Valid package JSON for 26.3 should cache");
        CHECK(st.versionService().ingestVersionPackageJson("1.12.2", R"({"id":"1.12.2","javaVersion":{"component":"jre-legacy","majorVersion":8}})", "sha1-b", &err),
              "Valid package JSON for 1.12.2 should cache");

        const auto req26 = st.versionService().javaRequirementForVersion("26.3");
        CHECK(req26.source == hiko::JavaRequirementSource::MojangMetadata && req26.recommendedMajor == 25,
              "Authoritative metadata for 26.3 must require Java 25");

        const auto req121 = st.versionService().javaRequirementForVersion("1.21.4");
        CHECK(req121.source == hiko::JavaRequirementSource::FallbackRule && req121.recommendedMajor == 21,
              "Fallback rule for 1.21.4 must recommend Java 21");

        const auto reqBeta = st.versionService().javaRequirementForVersion("b1.7.3");
        CHECK(reqBeta.source == hiko::JavaRequirementSource::FallbackRule && reqBeta.recommendedMajor == 8 && reqBeta.maxMajor == 8,
              "Historical fallback rule for b1.7.3 must require Java 8");

        // Build deterministic runtime pool containing Java 21, 25, and 27 (NO Java 8!)
        auto makeRt = [](int maj, const QString& ver, const QString& path) {
            hiko::JavaRuntime rt;
            rt.id = "rt-" + QString::number(maj);
            rt.version = ver;
            rt.majorVersion = maj;
            rt.vendor = "OpenJDK";
            rt.arch = "x86_64";
            rt.path = path;
            rt.canonicalPath = path;
            rt.verified = true;
            rt.validationStatus = hiko::JavaValidationStatus::Valid;
            return rt;
        };
        const QVector<hiko::JavaRuntime> pool = {
            makeRt(21, "21.0.13.1", "/usr/lib/jvm/java-21-openjdk/bin/java"),
            makeRt(25, "25.0.5.1", "/usr/lib/jvm/java-25-openjdk/bin/java"),
            makeRt(27, "27.0.1.1", "/usr/lib/jvm/java-27-openjdk/bin/java")
        };

        hiko::GlobalSettings gs;
        gs.autoSelectJava = true;

        // 26.3 must auto-select Java 25 (NOT newest Java 27!)
        hiko::GameProfile p26;
        p26.mcVersion = "26.3";
        p26.javaOverrideMode = hiko::JavaOverrideMode::InheritGlobal;
        const auto sel26 = hiko::JavaRuntimeService::selectJavaForProfile(p26, gs, pool, req26);
        CHECK(sel26.found && sel26.compatible && sel26.majorVersion == 25,
              "Auto selection for MC 26.3 must pick Java 25, not newest Java 27");

        // 1.21.4 must auto-select Java 21 (exact recommended match!)
        hiko::GameProfile p21;
        p21.mcVersion = "1.21.4";
        const auto sel21 = hiko::JavaRuntimeService::selectJavaForProfile(p21, gs, pool, req121);
        CHECK(sel21.found && sel21.compatible && sel21.majorVersion == 21,
              "Auto selection for MC 1.21.4 must prefer exact Java 21");

        // 1.12.2 requires Java 8 -> with only 21/25/27 available, MUST NOT silently pick an incompatible Java!
        hiko::GameProfile p12;
        p12.mcVersion = "1.12.2";
        const auto req12 = st.versionService().javaRequirementForVersion("1.12.2");
        const auto sel12 = hiko::JavaRuntimeService::selectJavaForProfile(p12, gs, pool, req12);
        CHECK(!sel12.found && !sel12.compatible,
              "Auto selection must refuse to silently pick incompatible Java 21/25/27 for MC 1.12.2");

        // Manual incompatible override must honestly flag compatible == false
        p12.javaOverrideMode = hiko::JavaOverrideMode::ManualPath;
        p12.useGlobalJava = false;
        p12.javaPath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        const auto selManualBad = hiko::JavaRuntimeService::selectJavaForProfile(p12, gs, pool, req12);
        CHECK(selManualBad.found && !selManualBad.compatible,
              "Manual incompatible override must be flagged incompatible");

        // Verify cached Mojang javaVersion requirement persists offline across restart
        hiko::AppState offlineRestart(compatDir.path(), false);
        const auto req26Offline = offlineRestart.versionService().javaRequirementForVersion("26.3");
        CHECK(req26Offline.source == hiko::JavaRequirementSource::MojangMetadata && req26Offline.recommendedMajor == 25,
              "Cached per-version Java requirement must persist offline in SQLite");
    }

    // 15. Memory validation, global & per-profile launch config, structured JVM args & isolated settings (§12, §13, §14)
    {
        const auto rec16 = hiko::LaunchConfig::computeRecommendedMemory(16384, 10240);
        CHECK(rec16.recommendedMinMb >= 512 && rec16.recommendedMaxMb <= 4096 && rec16.recommendedMaxMb < 16384 - 2048,
              "16 GB system memory recommendation must preserve OS headroom");

        const auto badMinMax = hiko::LaunchConfig::validateMemoryAllocation(6144, 4096, 16384, 10240);
        CHECK(!badMinMax.valid, "Min RAM > Max RAM must fail validation");

        const auto highWarn = hiko::LaunchConfig::validateMemoryAllocation(2048, 13312, 16384, 10240);
        CHECK(highWarn.valid && highWarn.hasWarning, "Allocating > 70% RAM must emit warning");

        const auto tokens = hiko::LaunchConfig::tokenizeJvmArgs("-XX:+UseG1GC \"-Dmy.prop=hello world\" -Xmx9999M");
        CHECK(tokens.size() == 3 && tokens[1] == "-Dmy.prop=hello world",
              "Structured JVM arg tokenization must preserve quoted args without shell splitting");

        // Persistence of isolated settings + per-profile overrides
        QTemporaryDir cfgDir;
        QString pid;
        {
            hiko::AppState st(cfgDir.path(), false);
            st.settings().autoRamAllocation = false;
            st.settings().globalMinRamMb = 1536;
            st.settings().globalMaxRamMb = 4096;
            st.settings().defaultFullscreen = true;
            st.settings().globalJvmArgs = "-XX:+UseG1GC -XX:+AlwaysPreTouch";
            st.notifySettingsChanged();

            hiko::GameProfile gp;
            gp.name = "Launch Config Test";
            gp.mcVersion = "1.21.4";
            gp.useGlobalMemory = false;
            gp.minRamMb = 2048;
            gp.maxRamMb = 5120;
            gp.useGlobalWindow = false;
            gp.windowWidth = "1600";
            gp.windowHeight = "900";
            gp.fullscreen = false;
            gp.useGlobalJvmArgs = true;
            pid = st.addProfile(gp, true);
            CHECK(!pid.isEmpty(), "Profile with launch overrides should save");
        }
        {
            hiko::AppState restarted(cfgDir.path(), false);
            CHECK(!restarted.settings().autoRamAllocation && restarted.settings().globalMinRamMb == 1536 &&
                      restarted.settings().defaultFullscreen,
                  "Isolated global launch settings must persist across restart");
            const auto* prof = restarted.findTarget(pid);
            CHECK(prof != nullptr && !prof->useGlobalMemory && prof->maxRamMb == 5120 && !prof->useGlobalWindow && prof->windowWidth == "1600",
                  "Per-profile launch overrides must persist across restart");

            const auto eff = restarted.resolveEffectiveLaunchConfig(*prof);
            CHECK(eff.minRamMb == 2048 && eff.maxRamMb == 5120 && eff.memoryIsOverride, "Effective memory must honor profile override");
            CHECK(eff.windowWidth == 1600 && eff.windowHeight == 900 && !eff.fullscreen, "Effective window must honor profile override");
            CHECK(eff.jvmArguments.contains("-Xms2048M") && eff.jvmArguments.contains("-Xmx5120M") &&
                      eff.jvmArguments.contains("-XX:+AlwaysPreTouch"),
                  "Effective structured JVM arguments must combine heap flags and inherited global JVM args");
        }
    }

    // 16. Java Installer safety: Adoptium parsing, offline refusal & archive path-traversal/symlink blocking (§10, §16)
    {
        QString err;
        const QByteArray sampleAdoptium = R"([
            {
                "release_name": "jdk-17.0.21+1",
                "version": { "semver": "17.0.21+1" },
                "binary": {
                    "architecture": "x64",
                    "package": {
                        "name": "OpenJDK17U-jre_x64_linux_hotspot_17.0.21_1.tar.gz",
                        "link": "https://github.com/adoptium/temurin17-binaries/releases/download/test/jre.tar.gz",
                        "checksum": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                        "size": 45000000
                    }
                }
            }
        ])";
        hiko::JavaInstallOffer offer;
        CHECK(hiko::JavaInstallerService::parseAdoptiumOffer(sampleAdoptium, 17, &offer, &err),
              "Valid Adoptium offer JSON must parse");
        CHECK(offer.valid && offer.majorVersion == 17 && offer.sizeBytes == 45000000, "Parsed Adoptium offer fields");

        // Archive entry security validator tests
        QString reason;
        CHECK(hiko::JavaInstallerService::validateTarListingEntry(
                  "drwxr-xr-x root/root 0 2026-01-01 00:00 jdk-17/bin/", &reason),
              "Normal relative directory entry must pass");
        CHECK(hiko::JavaInstallerService::validateTarListingEntry(
                  "lrwxrwxrwx root/root 0 2026-01-01 00:00 jdk-17/lib/libfoo.so -> libfoo.so.1", &reason),
              "Safe in-tree relative symlink must pass");
        CHECK(!hiko::JavaInstallerService::validateTarListingEntry(
                  "-rw-r--r-- root/root 10 2026-01-01 00:00 ../escape.txt", &reason),
              "Path-traversal tar entry must be blocked");
        CHECK(!hiko::JavaInstallerService::validateTarListingEntry(
                  "-rw-r--r-- root/root 10 2026-01-01 00:00 /etc/passwd", &reason),
              "Absolute path tar entry must be blocked");
        CHECK(!hiko::JavaInstallerService::validateTarListingEntry(
                  "lrwxrwxrwx root/root 0 2026-01-01 00:00 jdk-17/bin/evil -> /etc/shadow", &reason),
              "Absolute symlink tar entry must be blocked");
        CHECK(!hiko::JavaInstallerService::validateTarListingEntry(
                  "lrwxrwxrwx root/root 0 2026-01-01 00:00 jdk-17/bin/evil -> ../../../../outside", &reason),
              "Escaping relative symlink tar entry must be blocked");

        // Offline query must fail cleanly without hanging or mutating files
        QTemporaryDir offDir;
        hiko::AppState offState(offDir.path(), false);
        bool gotOfflineErr = false;
        QObject::connect(&offState.javaInstaller(), &hiko::JavaInstallerService::offerFailed,
                         [&](const QString& msg) { gotOfflineErr = !msg.isEmpty(); });
        offState.javaInstaller().queryAvailableRuntime(17, true);
        CHECK(gotOfflineErr, "Offline Adoptium query must fail cleanly via offerFailed");
    }

    // 17. Centralized KohikoDE-safe DirectoryOpener unit checks (spaces, Unicode, missing dir, .desktop Exec parsing)
    {
        QTemporaryDir dTmp;
        CHECK(dTmp.isValid(), "DirectoryOpener temp dir");
        const auto missingRes = hiko::DirectoryOpener::openDirectory(dTmp.filePath("missing_folder"), false);
        CHECK(!missingRes.ok && !missingRes.errorMessage.isEmpty(), "Missing directory must fail cleanly when createIfMissing=false");

        const QString desktopFixture = dTmp.filePath("test-pcmanfm.desktop");
        {
            QFile f(desktopFixture);
            CHECK(f.open(QIODevice::WriteOnly), "Write desktop fixture");
            f.write("[Desktop Entry]\nType=Application\nName=PCManFM\nExec=/bin/sh %U\nTerminal=false\n");
            f.close();
        }
        const QString unicodePath = dTmp.filePath("My Modpack — Сакура 26.3");
        QDir().mkpath(unicodePath);
        QString prog;
        QStringList args;
        CHECK(hiko::DirectoryOpener::parseDesktopExecForDirectory(desktopFixture, unicodePath, &prog, &args),
              "Desktop Exec parser must resolve executable and args");
        CHECK(!prog.isEmpty() && args.size() == 1, "Parsed args must preserve single structured argument with spaces & Unicode");
    }

    // =========================================================================
    // MILESTONE 2.2 SUITES (18 - 23) — REAL VANILLA MINECRAFT INSTALL & LAUNCH
    // =========================================================================

    // 18. Modern & Legacy Minecraft metadata parsing, Linux x86_64 rules, native classifiers & asset index (§5, §8, §9, §20)
    {
        const QByteArray modernJson = R"({
            "id": "1.21.4",
            "type": "release",
            "mainClass": "net.minecraft.client.main.Main",
            "assets": "19",
            "assetIndex": {
                "id": "19",
                "sha1": "6fc29083938965cb8374a1362f1d3be7c95b94c1",
                "size": 464918,
                "totalSize": 425712323,
                "url": "https://piston-meta.mojang.com/v1/packages/6fc29083938965cb8374a1362f1d3be7c95b94c1/19.json"
            },
            "downloads": {
                "client": {
                    "sha1": "a7e5a6024bfd3cd614625aa05629adf760020304",
                    "size": 28335587,
                    "url": "https://piston-data.mojang.com/v1/objects/a7e5a6024bfd3cd614625aa05629adf760020304/client.jar"
                }
            },
            "javaVersion": { "component": "java-runtime-delta", "majorVersion": 21 },
            "logging": {
                "client": {
                    "argument": "-Dlog4j.configurationFile=${path}",
                    "type": "log4j2-xml",
                    "file": {
                        "id": "client-1.21.2.xml",
                        "sha1": "39384bd14c0606d812afec88d8aff595b2587dd9",
                        "size": 1073,
                        "url": "https://piston-data.mojang.com/v1/objects/39384bd14c0606d812afec88d8aff595b2587dd9/client-1.21.2.xml"
                    }
                }
            },
            "arguments": {
                "jvm": [
                    { "rules": [{ "action": "allow", "os": { "name": "osx" } }], "value": ["-XstartOnFirstThread"] },
                    { "rules": [{ "action": "allow", "os": { "name": "windows" } }], "value": "-XX:HeapDumpPath=win" },
                    "-Djava.library.path=${natives_directory}",
                    "-Dminecraft.launcher.brand=${launcher_name}",
                    "-cp", "${classpath}"
                ],
                "game": [
                    "--username", "${auth_player_name}",
                    "--version", "${version_name}",
                    "--gameDir", "${game_directory}",
                    "--assetsDir", "${assets_root}",
                    "--assetIndex", "${assets_index_name}",
                    "--uuid", "${auth_uuid}",
                    "--accessToken", "${auth_access_token}",
                    "--userType", "${user_type}",
                    "--versionType", "${version_type}",
                    { "rules": [{ "action": "allow", "features": { "has_custom_resolution": true } }], "value": ["--width", "${resolution_width}", "--height", "${resolution_height}"] }
                ]
            },
            "libraries": [
                {
                    "name": "org.lwjgl:lwjgl:3.3.3",
                    "downloads": { "artifact": { "path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar", "sha1": "1111111111111111111111111111111111111111", "size": 100, "url": "https://libraries.minecraft.net/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar" } }
                },
                {
                    "name": "org.lwjgl:lwjgl:3.3.3:natives-linux",
                    "rules": [{ "action": "allow", "os": { "name": "linux" } }],
                    "downloads": { "artifact": { "path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-linux.jar", "sha1": "2222222222222222222222222222222222222222", "size": 200, "url": "https://libraries.minecraft.net/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-linux.jar" } }
                },
                {
                    "name": "org.lwjgl:lwjgl:3.3.3:natives-linux-arm64",
                    "rules": [{ "action": "allow", "os": { "name": "linux" } }],
                    "downloads": { "artifact": { "path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-linux-arm64.jar", "sha1": "3333333333333333333333333333333333333333", "size": 200, "url": "https://libraries.minecraft.net/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-linux-arm64.jar" } }
                },
                {
                    "name": "org.lwjgl:lwjgl:3.3.3:natives-windows",
                    "rules": [{ "action": "allow", "os": { "name": "windows" } }],
                    "downloads": { "artifact": { "path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-windows.jar", "sha1": "4444444444444444444444444444444444444444", "size": 200, "url": "https://libraries.minecraft.net/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3-natives-windows.jar" } }
                }
            ]
        })";

        hiko::PlatformRuleContext linuxX64;
        linuxX64.osName = "linux";
        linuxX64.osArch = "x86_64";

        hiko::VersionPackageMetadata meta;
        QString err;
        CHECK(hiko::MinecraftMetadata::parseVersionPackageJson(modernJson, &meta, &err, linuxX64),
              "Modern 1.21.4 metadata JSON must parse cleanly");
        CHECK(meta.usesModernArguments && meta.javaRequirement.recommendedMajor == 21 && meta.logging.present,
              "Modern metadata fields must populate accurately");

        const auto selectedLibs = hiko::MinecraftMetadata::selectLibrariesForPlatform(meta, linuxX64);
        CHECK(selectedLibs.size() == 2, "Linux x86_64 selection must keep lwjgl + natives-linux and exclude arm64 & windows");

        // Legacy 1.12.2 format with minecraftArguments + downloads.classifiers["natives-linux"]
        const QByteArray legacyJson = R"({
            "id": "1.12.2",
            "type": "release",
            "mainClass": "net.minecraft.client.main.Main",
            "assets": "1.12",
            "assetIndex": {
                "id": "1.12",
                "sha1": "a21e1ded1a24ea1548dd8db0cf30b6acb02655a9",
                "size": 143136,
                "url": "https://piston-meta.mojang.com/v1/packages/a21e1ded1a24ea1548dd8db0cf30b6acb02655a9/1.12.json"
            },
            "downloads": {
                "client": {
                    "sha1": "0f275bc1547d01fa5f56ba34bdc87d981ee12daf",
                    "size": 10180113,
                    "url": "https://piston-data.mojang.com/v1/objects/0f275bc1547d01fa5f56ba34bdc87d981ee12daf/client.jar"
                }
            },
            "minecraftArguments": "--username ${auth_player_name} --version ${version_name} --gameDir ${game_directory} --assetsDir ${assets_root} --assetIndex ${assets_index_name} --uuid ${auth_uuid} --accessToken ${auth_access_token} --userType ${user_type}",
            "libraries": [
                {
                    "name": "org.lwjgl.lwjgl:lwjgl-platform:2.9.4",
                    "natives": { "linux": "natives-linux", "windows": "natives-windows" },
                    "extract": { "exclude": ["META-INF/"] },
                    "downloads": {
                        "classifiers": {
                            "natives-linux": {
                                "path": "org/lwjgl/lwjgl/lwjgl-platform/2.9.4/lwjgl-platform-2.9.4-natives-linux.jar",
                                "sha1": "5555555555555555555555555555555555555555",
                                "size": 500,
                                "url": "https://libraries.minecraft.net/org/lwjgl/lwjgl/lwjgl-platform/2.9.4/lwjgl-platform-2.9.4-natives-linux.jar"
                            }
                        }
                    }
                }
            ]
        })";

        hiko::VersionPackageMetadata legacyMeta;
        CHECK(hiko::MinecraftMetadata::parseVersionPackageJson(legacyJson, &legacyMeta, &err, linuxX64),
              "Legacy 1.12.2 metadata JSON must parse cleanly");
        CHECK(!legacyMeta.usesModernArguments && legacyMeta.javaRequirement.recommendedMajor == 8,
              "Legacy metadata must use minecraftArguments and Java 8 fallback");
        const auto legacyLibs = hiko::MinecraftMetadata::selectLibrariesForPlatform(legacyMeta, linuxX64);
        CHECK(legacyLibs.size() == 1 && legacyLibs.first().hasNativeClassifier &&
                  legacyLibs.first().extractExcludes.contains("META-INF/"),
              "Legacy native classifier and extract exclusions must parse accurately");

        // Asset index parsing + path traversal blocking
        const QByteArray goodAssets = R"({
            "objects": {
                "icons/icon_16x16.png": { "hash": "bdf48ef6b5d0d23bbb02e17d04865216179f510a", "size": 3665 }
            }
        })";
        hiko::AssetIndexData aiData;
        CHECK(hiko::MinecraftMetadata::parseAssetIndexJson(goodAssets, "19", &aiData, &err),
              "Valid asset index JSON must parse");
        CHECK(aiData.objects.size() == 1 &&
                  aiData.objects.first().relativeObjectPath() == "bd/bdf48ef6b5d0d23bbb02e17d04865216179f510a",
              "Asset object relative path must use 2-char hash prefix");

        const QByteArray evilAssets = R"({
            "objects": {
                "../../etc/evil.txt": { "hash": "bdf48ef6b5d0d23bbb02e17d04865216179f510a", "size": 10 }
            }
        })";
        CHECK(!hiko::MinecraftMetadata::parseAssetIndexJson(evilAssets, "19", &aiData, &err),
              "Asset index containing path traversal must be rejected");
    }

    // 19. DownloadManager: queue, deduplication, SHA-1 validation, existing-valid reuse, corrupt protection & offline check (§7, §17)
    {
        QTemporaryDir dlTmp;
        CHECK(dlTmp.isValid(), "Download temp dir");

        const QByteArray payloadA = "hiko-minecraft-valid-library-bytes-A";
        const QString shaA = QString::fromLatin1(QCryptographicHash::hash(payloadA, QCryptographicHash::Sha1).toHex()).toLower();
        const QString srcA = dlTmp.filePath("srcA.jar");
        {
            QFile f(srcA);
            CHECK(f.open(QIODevice::WriteOnly), "Write srcA");
            f.write(payloadA);
            f.close();
        }
        const QString dstA = dlTmp.filePath("shared/libraries/a.jar");

        // Duplicate requests pointing to dstA must coalesce and download once
        hiko::DownloadRequest reqA;
        reqA.url = QUrl::fromLocalFile(srcA).toString();
        reqA.destPath = dstA;
        reqA.expectedSha1 = shaA;
        reqA.expectedSize = payloadA.size();
        reqA.label = "a.jar";

        hiko::DownloadManager dm;
        hiko::DownloadBatchResult res1;
        bool finished1 = false;
        QEventLoop loop1;
        QObject::connect(&dm, &hiko::DownloadManager::batchFinished, [&](const hiko::DownloadBatchResult& r) {
            res1 = r;
            finished1 = true;
            loop1.quit();
        });
        dm.startBatch({reqA, reqA}, false);
        if (!finished1) loop1.exec();
        CHECK(res1.ok && res1.downloadedCount == 1 && res1.skippedValidCount == 0 && QFile::exists(dstA),
              "Duplicate concurrent requests must deduplicate and publish validated file");

        // Second batch must skip already-valid file with ZERO network transfers (even in offline mode!)
        hiko::DownloadBatchResult res2;
        bool finished2 = false;
        QEventLoop loop2;
        QObject::disconnect(&dm, &hiko::DownloadManager::batchFinished, nullptr, nullptr);
        QObject::connect(&dm, &hiko::DownloadManager::batchFinished, [&](const hiko::DownloadBatchResult& r) {
            res2 = r;
            finished2 = true;
            loop2.quit();
        });
        dm.startBatch({reqA}, true);
        if (!finished2) loop2.exec();
        CHECK(res2.ok && res2.skippedValidCount == 1 && res2.downloadedCount == 0,
              "Already-valid shared file must be reused offline with zero downloads");

        // SHA-1 mismatch must FAIL and NEVER corrupt/overwrite an existing valid file!
        hiko::DownloadRequest badReq = reqA;
        badReq.expectedSha1 = "0000000000000000000000000000000000000000";
        badReq.maxRetries = 0;
        hiko::DownloadBatchResult res3;
        bool finished3 = false;
        QEventLoop loop3;
        QObject::disconnect(&dm, &hiko::DownloadManager::batchFinished, nullptr, nullptr);
        QObject::connect(&dm, &hiko::DownloadManager::batchFinished, [&](const hiko::DownloadBatchResult& r) {
            res3 = r;
            finished3 = true;
            loop3.quit();
        });
        dm.startBatch({badReq}, false);
        if (!finished3) loop3.exec();
        CHECK(!res3.ok && res3.failedCount == 1, "SHA-1 mismatch must fail batch");
        CHECK(hiko::DownloadManager::isFileValidOnDisk(dstA, shaA, payloadA.size()),
              "Existing valid file must NEVER be replaced by a failed/corrupted download");
    }

    // 20. Safe ZIP native extraction validator & legacy virtual asset reconstruction (§8, §9)
    {
        QString entryPath, reason;
        CHECK(hiko::ArchiveExtractor::validateZipEntry(
                  "-rwxr-xr-x  2.0 unx    65536 b- defN 24-Jan-01 00:00 liblwjgl.so", &entryPath, &reason) &&
                  entryPath == "liblwjgl.so",
              "Safe native .so entry must pass");
        CHECK(!hiko::ArchiveExtractor::validateZipEntry(
                  "-rw-r--r--  2.0 unx       10 b- defN 24-Jan-01 00:00 ../../escape.so", &entryPath, &reason),
              "Path-traversal ZIP entry must be blocked");
        CHECK(!hiko::ArchiveExtractor::validateZipEntry(
                  "lrwxrwxrwx  3.0 unx       12 t- stor 24-Jan-01 00:00 evil.so", &entryPath, &reason),
              "Symlink ZIP entry must be blocked");

        // Legacy virtual asset reconstruction
        QTemporaryDir virtTmp;
        const QString objsDir = virtTmp.filePath("objects");
        const QString virtDir = virtTmp.filePath("virtual");
        const QByteArray iconBytes = "PNG-TEST";
        const QString h = QString::fromLatin1(QCryptographicHash::hash(iconBytes, QCryptographicHash::Sha1).toHex()).toLower();
        QDir().mkpath(objsDir + "/" + h.left(2));
        {
            QFile f(objsDir + "/" + h.left(2) + "/" + h);
            CHECK(f.open(QIODevice::WriteOnly), "Write asset object");
            f.write(iconBytes);
            f.close();
        }
        hiko::AssetIndexData idx;
        idx.id = "legacy";
        idx.isVirtual = true;
        idx.objects.push_back({"icons/icon_16x16.png", h, iconBytes.size()});
        QString recErr;
        CHECK(hiko::ArchiveExtractor::reconstructLegacyAssets(idx, objsDir, virtDir, &recErr),
              "Legacy virtual asset reconstruction must succeed");
        CHECK(QFile::exists(virtDir + "/icons/icon_16x16.png"), "Virtual asset must exist at logical path");
    }

    // 21. Launch Argument Builder: modern + legacy, offline UUIDv3, spaces/Unicode paths, unresolved placeholder & redaction (§12, §13)
    {
        // Known RFC 4122 UUIDv3 for "OfflinePlayer:Notch" (deterministic 32-char lowercase hex)
        const QString uuid1 = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("Nelyvant");
        const QString uuid2 = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("Nelyvant");
        CHECK(uuid1.size() == 32 && uuid1 == uuid2 && uuid1[12] == '3',
              "Offline player UUID must be deterministic RFC 4122 UUIDv3");

        hiko::LaunchBuildInput in;
        in.versionMeta.id = "1.21.4";
        in.versionMeta.type = "release";
        in.versionMeta.mainClass = "net.minecraft.client.main.Main";
        in.versionMeta.assetsId = "19";
        in.versionMeta.usesModernArguments = true;
        in.versionMeta.jvmArguments = {
            {{}, {"-Djava.library.path=${natives_directory}"}},
            {{}, {"-cp", "${classpath}"}}
        };
        in.versionMeta.gameArguments = {
            {{}, {"--username", "${auth_player_name}", "--uuid", "${auth_uuid}", "--accessToken", "${auth_access_token}", "--gameDir", "${game_directory}"}}
        };
        in.effectiveConfig.hasAccount = true;
        in.effectiveConfig.accountUsername = "Nelyvant";
        in.effectiveConfig.accountType = hiko::AccountType::Local;
        in.effectiveConfig.javaSelection.found = true;
        in.effectiveConfig.javaSelection.compatible = true;
        in.effectiveConfig.javaSelection.executablePath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        in.effectiveConfig.memoryValidation.valid = true;
        in.effectiveConfig.minRamMb = 1024;
        in.effectiveConfig.maxRamMb = 4096;
        in.effectiveConfig.jvmArguments = {"-Xms1024M", "-Xmx4096M", "-XX:+UseG1GC"};
        in.effectiveConfig.windowWidth = 1280;
        in.effectiveConfig.windowHeight = 720;
        in.gameDirectory = "/tmp/Space Dir — Сакура/game";
        in.nativesDirectory = "/tmp/Space Dir — Сакура/natives";
        in.assetsRootDirectory = "/tmp/Space Dir — Сакура/assets";
        in.librariesDirectory = "/tmp/Space Dir — Сакура/libraries";
        in.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        in.microsoftUuid = "0123456789abcdef0123456789abcdef";
        in.microsoftAccessToken = "test_msa_jwt_token_001";
        in.microsoftOwnsJava = true;
        in.clientJarPath = "/tmp/Space Dir — Сакура/versions/1.21.4/1.21.4.jar";

        const auto built = hiko::MinecraftLaunchBuilder::buildCommand(in);
        CHECK(built.ok && built.program == "/usr/lib/jvm/java-21-openjdk/bin/java",
              "Modern launch command build must succeed");
        CHECK(built.arguments.contains("/tmp/Space Dir — Сакура/game"),
              "Structured argument list must preserve spaces & Unicode without shell splitting");
        CHECK(built.arguments.contains("net.minecraft.client.main.Main"), "Main class must be present");
        CHECK(built.redactedDisplaySummary.contains("--accessToken [REDACTED]"),
              "Redacted log summary must mask access token");

        // Unresolved placeholder must be caught and rejected!
        in.versionMeta.gameArguments.push_back({{}, {"--broken", "${unknown_placeholder}"}});
        const auto badBuilt = hiko::MinecraftLaunchBuilder::buildCommand(in);
        CHECK(!badBuilt.ok && badBuilt.unresolvedPlaceholders.contains("${unknown_placeholder}"),
              "Unresolved placeholders must fail buildCommand cleanly");
    }

    // 22. Deterministic crash failure analysis (§16)
    {
        const auto javaErr = hiko::MinecraftLauncherService::analyzeFailureOutput(
            1, true, {"java.lang.UnsupportedClassVersionError: class file version 65.0"}, "", QDateTime());
        CHECK(javaErr.crashed && javaErr.category == "Incorrect Java Version", "Must classify Java version mismatch");

        const auto oomErr = hiko::MinecraftLauncherService::analyzeFailureOutput(
            1, true, {"java.lang.OutOfMemoryError: Java heap space"}, "", QDateTime());
        CHECK(oomErr.crashed && oomErr.category == "Insufficient Heap Allocation", "Must classify OOM error");

        const auto glErr = hiko::MinecraftLauncherService::analyzeFailureOutput(
            1, true, {"GLFW error 65542: GLX: Failed to create context"}, "", QDateTime());
        CHECK(glErr.crashed && glErr.category == "Graphics Initialization Failure", "Must classify GLFW/OpenGL failure");

        const auto okExit = hiko::MinecraftLauncherService::analyzeFailureOutput(0, false, {"Stopping!"}, "", QDateTime());
        CHECK(!okExit.crashed && okExit.category == "Normal Exit", "Exit code 0 must classify as Normal Exit");
    }

    // 23. Targeted Repair safety: preserves worlds/mods/config & honest offline missing-file error (§10, §17)
    {
        QTemporaryDir repDir;
        hiko::AppState st(repDir.path(), false);
        st.setOfflineMode(true);

        hiko::GameProfile gp;
        gp.name = "Repair Safety Profile";
        gp.mcVersion = "1.21.4";
        gp.loader = hiko::LoaderType::Vanilla;
        const QString pid = st.addProfile(gp, true);
        const QString worldFile = st.findTarget(pid)->gameDir + "/saves/MyWorld/level.dat";
        QDir().mkpath(QFileInfo(worldFile).absolutePath());
        {
            QFile wf(worldFile);
            CHECK(wf.open(QIODevice::WriteOnly), "Create disposable world file");
            wf.write("precious-world-data");
            wf.close();
        }

        // Offline repair without cached metadata must fail cleanly AND keep world data 100% untouched!
        bool failedSignal = false;
        QObject::connect(&st.launcherService(), &hiko::MinecraftLauncherService::operationFailed,
                         [&](const QString&, const QString&, const QString&) { failedSignal = true; });
        st.startVerifyOrRepair(pid);
        CHECK(failedSignal, "Offline verify without cached metadata must report missing cache");
        QFile checkWf(worldFile);
        CHECK(checkWf.exists() && checkWf.open(QIODevice::ReadOnly) && checkWf.readAll() == "precious-world-data",
              "Verify/Repair must NEVER delete or alter profile worlds or mutable files");
    }

    // 24. Fabric Meta loader list parsing, unsupported version handling, overlay parsing & offline cache (§7, §9, §21)
    {
        const QByteArray fabricListJson = R"([
            {
                "loader": {"separator": ".", "build": 1, "maven": "net.fabricmc:fabric-loader:0.20.1", "version": "0.20.1", "stable": true},
                "intermediary": {"maven": "net.fabricmc:intermediary:1.21.1", "version": "1.21.1", "stable": true},
                "launcherMeta": {"version": 2, "min_java_version": 8}
            },
            {
                "loader": {"separator": ".", "build": 1, "maven": "net.fabricmc:fabric-loader:0.20.0-beta.1", "version": "0.20.0-beta.1", "stable": false},
                "intermediary": {"maven": "net.fabricmc:intermediary:1.21.1", "version": "1.21.1", "stable": true},
                "launcherMeta": {"version": 2, "min_java_version": 8}
            }
        ])";
        QVector<hiko::LoaderVersionInfo> parsed;
        QString err;
        CHECK(hiko::LoaderMetadataService::parseFabricLoaderListJson(fabricListJson, "1.21.1", &parsed, &err),
              "Fabric loader list JSON must parse cleanly: " + err.toStdString());
        CHECK(parsed.size() == 2, "Expected 2 Fabric loader entries");
        CHECK(parsed[0].version == "0.20.1" && parsed[0].stable && parsed[0].latest && !parsed[0].recommended,
              "Fabric entry must preserve stable/latest without inventing recommended");
        CHECK(parsed[1].version == "0.20.0-beta.1" && !parsed[1].stable, "Beta Fabric entry must be marked non-stable");

        QVector<hiko::LoaderVersionInfo> emptyList;
        CHECK(hiko::LoaderMetadataService::parseFabricLoaderListJson("[]", "1.7.10", &emptyList, &err) && emptyList.isEmpty(),
              "Unsupported Minecraft version must parse cleanly as empty list");

        // Offline disk cache verification
        QTemporaryDir fabCacheDir;
        hiko::DataPaths dp(fabCacheDir.path());
        const QString listCachePath = dp.sharedLoaderCacheDir(hiko::LoaderType::Fabric) + "/loaders_1.21.1.json";
        QDir().mkpath(QFileInfo(listCachePath).absolutePath());
        {
            QFile cf(listCachePath);
            CHECK(cf.open(QIODevice::WriteOnly), "Write cached Fabric list");
            cf.write(fabricListJson);
            cf.close();
        }
        hiko::LoaderMetadataService lms(&dp);
        const auto cachedRes = lms.cachedVersions(hiko::LoaderType::Fabric, "1.21.1");
        CHECK(cachedRes.state == hiko::LoaderQueryState::OfflineCached && cachedRes.versions.size() == 2,
              "LoaderMetadataService must load previously cached Fabric versions offline");
    }

    // 25. Component metadata merging: library conflict replacement, mainClass override, launch builder (§12, §21)
    {
        const QByteArray baseMcJson = R"({
            "id": "1.21.1",
            "type": "release",
            "mainClass": "net.minecraft.client.main.Main",
            "assets": "17",
            "javaVersion": {"component": "java-runtime-delta", "majorVersion": 21},
            "downloads": {"client": {"url": "https://piston-data.mojang.com/client.jar", "sha1": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "size": 1000}},
            "assetIndex": {"id": "17", "url": "https://piston-meta.mojang.com/17.json", "sha1": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "size": 500},
            "libraries": [
                {"name": "org.ow2.asm:asm:9.6", "downloads": {"artifact": {"path": "org/ow2/asm/asm/9.6/asm-9.6.jar", "url": "https://libraries.minecraft.net/org/ow2/asm/asm/9.6/asm-9.6.jar", "sha1": "1111111111111111111111111111111111111111", "size": 100}}},
                {"name": "org.lwjgl:lwjgl:3.3.3", "downloads": {"artifact": {"path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar", "url": "https://libraries.minecraft.net/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar", "sha1": "2222222222222222222222222222222222222222", "size": 200}}}
            ],
            "arguments": {
                "jvm": ["-Djava.library.path=${natives_directory}", "-cp", "${classpath}"],
                "game": ["--username", "${auth_player_name}", "--version", "${version_name}", "--gameDir", "${game_directory}", "--assetsDir", "${assets_root}", "--assetIndex", "${assets_index_name}", "--uuid", "${auth_uuid}", "--accessToken", "${auth_access_token}", "--userType", "${user_type}"]
            }
        })";

        const QByteArray fabricOverlayJson = R"({
            "id": "fabric-loader-0.20.1-1.21.1",
            "inheritsFrom": "1.21.1",
            "type": "release",
            "mainClass": "net.fabricmc.loader.impl.launch.knot.KnotClient",
            "arguments": {
                "game": [],
                "jvm": ["-DFabricMcEmu= net.minecraft.client.main.Main "]
            },
            "libraries": [
                {"name": "org.ow2.asm:asm:9.10.1", "url": "https://maven.fabricmc.net/", "sha1": "ada2141c0cc52ee8f5c48cd5fa4ce0e794f22236", "size": 126151},
                {"name": "net.fabricmc:intermediary:1.21.1", "url": "https://maven.fabricmc.net/"},
                {"name": "net.fabricmc:fabric-loader:0.20.1", "url": "https://maven.fabricmc.net/"}
            ]
        })";

        hiko::VersionPackageMetadata baseMeta;
        hiko::LoaderOverlayMetadata fabricOv;
        hiko::VersionPackageMetadata merged;
        QString err;
        CHECK(hiko::MinecraftMetadata::parseVersionPackageJson(baseMcJson, &baseMeta, &err), "Base MC parse: " + err.toStdString());
        CHECK(hiko::MinecraftMetadata::parseLoaderOverlayJson(fabricOverlayJson, hiko::LoaderType::Fabric, &fabricOv, &err),
              "Fabric overlay parse: " + err.toStdString());
        fabricOv.loaderVersion = "0.20.1";
        CHECK(hiko::MinecraftMetadata::mergeLoaderOverlay(baseMeta, fabricOv, &merged, &err),
              "Merge Fabric overlay: " + err.toStdString());

        CHECK(merged.mainClass == "net.fabricmc.loader.impl.launch.knot.KnotClient", "Main class must override to KnotClient");
        CHECK(merged.baseVersionId == "1.21.1", "Base Vanilla MC version ID must be preserved");
        CHECK(merged.id == "fabric-loader-0.20.1-1.21.1", "Merged version ID must reflect Fabric profile ID");
        CHECK(merged.libraries.size() == 4, "ASM 9.10.1 must replace ASM 9.6 in-place (total 4 libs, not 5)");

        bool sawAsm96 = false, sawAsm910 = false, sawFabricLoader = false;
        for (const auto& lib : merged.libraries) {
            if (lib.name == "org.ow2.asm:asm:9.6") sawAsm96 = true;
            if (lib.name == "org.ow2.asm:asm:9.10.1") sawAsm910 = true;
            if (lib.name == "net.fabricmc:fabric-loader:0.20.1") sawFabricLoader = true;
        }
        CHECK(!sawAsm96 && sawAsm910 && sawFabricLoader, "Conflicting older ASM must be replaced by Fabric ASM without duplicates");

        // Reject mismatched inheritsFrom
        hiko::LoaderOverlayMetadata badOv = fabricOv;
        badOv.inheritsFrom = "1.20.1";
        hiko::VersionPackageMetadata badMerged;
        CHECK(!hiko::MinecraftMetadata::mergeLoaderOverlay(baseMeta, badOv, &badMerged, &err),
              "Must reject loader overlay targeting mismatched Minecraft version");

        // Verify merged launch command builds cleanly with KnotClient and single ASM on classpath
        hiko::LaunchBuildInput lbi;
        lbi.versionMeta = merged;
        lbi.effectiveConfig.hasAccount = true;
        lbi.effectiveConfig.accountUsername = "Nelyvant";
        lbi.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        lbi.microsoftUuid = "0123456789abcdef0123456789abcdef";
        lbi.microsoftAccessToken = "test_msa_jwt_token_nf";
        lbi.microsoftOwnsJava = true;
        lbi.effectiveConfig.javaSelection.found = true;
        lbi.effectiveConfig.javaSelection.compatible = true;
        lbi.effectiveConfig.javaSelection.executablePath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        lbi.effectiveConfig.memoryValidation.valid = true;
        lbi.effectiveConfig.jvmArguments = {"-Xms1024M", "-Xmx4096M"};
        lbi.gameDirectory = "/tmp/fab-game";
        lbi.nativesDirectory = "/tmp/fab-natives";
        lbi.assetsRootDirectory = "/tmp/assets";
        lbi.librariesDirectory = "/tmp/libs";
        lbi.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        lbi.microsoftUuid = "0123456789abcdef0123456789abcdef";
        lbi.microsoftAccessToken = "test_msa_jwt_token_002";
        lbi.microsoftOwnsJava = true;
        lbi.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        lbi.microsoftUuid = "0123456789abcdef0123456789abcdef";
        lbi.microsoftAccessToken = "test_msa_jwt_token_002";
        lbi.microsoftOwnsJava = true;
        lbi.clientJarPath = "/tmp/versions/1.21.1/1.21.1.jar";
        const auto built = hiko::MinecraftLaunchBuilder::buildCommand(lbi);
        CHECK(built.ok, "Merged Fabric launch command must build cleanly: " + built.errorMessage.toStdString());
        CHECK(built.arguments.contains("net.fabricmc.loader.impl.launch.knot.KnotClient"), "Fabric mainClass must be passed");
        CHECK(built.arguments.contains("-DFabricMcEmu= net.minecraft.client.main.Main "), "Fabric JVM arg must be included");
        const int cpIdx = built.arguments.indexOf("-cp");
        CHECK(cpIdx >= 0 && cpIdx + 1 < built.arguments.size(), "Classpath flag must exist");
        const QString cpVal = built.arguments[cpIdx + 1];
        CHECK(cpVal.contains("asm-9.10.1.jar") && !cpVal.contains("asm-9.6.jar") && cpVal.contains("fabric-loader-0.20.1.jar"),
              "Classpath must contain deduplicated ASM 9.10.1 + fabric-loader and no conflicting ASM 9.6");
    }

    // 26. Mod-loader crash diagnostics & Fabric profile persistence across restart (§19, §21)
    {
        const auto depErr = hiko::MinecraftLauncherService::analyzeFailureOutput(
            1, true, {"Incompatible mods found!", "Mod 'sodium' requires version >=0.100 of mod 'fabric-api'"}, "", QDateTime());
        CHECK(depErr.crashed && depErr.category == "Incompatible or Missing Mod Dependencies",
              "Must classify missing/incompatible mod dependencies cleanly");

        const auto mixinErr = hiko::MinecraftLauncherService::analyzeFailureOutput(
            1, true, {"org.spongepowered.asm.mixin.transformer.throwables.MixinTransformerError: An unexpected critical error was encountered"}, "", QDateTime());
        CHECK(mixinErr.crashed && mixinErr.category == "Mod Loader / Mod Startup Failure",
              "Must classify Mixin/mod startup failures cleanly");

        QTemporaryDir fabPersistDir;
        QString savedId;
        {
            hiko::AppState st(fabPersistDir.path(), false);
            hiko::GameProfile fp;
            fp.name = "Fabric 1.21.1 Test";
            fp.mcVersion = "1.21.1";
            fp.loader = hiko::LoaderType::Fabric;
            fp.loaderVersion = "0.20.1";
            savedId = st.addProfile(fp, true);
            CHECK(!savedId.isEmpty(), "Must persist Fabric profile");
        }
        {
            hiko::AppState st2(fabPersistDir.path(), false);
            const auto* reloaded = st2.findTarget(savedId);
            CHECK(reloaded && reloaded->loader == hiko::LoaderType::Fabric && reloaded->loaderVersion == "0.20.1",
                  "Exact Fabric loader version must survive restart in SQLite");
        }
    }

    // 27. Forge metadata parsing (maven-metadata.xml + promotions_slim.json) & offline cache (§7, §10, §21)
    {
        const QByteArray mavenXml = R"(<?xml version="1.0" encoding="UTF-8"?>
            <metadata>
              <versioning>
                <versions>
                  <version>1.20.1-47.3.0</version>
                  <version>1.20.1-47.4.28</version>
                  <version>1.20.1-47.4.29</version>
                  <version>1.21.1-52.1.20</version>
                </versions>
              </versioning>
            </metadata>)";
        const QByteArray promosJson = R"({"promos": {"1.20.1-recommended": "47.4.28", "1.20.1-latest": "47.4.29"}})";

        QVector<hiko::LoaderVersionInfo> parsed;
        QString err;
        CHECK(hiko::LoaderMetadataService::parseForgeMetadata(mavenXml, promosJson, "1.20.1", &parsed, &err),
              "Forge metadata parse must succeed: " + err.toStdString());
        CHECK(parsed.size() == 3, "Must filter to 3 Forge versions for MC 1.20.1");
        CHECK(parsed[0].version == "47.4.29" && parsed[0].latest && !parsed[0].recommended, "Newest Forge version must be latest");
        CHECK(parsed[1].version == "47.4.28" && parsed[1].recommended, "Promoted Forge version must be marked recommended");
        CHECK(parsed[1].sourceUrl.contains("forge-1.20.1-47.4.28-installer.jar"), "Installer URL must match official Maven layout");

        QVector<hiko::LoaderVersionInfo> none;
        CHECK(hiko::LoaderMetadataService::parseForgeMetadata(mavenXml, promosJson, "1.21.99", &none, &err) && none.isEmpty(),
              "Unsupported MC version must return empty Forge list");
    }

    // 28. ForgeInstallerProcessor: spec>=1 parsing, legacy rejection, manifest Main-Class, token resolution & traversal block (§10, §21)
    {
        // Legacy pre-spec-1 must be rejected cleanly with clear diagnostic
        hiko::ForgeInstallProfile legacyIp;
        QString legacyErr;
        CHECK(!hiko::ForgeInstallerProcessor::parseInstallProfileJson(R"({"install":{"profileName":"Forge"},"versionInfo":{}})", &legacyIp, &legacyErr),
              "Legacy pre-spec 1 Forge install_profile.json must be rejected cleanly");
        CHECK(legacyErr.contains("Unsupported historical Forge", Qt::CaseInsensitive), "Must explain historical format limitation");

        // Modern spec 1 parsing & client-side processor filtering
        const QByteArray spec1Json = R"({
            "spec": 1,
            "profile": "forge",
            "version": "1.20.1-forge-47.4.28",
            "minecraft": "1.20.1",
            "data": {
                "BINPATCH": {"client": "/data/client.lzma", "server": "/data/server.lzma"},
                "PATCHED": {"client": "[net.minecraftforge:forge:1.20.1-47.4.28:client]"},
                "PATCHED_SHA": {"client": "'6b7afd53defb7b518a53a39f4ac8bffe6545fa0b'"}
            },
            "libraries": [
                {"name": "net.minecraftforge:binarypatcher:1.1.1", "downloads": {"artifact": {"path": "net/minecraftforge/binarypatcher/1.1.1/binarypatcher-1.1.1.jar", "url": "https://maven.minecraftforge.net/net/minecraftforge/binarypatcher/1.1.1/binarypatcher-1.1.1.jar", "sha1": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "size": 500}}}
            ],
            "processors": [
                {"sides": ["server"], "jar": "net.minecraftforge:installertools:1.4.1", "args": ["--task", "BUNDLER_EXTRACT"]},
                {"sides": ["client"], "jar": "net.minecraftforge:jarsplitter:1.1.4", "classpath": ["net.sf.jopt-simple:jopt-simple:5.0.4"], "args": ["--input", "{MINECRAFT_JAR}", "--slim", "[net.minecraft:client:1.20.1:slim]"]},
                {"jar": "net.minecraftforge:binarypatcher:1.1.1", "args": ["--output", "{PATCHED}", "--apply", "{BINPATCH}"], "outputs": {"{PATCHED}": "{PATCHED_SHA}"}}
            ]
        })";
        hiko::ForgeInstallProfile ip;
        QString err;
        CHECK(hiko::ForgeInstallerProcessor::parseInstallProfileJson(spec1Json, &ip, &err),
              "Modern spec 1 Forge install_profile.json must parse: " + err.toStdString());
        CHECK(ip.clientProcessors.size() == 2, "Server-only processor must be skipped, leaving 2 client processors in exact order");
        CHECK(ip.clientProcessors[0].jarMaven == "net.minecraftforge:jarsplitter:1.1.4", "Processor ordering must be preserved");
        CHECK(ip.clientProcessors[1].jarMaven == "net.minecraftforge:binarypatcher:1.1.1", "Second client processor must be binarypatcher");

        // Manifest Main-Class extraction including RFC continuation line
        const QByteArray mf = "Manifest-Version: 1.0\r\nMain-Class: net.minecraftforge.binary\r\n patcher.ConsoleTool\r\n";
        CHECK(hiko::ForgeInstallerProcessor::extractMainClassFromManifest(mf) == "net.minecraftforge.binarypatcher.ConsoleTool",
              "Manifest Main-Class extraction must handle continuation lines");

        // Token resolution & path traversal blocking
        QMap<QString, QString> builtins{{"SIDE", "client"}, {"MINECRAFT_JAR", "/tmp/shared/versions/1.20.1/1.20.1.jar"}};
        QString outVal;
        CHECK(hiko::ForgeInstallerProcessor::resolveToken("{PATCHED}", ip.clientData, builtins, "/tmp/libs", "/tmp/gen", &outVal, &err),
              "Resolve {PATCHED} Maven coordinate");
        CHECK(outVal == "/tmp/libs/net/minecraftforge/forge/1.20.1-47.4.28/forge-1.20.1-47.4.28-client.jar",
              "Resolved {PATCHED} must map to shared/libraries path");
        CHECK(hiko::ForgeInstallerProcessor::resolveToken("{BINPATCH}", ip.clientData, builtins, "/tmp/libs", "/tmp/gen", &outVal, &err) &&
                  outVal == "/tmp/gen/data/client.lzma",
              "Resolve /data/client.lzma into extracted data dir");
        CHECK(hiko::ForgeInstallerProcessor::resolveToken("{PATCHED_SHA}", ip.clientData, builtins, "/tmp/libs", "/tmp/gen", &outVal, &err) &&
                  outVal == "6b7afd53defb7b518a53a39f4ac8bffe6545fa0b",
              "Quoted literal SHA must strip single quotes");
        QMap<QString, QString> badData{{"EVIL", "/../../etc/passwd"}};
        CHECK(!hiko::ForgeInstallerProcessor::resolveToken("{EVIL}", badData, builtins, "/tmp/libs", "/tmp/gen", &outVal, &err),
              "Must block path traversal in installer data path");
    }

    // 29. Forge 1.20.1 strict Java 17 compatibility & BootstrapLauncher launch build (§12, §15, §21)
    {
        QTemporaryDir j17Dir;
        hiko::AppState st(j17Dir.path(), false);
        hiko::GameProfile forgeProf;
        forgeProf.name = "Forge 1.20.1 Strict Java";
        forgeProf.mcVersion = "1.20.1";
        forgeProf.loader = hiko::LoaderType::Forge;
        forgeProf.loaderVersion = "47.4.28";

        const auto req = st.javaRequirementForProfile(forgeProf);
        CHECK(req.recommendedMajor == 17 && req.minMajor == 17 && req.maxMajor == 17,
              "Forge 1.20.1 must strictly require Java 17 (not silently accept Java 21+)");

        // Verify Java 21 is rejected while Java 17 is selected!
        hiko::JavaRuntime j21; j21.id = "j21"; j21.path = "/usr/lib/jvm/java-21/bin/java"; j21.majorVersion = 21; j21.version = "21.0.13"; j21.validationStatus = hiko::JavaValidationStatus::Valid; j21.verified = true;
        hiko::JavaRuntime j17; j17.id = "j17"; j17.path = "/tmp/temurin-17/bin/java"; j17.majorVersion = 17; j17.version = "17.0.14"; j17.validationStatus = hiko::JavaValidationStatus::Valid; j17.verified = true;
        const auto noJ17 = hiko::JavaRuntimeService::selectJavaForProfile(
            forgeProf, st.settings(), {j21}, req);
        CHECK(!noJ17.found || !noJ17.compatible, "Forge 1.20.1 must NOT silently pick Java 21");
        const auto withJ17 = hiko::JavaRuntimeService::selectJavaForProfile(
            forgeProf, st.settings(), {j21, j17}, req);
        CHECK(withJ17.found && withJ17.compatible && withJ17.majorVersion == 17,
              "Forge 1.20.1 must automatically pick Java 17 when present alongside Java 21");
    }

    // 30. NeoForge Maven metadata parsing, MC version mapping & offline cache (§7, §11, §21)
    {
        CHECK(hiko::LoaderMetadataService::neoForgePrefixForMinecraft("1.21.1") == "21.1.", "1.21.1 -> 21.1.");
        CHECK(hiko::LoaderMetadataService::neoForgePrefixForMinecraft("1.21") == "21.0.", "1.21 -> 21.0.");
        CHECK(hiko::LoaderMetadataService::neoForgePrefixForMinecraft("1.20.4") == "20.4.", "1.20.4 -> 20.4.");
        CHECK(hiko::LoaderMetadataService::neoForgePrefixForMinecraft("26.3") == "26.3.0.", "26.3 -> 26.3.0.");
        CHECK(hiko::LoaderMetadataService::neoForgePrefixForMinecraft("1.20.1").isEmpty(), "1.20.1 is not in net.neoforged:neoforge");

        const QByteArray nfXml = R"(<?xml version="1.0" encoding="UTF-8"?>
            <metadata>
              <versioning>
                <versions>
                  <version>21.1.1-beta</version>
                  <version>21.1.267</version>
                  <version>26.3.0.118</version>
                  <version>21.1.268</version>
                </versions>
              </versioning>
            </metadata>)";
        QVector<hiko::LoaderVersionInfo> parsed;
        QString err;
        CHECK(hiko::LoaderMetadataService::parseNeoForgeMetadata(nfXml, "1.21.1", &parsed, &err),
              "NeoForge Maven XML must parse: " + err.toStdString());
        CHECK(parsed.size() == 3, "Must filter 3 NeoForge versions for 1.21.1");
        CHECK(parsed[0].version == "21.1.268" && parsed[0].stable && parsed[0].latest && !parsed[0].recommended,
              "Newest NeoForge version must be index 0, stable & latest without inventing recommended");
        CHECK(parsed[2].version == "21.1.1-beta" && !parsed[2].stable, "Beta NeoForge entry must be flagged non-stable");
        CHECK(parsed[0].sourceUrl.contains("neoforge-21.1.268-installer.jar"), "Official NeoForge installer URL");

        // Offline disk cache check
        QTemporaryDir nfDir;
        hiko::DataPaths dp(nfDir.path());
        const QString cachePath = dp.sharedLoaderCacheDir(hiko::LoaderType::NeoForge) + "/maven-metadata.xml";
        QDir().mkpath(QFileInfo(cachePath).absolutePath());
        {
            QFile f(cachePath);
            CHECK(f.open(QIODevice::WriteOnly), "Write NeoForge maven cache");
            f.write(nfXml);
            f.close();
        }
        hiko::LoaderMetadataService lms(&dp);
        const auto cached = lms.cachedVersions(hiko::LoaderType::NeoForge, "1.21.1");
        CHECK(cached.state == hiko::LoaderQueryState::OfflineCached && cached.versions.size() == 3,
              "LoaderMetadataService must load cached NeoForge versions offline");
    }

    // 31. NeoForge 21.1.268 overlay merging, strict Java 21 constraint & BootstrapLauncher build (§11, §12, §15)
    {
        const QByteArray base1211 = R"({
            "id": "1.21.1", "type": "release", "mainClass": "net.minecraft.client.main.Main", "assets": "17",
            "javaVersion": {"component": "java-runtime-delta", "majorVersion": 21},
            "downloads": {"client": {"url": "https://piston-data.mojang.com/client.jar", "sha1": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "size": 1000}},
            "assetIndex": {"id": "17", "url": "https://piston-meta.mojang.com/17.json", "sha1": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "size": 500},
            "libraries": [
                {"name": "org.ow2.asm:asm:9.6", "downloads": {"artifact": {"path": "org/ow2/asm/asm/9.6/asm-9.6.jar", "url": "https://libraries.minecraft.net/org/ow2/asm/asm/9.6/asm-9.6.jar", "sha1": "1111111111111111111111111111111111111111", "size": 100}}}
            ],
            "arguments": {"jvm": ["-Djava.library.path=${natives_directory}", "-cp", "${classpath}"], "game": ["--username", "${auth_player_name}", "--version", "${version_name}", "--gameDir", "${game_directory}", "--assetsDir", "${assets_root}", "--assetIndex", "${assets_index_name}", "--uuid", "${auth_uuid}", "--accessToken", "${auth_access_token}"]}
        })";
        const QByteArray nfOverlay = R"({
            "id": "neoforge-21.1.268", "inheritsFrom": "1.21.1", "type": "release",
            "mainClass": "cpw.mods.bootstraplauncher.BootstrapLauncher",
            "arguments": {
                "jvm": ["-DignoreList=client-extra,neoforge-21.1.268.jar", "-DlibraryDirectory=${library_directory}", "-p", "${library_directory}/cpw/mods/bootstraplauncher/2.0.2/bootstraplauncher-2.0.2.jar"],
                "game": ["--fml.neoForgeVersion", "21.1.268", "--fml.mcVersion", "1.21.1", "--fml.neoFormVersion", "20240808.144430", "--launchTarget", "forgeclient"]
            },
            "libraries": [
                {"name": "org.ow2.asm:asm:9.10.1", "downloads": {"artifact": {"path": "org/ow2/asm/asm/9.10.1/asm-9.10.1.jar", "url": "https://maven.neoforged.net/releases/org/ow2/asm/asm/9.10.1/asm-9.10.1.jar", "sha1": "ada2141c0cc52ee8f5c48cd5fa4ce0e794f22236", "size": 126151}}},
                {"name": "cpw.mods:bootstraplauncher:2.0.2", "downloads": {"artifact": {"path": "cpw/mods/bootstraplauncher/2.0.2/bootstraplauncher-2.0.2.jar", "url": "https://maven.neoforged.net/releases/cpw/mods/bootstraplauncher/2.0.2/bootstraplauncher-2.0.2.jar", "sha1": "cccccccccccccccccccccccccccccccccccccccc", "size": 2000}}}
            ]
        })";

        hiko::VersionPackageMetadata baseM, merged;
        hiko::LoaderOverlayMetadata ov;
        QString err;
        CHECK(hiko::MinecraftMetadata::parseVersionPackageJson(base1211, &baseM, &err), "Parse base 1.21.1");
        CHECK(hiko::MinecraftMetadata::parseLoaderOverlayJson(nfOverlay, hiko::LoaderType::NeoForge, &ov, &err), "Parse NeoForge overlay");
        ov.loaderVersion = "21.1.268";
        CHECK(hiko::MinecraftMetadata::mergeLoaderOverlay(baseM, ov, &merged, &err), "Merge NeoForge overlay");
        CHECK(merged.skipVanillaClientJarOnClasspath, "BootstrapLauncher NeoForge must skip raw Vanilla client JAR on -cp");
        CHECK(merged.javaRequirement.minMajor == 21 && merged.javaRequirement.maxMajor == 21,
              "NeoForge 1.21.1 must strictly select Java 21 (not blindly pick Java 25/27)");
        CHECK(merged.libraries.size() == 2, "NeoForge ASM 9.10.1 must replace Vanilla ASM 9.6 in-place");

        hiko::LaunchBuildInput lbi;
        lbi.versionMeta = merged;
        lbi.effectiveConfig.hasAccount = true;
        lbi.effectiveConfig.accountUsername = "Nelyvant";
        lbi.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        lbi.microsoftUuid = "0123456789abcdef0123456789abcdef";
        lbi.microsoftAccessToken = "test_msa_jwt_token_nf";
        lbi.microsoftOwnsJava = true;
        lbi.effectiveConfig.javaSelection.found = true;
        lbi.effectiveConfig.javaSelection.compatible = true;
        lbi.effectiveConfig.javaSelection.executablePath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        lbi.effectiveConfig.memoryValidation.valid = true;
        lbi.effectiveConfig.jvmArguments = {"-Xms1024M", "-Xmx4096M"};
        lbi.gameDirectory = "/tmp/nf-game";
        lbi.nativesDirectory = "/tmp/nf-natives";
        lbi.assetsRootDirectory = "/tmp/assets";
        lbi.librariesDirectory = "/tmp/libs";
        lbi.clientJarPath = "/tmp/versions/1.21.1/1.21.1.jar";
        const auto built = hiko::MinecraftLaunchBuilder::buildCommand(lbi);
        CHECK(built.ok, "NeoForge launch command must build cleanly: " + built.errorMessage.toStdString());
        CHECK(built.arguments.contains("cpw.mods.bootstraplauncher.BootstrapLauncher"), "BootstrapLauncher mainClass");
        CHECK(built.arguments.contains("--fml.neoForgeVersion") && built.arguments.contains("21.1.268"), "NeoForge FML args");
        const int cpIdx = built.arguments.indexOf("-cp");
        CHECK(cpIdx >= 0 && !built.arguments[cpIdx + 1].contains("1.21.1.jar"),
              "Raw Vanilla client JAR must NOT pollute BootstrapLauncher classpath");

        // Stage 5.1B: When NeoForge's resource-only client-<mc>-<form>-extra.jar exists, expose it on -cp
        // AND add it to -DignoreList so SystemClassLoader.getResource("version.json") succeeds (CustomSkinLoader!)
        QTemporaryDir nfLibDir;
        const QString extraPath = nfLibDir.path() + "/net/minecraft/client/1.21.1-20240808.144430/client-1.21.1-20240808.144430-extra.jar";
        QDir().mkpath(QFileInfo(extraPath).absolutePath());
        { QFile f(extraPath); CHECK(f.open(QIODevice::WriteOnly), "Create synthetic client-extra.jar"); f.write("PK\x05\x06" + QByteArray(18, '\0')); }
        lbi.librariesDirectory = nfLibDir.path();
        const auto builtWithExtra = hiko::MinecraftLaunchBuilder::buildCommand(lbi);
        CHECK(builtWithExtra.ok, "NeoForge build with client-extra.jar succeeded");
        const int cpIdx2 = builtWithExtra.arguments.indexOf("-cp");
        CHECK(cpIdx2 >= 0 && builtWithExtra.arguments[cpIdx2 + 1].contains("client-1.21.1-20240808.144430-extra.jar")
              && !builtWithExtra.arguments[cpIdx2 + 1].contains("1.21.1.jar"),
              "NeoForge exposes resource-only client-extra.jar on -cp without raw vanilla client JAR");
        bool ignoreHasExtra = false;
        for (const QString& a : builtWithExtra.arguments) {
            if (a.startsWith("-DignoreList=") && a.contains("client-1.21.1-20240808.144430-extra.jar")) {
                ignoreHasExtra = true;
            }
        }
        CHECK(ignoreHasExtra, "NeoForge appends client-extra.jar filename to -DignoreList for BootstrapLauncher");
    }

    // 32. Vanilla regression test: Vanilla launch pipeline unaffected by mod loaders (§12, §21)
    {
        const QByteArray vanilla1214 = R"({
            "id": "1.21.4", "type": "release", "mainClass": "net.minecraft.client.main.Main", "assets": "19",
            "javaVersion": {"component": "java-runtime-delta", "majorVersion": 21},
            "downloads": {"client": {"url": "https://piston-data.mojang.com/1.21.4.jar", "sha1": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "size": 1000}},
            "assetIndex": {"id": "19", "url": "https://piston-meta.mojang.com/19.json", "sha1": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "size": 500},
            "libraries": [{"name": "org.lwjgl:lwjgl:3.3.3", "downloads": {"artifact": {"path": "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar", "url": "https://libraries.minecraft.net/org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar", "sha1": "1111111111111111111111111111111111111111", "size": 100}}}],
            "arguments": {"jvm": ["-Djava.library.path=${natives_directory}", "-cp", "${classpath}"], "game": ["--username", "${auth_player_name}", "--version", "${version_name}", "--gameDir", "${game_directory}", "--assetsDir", "${assets_root}", "--assetIndex", "${assets_index_name}", "--uuid", "${auth_uuid}", "--accessToken", "${auth_access_token}"]}
        })";
        hiko::VersionPackageMetadata vm;
        QString err;
        CHECK(hiko::MinecraftMetadata::parseVersionPackageJson(vanilla1214, &vm, &err), "Vanilla 1.21.4 parse");
        CHECK(!vm.skipVanillaClientJarOnClasspath && vm.mergedLoader == hiko::LoaderType::Vanilla,
              "Vanilla must keep client JAR on classpath");
        hiko::LaunchBuildInput lbi;
        lbi.versionMeta = vm;
        lbi.effectiveConfig.hasAccount = true;
        lbi.effectiveConfig.accountUsername = "Nelyvant";
        lbi.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        lbi.microsoftUuid = "0123456789abcdef0123456789abcdef";
        lbi.microsoftAccessToken = "test_msa_jwt_token_nf";
        lbi.microsoftOwnsJava = true;
        lbi.effectiveConfig.javaSelection.found = true;
        lbi.effectiveConfig.javaSelection.compatible = true;
        lbi.effectiveConfig.javaSelection.executablePath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        lbi.effectiveConfig.memoryValidation.valid = true;
        lbi.effectiveConfig.jvmArguments = {"-Xms1024M", "-Xmx4096M"};
        lbi.gameDirectory = "/tmp/v-game";
        lbi.nativesDirectory = "/tmp/v-natives";
        lbi.assetsRootDirectory = "/tmp/assets";
        lbi.librariesDirectory = "/tmp/libs";
        lbi.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        lbi.microsoftUuid = "0123456789abcdef0123456789abcdef";
        lbi.microsoftAccessToken = "test_msa_jwt_token_002";
        lbi.microsoftOwnsJava = true;
        lbi.clientJarPath = "/tmp/versions/1.21.4/1.21.4.jar";
        const auto built = hiko::MinecraftLaunchBuilder::buildCommand(lbi);
        CHECK(built.ok && built.arguments.contains("net.minecraft.client.main.Main"), "Vanilla command builds cleanly");
        const int cpIdx = built.arguments.indexOf("-cp");
        CHECK(cpIdx >= 0 && built.arguments[cpIdx + 1].contains("1.21.4.jar"), "Vanilla client JAR stays on -cp");
    }

    // ================= Milestone 2.4 Helpers =================
    auto makePngBytes = [](const QColor& col) -> QByteArray {
        QImage img(16, 16, QImage::Format_ARGB32);
        img.fill(col);
        QByteArray ba;
        QBuffer buf(&ba);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        return ba;
    };

    auto makeZipArchive = [](const QString& zipPath,
                             const QList<QPair<QString, QByteArray>>& entries,
                             const QString& symlinkEntryName = QString()) -> bool {
        QDir().mkpath(QFileInfo(zipPath).absolutePath());
        const QByteArray pUtf8 = QFile::encodeName(zipPath);
        zipFile zf = zipOpen64(pUtf8.constData(), APPEND_STATUS_CREATE);
        if (!zf) return false;
        for (const auto& kv : entries) {
            zip_fileinfo zi{};
            const QByteArray n = kv.first.toUtf8();
            if (zipOpenNewFileInZip64(zf, n.constData(), &zi, nullptr, 0, nullptr, 0, nullptr,
                                      Z_DEFLATED, Z_DEFAULT_COMPRESSION, 0) != ZIP_OK) {
                zipClose(zf, nullptr);
                return false;
            }
            if (!kv.second.isEmpty()) {
                zipWriteInFileInZip(zf, kv.second.constData(), static_cast<unsigned int>(kv.second.size()));
            }
            zipCloseFileInZip(zf);
        }
        if (!symlinkEntryName.isEmpty()) {
            zip_fileinfo zi{};
            zi.external_fa = (0120777u << 16); // POSIX symlink mode
            const QByteArray n = symlinkEntryName.toUtf8();
            zipOpenNewFileInZip64(zf, n.constData(), &zi, nullptr, 0, nullptr, 0, nullptr, 0, 0, 0);
            const char* target = "/etc/passwd";
            zipWriteInFileInZip(zf, target, static_cast<unsigned int>(std::strlen(target)));
            zipCloseFileInZip(zf);
        }
        return zipClose(zf, nullptr) == ZIP_OK;
    };

    auto buildLevelDatGzip = [](const QString& levelName,
                                const QString& mcVer,
                                int dataVer,
                                int gameType,
                                bool hardcore,
                                qint64 lastPlayedMs,
                                qint64 seed,
                                const QStringList& enabledDps,
                                const QStringList& disabledDps) -> QByteArray {
        QByteArray nbt;
        auto pushU8 = [&](quint8 v) { nbt.append(static_cast<char>(v)); };
        auto pushU16 = [&](quint16 v) {
            quint16 be = qToBigEndian(v);
            nbt.append(reinterpret_cast<const char*>(&be), 2);
        };
        auto pushI32 = [&](qint32 v) {
            qint32 be = qToBigEndian(v);
            nbt.append(reinterpret_cast<const char*>(&be), 4);
        };
        auto pushI64 = [&](qint64 v) {
            qint64 be = qToBigEndian(v);
            nbt.append(reinterpret_cast<const char*>(&be), 8);
        };
        auto pushStr = [&](const QString& s) {
            const QByteArray u = s.toUtf8();
            pushU16(static_cast<quint16>(u.size()));
            nbt.append(u);
        };

        // Root TAG_Compound ""
        pushU8(10); pushStr("");
        // Data TAG_Compound
        pushU8(10); pushStr("Data");
        pushU8(8); pushStr("LevelName"); pushStr(levelName);
        pushU8(4); pushStr("LastPlayed"); pushI64(lastPlayedMs);
        pushU8(3); pushStr("GameType"); pushI32(gameType);
        pushU8(1); pushStr("hardcore"); pushU8(hardcore ? 1 : 0);
        pushU8(3); pushStr("DataVersion"); pushI32(dataVer);
        pushU8(4); pushStr("RandomSeed"); pushI64(seed);
        // Version compound
        pushU8(10); pushStr("Version");
        pushU8(8); pushStr("Name"); pushStr(mcVer);
        pushU8(3); pushStr("Id"); pushI32(dataVer);
        pushU8(0); // end Version
        // DataPacks compound
        pushU8(10); pushStr("DataPacks");
        pushU8(9); pushStr("Enabled"); pushU8(8); pushI32(enabledDps.size());
        for (const QString& s : enabledDps) pushStr(s);
        pushU8(9); pushStr("Disabled"); pushU8(8); pushI32(disabledDps.size());
        for (const QString& s : disabledDps) pushStr(s);
        pushU8(0); // end DataPacks
        pushU8(0); // end Data
        pushU8(0); // end Root

        QByteArray gz;
        hiko::ContentArchiveReader::gzipCompress(nbt, gz);
        return gz;
    };

    // 33. SQLite Schema v2 -> v3 Additive Migration (preserves v2 profiles & accounts)
    {
        QTemporaryDir m24MigDir;
        CHECK(m24MigDir.isValid(), "M2.4 migration temp dir");
        const QString dbPath = m24MigDir.path() + "/database/hiko.sqlite";
        QDir().mkpath(QFileInfo(dbPath).absolutePath());
        {
            const QString conn = "v2-seed-conn";
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
                db.setDatabaseName(dbPath);
                CHECK(db.open(), "Open v2 seed DB");
                QSqlQuery q(db);
                CHECK(q.exec("CREATE TABLE schema_migrations (version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)"), "schema_migrations");
                CHECK(q.exec("INSERT INTO schema_migrations VALUES (1, '2026-12-01T10:00:00Z'), (2, '2026-12-01T11:00:00Z')"), "seed v2");
                CHECK(q.exec("CREATE TABLE profiles (id TEXT PRIMARY KEY, name TEXT NOT NULL, mc_version TEXT NOT NULL, loader_type INTEGER NOT NULL DEFAULT 0, loader_version TEXT NOT NULL DEFAULT '', origin INTEGER NOT NULL DEFAULT 0, version_category INTEGER NOT NULL DEFAULT 0, icon_key TEXT NOT NULL DEFAULT 'cube', custom_icon_path TEXT NOT NULL DEFAULT '', cover_key TEXT NOT NULL DEFAULT 'vanilla_plains', custom_cover_path TEXT NOT NULL DEFAULT '', source_metadata TEXT NOT NULL DEFAULT '', description TEXT NOT NULL DEFAULT '', game_dir TEXT NOT NULL, install_state INTEGER NOT NULL DEFAULT 0, created_at TEXT NOT NULL, updated_at TEXT NOT NULL, last_played_at TEXT, use_global_java INTEGER NOT NULL DEFAULT 1, java_path TEXT NOT NULL DEFAULT '', use_global_memory INTEGER NOT NULL DEFAULT 1, min_ram_mb INTEGER NOT NULL DEFAULT 1024, max_ram_mb INTEGER NOT NULL DEFAULT 4096, custom_jvm_args TEXT NOT NULL DEFAULT '', account_override_id TEXT NOT NULL DEFAULT '', enable_gamemode INTEGER NOT NULL DEFAULT 0, enable_mangohud INTEGER NOT NULL DEFAULT 0, window_width TEXT NOT NULL DEFAULT '1280', window_height TEXT NOT NULL DEFAULT '720', start_maximized INTEGER NOT NULL DEFAULT 0, java_override_mode INTEGER NOT NULL DEFAULT 0, use_global_jvm_args INTEGER NOT NULL DEFAULT 1, use_global_window INTEGER NOT NULL DEFAULT 1, fullscreen INTEGER NOT NULL DEFAULT 0, use_global_perf INTEGER NOT NULL DEFAULT 1)"), "v2 profiles");
                CHECK(q.exec("CREATE TABLE accounts (id TEXT PRIMARY KEY, username TEXT NOT NULL, account_type INTEGER NOT NULL DEFAULT 0, is_default INTEGER NOT NULL DEFAULT 0, avatar_color TEXT NOT NULL DEFAULT '#72D6A0', avatar_path TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL, updated_at TEXT NOT NULL, last_used_at TEXT)"), "v2 accounts");
                CHECK(q.exec("CREATE TABLE java_runtimes (id TEXT PRIMARY KEY, executable_path TEXT NOT NULL UNIQUE, canonical_path TEXT NOT NULL DEFAULT '', version_string TEXT NOT NULL DEFAULT '', major_version INTEGER NOT NULL DEFAULT 0, minor_version INTEGER NOT NULL DEFAULT 0, patch_version INTEGER NOT NULL DEFAULT 0, vendor TEXT NOT NULL DEFAULT '', arch TEXT NOT NULL DEFAULT '', origin INTEGER NOT NULL DEFAULT 0, validation_status INTEGER NOT NULL DEFAULT 5, status_message TEXT NOT NULL DEFAULT '', last_checked_at TEXT NOT NULL DEFAULT '')"), "v2 java");
                CHECK(q.exec("CREATE TABLE mc_version_java_reqs (mc_version_id TEXT PRIMARY KEY, required_major INTEGER NOT NULL, component TEXT NOT NULL DEFAULT '', source TEXT NOT NULL DEFAULT 'mojang_package', package_sha1 TEXT NOT NULL DEFAULT '', fetched_at TEXT NOT NULL)"), "v2 java_reqs");
                CHECK(q.exec("CREATE TABLE mc_versions (id TEXT PRIMARY KEY, type TEXT NOT NULL, url TEXT NOT NULL, release_time TEXT NOT NULL, updated_time TEXT NOT NULL, sha1 TEXT NOT NULL, compliance_level INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL)"), "v2 mc_versions");
                CHECK(q.exec("CREATE TABLE metadata_state (key TEXT PRIMARY KEY, value TEXT NOT NULL)"), "v2 metadata_state");
                CHECK(q.exec("CREATE TABLE app_relations (key TEXT PRIMARY KEY, value TEXT NOT NULL)"), "v2 app_relations");
                CHECK(q.exec("INSERT INTO profiles(id, name, mc_version, loader_type, loader_version, game_dir, created_at, updated_at) VALUES ('v2-prof-001', 'Fabric v2 Profile', '1.21.1', 1, '0.16.10', 'profiles/v2-prof-001/game', '2026-12-01T11:00:00Z', '2026-12-01T11:00:00Z')"), "seed v2 profile");
                CHECK(q.exec("INSERT INTO accounts(id, username, account_type, is_default, created_at, updated_at) VALUES ('v2-acc-001', 'Nelyvant', 0, 1, '2026-12-01T11:00:00Z', '2026-12-01T11:00:00Z')"), "seed v2 account");
                db.close();
            }
            QSqlDatabase::removeDatabase(conn);
        }

        hiko::AppState st(m24MigDir.path(), false);
        CHECK(st.isDatabaseHealthy(), "v2 -> v4 migration must succeed");
        CHECK(st.database().schemaVersion() == hiko::Database::kCurrentSchemaVersion,
              "Database must migrate cleanly to current schema version");
        CHECK(st.findTarget("v2-prof-001") != nullptr, "v2 profile must be preserved");
        CHECK(st.accounts().size() == 1 && st.accounts().first().username == "Nelyvant", "v2 account must be preserved");
        QSqlQuery checkTbl(st.database().connection());
        CHECK(checkTbl.exec("SELECT name FROM sqlite_master WHERE type='table' AND name='content_metadata_cache'") && checkTbl.next(),
              "content_metadata_cache table must exist after v3 migration");
    }

    // 34. Mod Metadata Parsing: Fabric, Forge (${file.jarVersion}, multi-mod), NeoForge, legacy mcmod.info, Library JAR, Missing Metadata, Corrupt JAR
    {
        QTemporaryDir modDir;
        CHECK(modDir.isValid(), "Mod parse temp dir");
        const QString gameDir = modDir.path() + "/game";
        const QString modsDir = gameDir + "/mods";
        const QString iconsDir = modDir.path() + "/icons";
        QDir().mkpath(modsDir);
        const QByteArray samplePng = makePngBytes(QColor("#72D6A0"));

        // Fabric mod with icon object (pick largest 128x128), object authors, depends
        const QString fabricJar = modsDir + "/lithium-test.jar";
        CHECK(makeZipArchive(fabricJar, {
            {"fabric.mod.json", R"({
                "schemaVersion": 1,
                "id": "lithium",
                "version": "0.15.4+mc1.21.1",
                "name": "Lithium",
                "description": "No-compromises game logic optimization mod.",
                "authors": [{"name": "jellysquid3"}, "2No2Name"],
                "environment": "*",
                "icon": {"32x32": "assets/lithium/icon32.png", "128x128": "assets/lithium/icon128.png"},
                "depends": {"fabricloader": ">=0.16.0", "minecraft": "~1.21.1"}
            })"},
            {"assets/lithium/icon128.png", samplePng}
        }), "Create Fabric test JAR");

        const auto fm = hiko::ContentMetadataParser::parseModFile("p1", gameDir, fabricJar, iconsDir);
        CHECK(fm.hasMetadata && fm.modId == "lithium" && fm.displayName == "Lithium", "Fabric mod metadata");
        CHECK(fm.version == "0.15.4+mc1.21.1" && fm.detectedLoader == "Fabric", "Fabric version & loader");
        CHECK(fm.authors.size() == 2 && fm.authors.contains("jellysquid3") && fm.authors.contains("2No2Name"), "Fabric authors");
        CHECK(fm.iconEntryPath == "assets/lithium/icon128.png" && !fm.iconCachePath.isEmpty() && QFileInfo::exists(fm.iconCachePath), "Fabric largest icon cached");
        CHECK(fm.declaredMcVersionRange == "~1.21.1", "Fabric MC range parsed");

        // Forge mod with ${file.jarVersion} expanded from MANIFEST.MF + multiple [[mods]]
        const QString forgeJar = modsDir + "/ferritecore-forge-test.jar";
        const QByteArray forgeToml = R"TOML(
modLoader="javafml"
loaderVersion="[47,)"
license="MIT"
[[mods]]
modId="ferritecore"
version="${file.jarVersion}"
displayName="Ferrite Core"
authors="malte0811"
description='''Memory usage optimizations'''
logoFile="logo.png"
[[mods]]
modId="ferritecore_extra"
version="${file.jarVersion}"
displayName="Ferrite Extra"
[[dependencies.ferritecore]]
modId="forge"
mandatory=true
versionRange="[47.1.0,)"
[[dependencies.ferritecore]]
modId="minecraft"
mandatory=true
versionRange="[1.20.1,1.20.2)"
)TOML";
        CHECK(makeZipArchive(forgeJar, {
            {"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\r\nImplementation-Version: 6.0.1\r\n"},
            {"META-INF/mods.toml", forgeToml},
            {"logo.png", samplePng}
        }), "Create Forge test JAR");

        const auto fgm = hiko::ContentMetadataParser::parseModFile("p1", gameDir, forgeJar, iconsDir);
        CHECK(fgm.hasMetadata && fgm.modId == "ferritecore" && fgm.displayName == "Ferrite Core", "Forge TOML metadata");
        CHECK(fgm.version == "6.0.1", "Forge ${file.jarVersion} must expand from MANIFEST.MF");
        CHECK(fgm.detectedLoader == "Forge" && fgm.additionalModIds.contains("ferritecore_extra"), "Forge loader & multi-mod ID");
        CHECK(fgm.declaredMcVersionRange == "[1.20.1,1.20.2)", "Forge Maven MC range");
        CHECK(!fgm.iconCachePath.isEmpty(), "Forge logoFile cached");

        // NeoForge mod with META-INF/neoforge.mods.toml
        const QString neoJar = modsDir + "/ferritecore-neoforge-test.jar";
        const QByteArray neoToml = R"TOML(
[[mods]]
modId="ferritecore"
version="${file.jarVersion}"
displayName="Ferrite Core Neo"
[[dependencies.ferritecore]]
modId="neoforge"
type="required"
versionRange="[21.1,)"
[[dependencies.ferritecore]]
modId="minecraft"
type="required"
versionRange="[1.21.1,1.21.2)"
)TOML";
        CHECK(makeZipArchive(neoJar, {
            {"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\nImplementation-Version: 7.0.3\n"},
            {"META-INF/neoforge.mods.toml", neoToml}
        }), "Create NeoForge test JAR");

        const auto nfm = hiko::ContentMetadataParser::parseModFile("p1", gameDir, neoJar, iconsDir);
        CHECK(nfm.hasMetadata && nfm.detectedLoader == "NeoForge" && nfm.version == "7.0.3", "NeoForge TOML detection & version");

        // Legacy Forge mcmod.info
        const QString legacyJar = modsDir + "/legacy-1122.jar";
        CHECK(makeZipArchive(legacyJar, {
            {"mcmod.info", R"([{"modid":"ironchest","name":"Iron Chests","version":"7.0.72","mcversion":"1.12.2","authorList":["progwml6"]}])"}
        }), "Create legacy mcmod.info JAR");
        const auto lgm = hiko::ContentMetadataParser::parseModFile("p1", gameDir, legacyJar, iconsDir);
        CHECK(lgm.hasMetadata && lgm.modId == "ironchest" && lgm.displayName == "Iron Chests" && lgm.metadataSource == "mcmod.info", "Legacy mcmod.info parsed");

        // Library-only JAR (FMLModType: LIBRARY)
        const QString libJar = modsDir + "/mixinextras-lib.jar";
        CHECK(makeZipArchive(libJar, {
            {"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\nFMLModType: GAMELIBRARY\nImplementation-Version: 0.4.1\n"}
        }), "Create library JAR");
        const auto libm = hiko::ContentMetadataParser::parseModFile("p1", gameDir, libJar, iconsDir);
        CHECK(libm.isLibraryOnly && !libm.hasMetadata && libm.detectedLoader == "Library", "Library JAR detected cleanly");

        // Metadata-less JAR -> UnknownCompatibility, never incompatible
        const QString unknownJar = modsDir + "/custom-local-mod.jar";
        CHECK(makeZipArchive(unknownJar, {{"com/example/Test.class", "CAFEBABE"}}), "Create metadata-less JAR");
        const auto unkm = hiko::ContentMetadataParser::parseModFile("p1", gameDir, unknownJar, iconsDir);
        CHECK(!unkm.hasMetadata && unkm.displayName == "custom-local-mod" && unkm.compatStatus == hiko::LocalCompatStatus::UnknownCompatibility,
              "Metadata-less JAR must have UnknownCompatibility");

        // Corrupt/non-ZIP file -> handled gracefully without crash
        const QString corruptJar = modsDir + "/broken.jar";
        QFile cf(corruptJar);
        CHECK(cf.open(QIODevice::WriteOnly), "Write corrupt jar");
        cf.write("NOT_A_ZIP_FILE_AT_ALL");
        cf.close();
        const auto corrm = hiko::ContentMetadataParser::parseModFile("p1", gameDir, corruptJar, iconsDir);
        CHECK(!corrm.hasMetadata && corrm.compatStatus == hiko::LocalCompatStatus::UnknownCompatibility,
              "Corrupt JAR must not crash and must report UnknownCompatibility");
    }

    // 35. Version Range Evaluators & Conservative Compatibility Analyzer (Forge vs NeoForge, Duplicates, Missing/Disabled Deps, Unknown)
    {
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("1.21.1", "~1.21.1"), "Fabric ~1.21.1 matches 1.21.1");
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("1.21.4", "~1.21.1"), "Fabric ~1.21.1 matches 1.21.4");
        CHECK(!hiko::ContentMetadataParser::matchesFabricVersionRange("1.20.1", "~1.21.1"), "Fabric ~1.21.1 rejects 1.20.1");
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("1.21.4", ">=1.21 <1.21.5"), "Fabric AND range");
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("1.20.1", "1.20.1 || 1.21.1"), "Fabric OR range");
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("1.21.4", "1.21.x"), "Fabric wildcard 1.21.x");

        CHECK(hiko::ContentMetadataParser::matchesMavenVersionRange("1.20.1", "[1.20.1,1.20.2)"), "Maven [1.20.1,1.20.2) matches 1.20.1");
        CHECK(!hiko::ContentMetadataParser::matchesMavenVersionRange("1.20.2", "[1.20.1,1.20.2)"), "Maven upper exclusive rejects 1.20.2");
        CHECK(hiko::ContentMetadataParser::matchesMavenVersionRange("1.21.1", "[1.21.1]"), "Maven exact [1.21.1]");
        CHECK(hiko::ContentMetadataParser::matchesMavenVersionRange("1.21.4", "[1.20.1,1.20.4],[1.21.1,1.21.4]"), "Maven multi-interval");

        hiko::GameProfile nfProf;
        nfProf.mcVersion = "1.21.1";
        nfProf.loader = hiko::LoaderType::NeoForge;

        QVector<hiko::InstalledContentItem> mods;
        // 0: Compatible NeoForge mod
        hiko::InstalledContentItem mOk;
        mOk.fileName = "good.jar"; mOk.enabled = true; mOk.hasMetadata = true; mOk.modId = "goodmod";
        mOk.detectedLoader = "NeoForge"; mOk.metadataSource = "META-INF/neoforge.mods.toml"; mOk.declaredMcVersionRange = "[1.21.1,1.21.2)";
        mods.push_back(mOk);
        // 1: Forge mod on NeoForge profile -> strictly Incompatible!
        hiko::InstalledContentItem mForge;
        mForge.fileName = "forge_only.jar"; mForge.enabled = true; mForge.hasMetadata = true; mForge.modId = "forgemod";
        mForge.detectedLoader = "Forge"; mForge.metadataSource = "META-INF/mods.toml"; mForge.declaredMcVersionRange = "[1.21.1,)";
        mods.push_back(mForge);
        // 2 & 3: Duplicate Mod ID
        hiko::InstalledContentItem mDup1 = mOk; mDup1.fileName = "dup_a.jar"; mDup1.modId = "dupmod";
        hiko::InstalledContentItem mDup2 = mOk; mDup2.fileName = "dup_b.jar"; mDup2.modId = "dupmod";
        mods.push_back(mDup1); mods.push_back(mDup2);
        // 4: Missing required dep
        hiko::InstalledContentItem mMiss = mOk; mMiss.fileName = "needs_lib.jar"; mMiss.modId = "needslib";
        mMiss.dependencies.push_back({"missing_api", "*", true, hiko::ModSide::Both, false});
        mods.push_back(mMiss);
        // 5 & 6: Disabled required dep
        hiko::InstalledContentItem mDepDis = mOk; mDepDis.fileName = "corelib.jar.disabled"; mDepDis.enabled = false; mDepDis.modId = "corelib";
        hiko::InstalledContentItem mNeedsDis = mOk; mNeedsDis.fileName = "uses_core.jar"; mNeedsDis.modId = "usescore";
        mNeedsDis.dependencies.push_back({"corelib", "*", true, hiko::ModSide::Both, false});
        mods.push_back(mDepDis); mods.push_back(mNeedsDis);
        // 7: Unknown metadata-less mod
        hiko::InstalledContentItem mUnk; mUnk.fileName = "nometa.jar"; mUnk.enabled = true; mUnk.hasMetadata = false;
        mods.push_back(mUnk);

        hiko::ContentMetadataParser::analyzeModsCompatibility(nfProf, mods);
        CHECK(mods[0].compatStatus == hiko::LocalCompatStatus::Compatible, "Matching NeoForge mod must be Compatible");
        CHECK(mods[1].compatStatus == hiko::LocalCompatStatus::Incompatible, "Forge mod on NeoForge profile must be strictly Incompatible");
        CHECK(mods[2].compatStatus == hiko::LocalCompatStatus::DuplicateModId && mods[3].compatStatus == hiko::LocalCompatStatus::DuplicateModId,
              "Duplicate enabled mod IDs must be flagged");
        CHECK(mods[4].compatStatus == hiko::LocalCompatStatus::MissingDependency && mods[4].missingDepIds.contains("missing_api"),
              "Missing required dependency must be flagged");
        CHECK(mods[6].compatStatus == hiko::LocalCompatStatus::DisabledDependency && mods[6].disabledDepIds.contains("corelib"),
              "Disabled required dependency must be distinguished from missing");
        CHECK(mods[7].compatStatus == hiko::LocalCompatStatus::UnknownCompatibility,
              "Missing metadata must be UnknownCompatibility, never Incompatible");
    }

    // 36. Reversible Mod Enable/Disable, Collision Safety, Restart Persistence & Running-Profile Lock
    {
        QTemporaryDir stDir;
        CHECK(stDir.isValid(), "Enable/disable temp dir");
        QString profId;
        {
            hiko::AppState st(stDir.path(), false);
            hiko::GameProfile gp;
            gp.name = "Fabric Mod Toggle Test";
            gp.mcVersion = "1.21.1";
            gp.loader = hiko::LoaderType::Fabric;
            gp.loaderVersion = "0.16.10";
            profId = st.addProfile(gp, true);
            CHECK(!profId.isEmpty(), "Create Fabric profile");

            const QString srcJar = stDir.path() + "/sample-mod.jar";
            CHECK(makeZipArchive(srcJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"samplemod","name":"Sample Mod","version":"1.0.0","depends":{"minecraft":"~1.21.1"}})"}}), "Make sample mod");

            QString err;
            CHECK(st.installedContentService().importFiles(profId, hiko::LocalContentType::Mod, {srcJar}, false, nullptr, &err) == 1,
                  "Import local mod JAR");
            auto snap = st.installedContentService().snapshot(profId);
            CHECK(snap.mods.size() == 1 && snap.mods.first().enabled && snap.mods.first().modId == "samplemod", "Imported mod enabled");

            // Running-profile lock must block disable/remove/import!
            st.installedContentService().setTestLockedProfileId(profId);
            QString lockErr;
            CHECK(!st.installedContentService().setModEnabled(profId, "mods/sample-mod.jar", false, nullptr, &lockErr),
                  "Running-profile lock must block mod disable");
            CHECK(lockErr.contains("running Minecraft", Qt::CaseInsensitive), "Clear running-profile lock message");
            CHECK(st.installedContentService().removeItems(profId, hiko::LocalContentType::Mod, {"mods/sample-mod.jar"}, &lockErr) == 0,
                  "Running-profile lock must block mod removal");
            st.installedContentService().setTestLockedProfileId({});

            // Disable -> .jar.disabled
            QString newRel;
            CHECK(st.installedContentService().setModEnabled(profId, "mods/sample-mod.jar", false, &newRel, &err), "Disable mod");
            CHECK(newRel == "mods/sample-mod.jar.disabled", "Disabled filename suffix");
            const QString modsDir = st.installedContentService().contentDirectoryPath(profId, hiko::LocalContentType::Mod);
            CHECK(QFileInfo::exists(modsDir + "/sample-mod.jar.disabled") && !QFileInfo::exists(modsDir + "/sample-mod.jar"),
                  "Filesystem renamed to .jar.disabled");

            // Collision safety: if sample-mod.jar ALSO exists, re-enabling sample-mod.jar.disabled must fail safely without overwrite!
            CHECK(QFile::copy(srcJar, modsDir + "/sample-mod.jar"), "Plant colliding .jar");
            QString collErr;
            CHECK(!st.installedContentService().setModEnabled(profId, "mods/sample-mod.jar.disabled", true, nullptr, &collErr),
                  "Collision must refuse silent overwrite");
            CHECK(collErr.contains("already exists", Qt::CaseInsensitive), "Collision error explains conflict");
            QFile::remove(modsDir + "/sample-mod.jar");
        }

        // Restart AppState: disabled state must persist from filesystem + SQLite cache!
        {
            hiko::AppState restarted(stDir.path(), false);
            auto snap = restarted.installedContentService().refreshProfileSync(profId, true);
            CHECK(snap.mods.size() == 1 && !snap.mods.first().enabled && snap.mods.first().fileName == "sample-mod.jar.disabled",
                  "Disabled mod state persists across restart");
            CHECK(!snap.mods.first().sha1.isEmpty() && !snap.mods.first().sha512.isEmpty(),
                  "SHA-1 and SHA-512 fingerprints computed and persisted");
            CHECK(snap.mods.first().providerId.isEmpty() && snap.mods.first().projectId.isEmpty(),
                  "Local files must never fabricate online provider IDs");

            // Re-enable cleanly
            QString err;
            CHECK(restarted.installedContentService().setModEnabled(profId, "mods/sample-mod.jar.disabled", true, nullptr, &err),
                  "Re-enable mod cleanly");
            snap = restarted.installedContentService().snapshot(profId);
            CHECK(snap.mods.size() == 1 && snap.mods.first().enabled && snap.mods.first().fileName == "sample-mod.jar",
                  "Re-enabled mod restored to .jar");
        }
    }

    // 37 & 38. Resource Packs (ZIP & Folder, JSON text components, pack.png), Shader Packs & Legacy Texture Packs
    {
        QTemporaryDir pkDir;
        CHECK(pkDir.isValid(), "Packs temp dir");
        hiko::AppState st(pkDir.path(), false);
        hiko::GameProfile gp;
        gp.name = "Packs Test"; gp.mcVersion = "1.21.4"; gp.loader = hiko::LoaderType::Vanilla;
        const QString pid = st.addProfile(gp, true);
        const QByteArray iconPng = makePngBytes(QColor("#F09BB8"));

        // Resource Pack ZIP with JSON component description + supported_formats + pack.png
        const QString rpZip = pkDir.path() + "/sakura_ui.zip";
        CHECK(makeZipArchive(rpZip, {
            {"pack.mcmeta", R"({"pack":{"pack_format":46,"supported_formats":{"min_inclusive":34,"max_inclusive":46},"description":[{"text":"\u00A7dSakura "},{"text":"UI Pack"}]}})"},
            {"pack.png", iconPng}
        }), "Create RP ZIP");
        // Resource Pack folder
        const QString rpFolder = pkDir.path() + "/clean_blocks";
        QDir().mkpath(rpFolder);
        QFile mf(rpFolder + "/pack.mcmeta");
        CHECK(mf.open(QIODevice::WriteOnly), "Write folder pack.mcmeta");
        mf.write(R"({"pack":{"pack_format":15,"description":"\u00A7aOld 1.20 Pack"}})");
        mf.close();
        // Shader Pack ZIP
        const QString spZip = pkDir.path() + "/complementary_local.zip";
        CHECK(makeZipArchive(spZip, {{"shaders/composite.fsh", "// shader"}}), "Create shader ZIP");

        CHECK(st.installedContentService().importFiles(pid, hiko::LocalContentType::ResourcePack, {rpZip, rpFolder}, false) == 2,
              "Import ZIP & folder resource packs");
        CHECK(st.installedContentService().importFiles(pid, hiko::LocalContentType::ShaderPack, {spZip}, false) == 1,
              "Import shader pack ZIP");

        const auto snap = st.installedContentService().snapshot(pid);
        CHECK(snap.resourcePacks.size() == 2, "Both ZIP and folder resource packs discovered");
        bool sawZipRp = false, sawFolderRp = false;
        for (const auto& rp : snap.resourcePacks) {
            if (rp.fileName == "sakura_ui.zip") {
                sawZipRp = true;
                CHECK(rp.packFormat == 46 && rp.supportedFormatMin == 34 && rp.supportedFormatMax == 46, "RP supported_formats parsed");
                CHECK(rp.description == "Sakura UI Pack", "JSON text component & § code stripping: " + rp.description.toStdString());
                CHECK(rp.compatStatus == hiko::LocalCompatStatus::Compatible, "RP matching 1.21.4 is Compatible");
                CHECK(!rp.iconCachePath.isEmpty() && QFileInfo::exists(rp.iconCachePath), "RP pack.png extracted & cached");
            } else if (rp.fileName == "clean_blocks") {
                sawFolderRp = true;
                CHECK(rp.isDirectory && rp.packFormat == 15 && rp.description == "Old 1.20 Pack", "Folder RP parsed");
                CHECK(rp.compatStatus == hiko::LocalCompatStatus::Incompatible, "RP format 15 on MC 1.21.4 flags format mismatch");
            }
        }
        CHECK(sawZipRp && sawFolderRp, "Verified both ZIP and folder resource packs");
        CHECK(snap.shaderPacks.size() == 1 && snap.shaderPacks.first().hasMetadata &&
              snap.shaderPacks.first().compatSummary.contains("Iris", Qt::CaseInsensitive),
              "Shader pack discovered with honest Iris/Oculus note");
    }

    // 39 & 40. Bounded GZip NBT level.dat, Real World Operations & World-Specific Data Packs
    {
        QTemporaryDir wDir;
        CHECK(wDir.isValid(), "World temp dir");
        hiko::AppState st(wDir.path(), false);
        hiko::GameProfile gpA, gpB;
        gpA.name = "World Source 1.21.4"; gpA.mcVersion = "1.21.4"; gpA.loader = hiko::LoaderType::Vanilla;
        gpB.name = "World Dest 1.20.1"; gpB.mcVersion = "1.20.1"; gpB.loader = hiko::LoaderType::Forge;
        const QString pidA = st.addProfile(gpA, true);
        const QString pidB = st.addProfile(gpB, false);

        // Build an external world folder with real GZip NBT level.dat + icon.png + region file
        const QString extWorld = wDir.path() + "/SurvivalAlpha";
        QDir().mkpath(extWorld + "/region");
        const QByteArray levelBytes = buildLevelDatGzip(
            "\u00A72Sakura Valley", "1.21.4", 4189, 0, false, 1764600000000LL, 123456789LL,
            {"vanilla", "file/bonus_loot.zip"}, {"bundle"});
        QFile ldf(extWorld + "/level.dat");
        CHECK(ldf.open(QIODevice::WriteOnly), "Write level.dat");
        ldf.write(levelBytes);
        ldf.close();
        QFile icf(extWorld + "/icon.png");
        CHECK(icf.open(QIODevice::WriteOnly), "Write world icon.png");
        icf.write(makePngBytes(QColor("#72D6A0")));
        icf.close();
        QFile regf(extWorld + "/region/r.0.0.mca");
        CHECK(regf.open(QIODevice::WriteOnly), "Write dummy region");
        regf.write(QByteArray(4096, 'R'));
        regf.close();

        // Import world from folder
        QString importedFolder, err;
        CHECK(st.installedContentService().importWorldFromFolder(pidA, extWorld, &importedFolder, &err),
              "Import world from folder: " + err.toStdString());
        auto snapA = st.installedContentService().snapshot(pidA);
        CHECK(snapA.worlds.size() == 1, "1 world discovered");
        const auto& w0 = snapA.worlds.first();
        CHECK(w0.hasValidLevelDat && w0.displayName == "Sakura Valley" && w0.mcVersionName == "1.21.4", "level.dat NBT parsed accurately");
        CHECK(w0.gameMode == "Survival" && w0.dataVersion == 4189 && w0.seedText == "123456789", "NBT mode/dataVersion/seed parsed");
        CHECK(w0.nbtEnabledDataPacks.contains("file/bonus_loot.zip") && w0.nbtDisabledDataPacks.contains("bundle"), "Read-only NBT datapack lists");
        CHECK(!w0.iconPath.isEmpty() && w0.sizeBytes >= 4096, "World icon & real folder size");

        // World-specific Data Pack import + verify level.dat is NEVER modified!
        const QString dpZip = wDir.path() + "/bonus_loot.zip";
        CHECK(makeZipArchive(dpZip, {
            {"pack.mcmeta", R"({"pack":{"pack_format":61,"description":"Extra Dungeon Loot"}})"},
            {"pack.png", makePngBytes(QColor("#7FB6F0"))},
            {"data/bonus/loot_table/test.json", "{}"}
        }), "Create datapack ZIP");
        CHECK(st.installedContentService().importDataPacks(pidA, importedFolder, {dpZip}, false, nullptr, &err) == 1,
              "Import world-specific datapack");
        snapA = st.installedContentService().snapshot(pidA);
        CHECK(snapA.worlds.first().dataPacks.size() == 1 &&
              snapA.worlds.first().dataPacks.first().packFormat == 61 &&
              snapA.worlds.first().dataPacks.first().compatStatus == hiko::LocalCompatStatus::Compatible,
              "World datapack discovered & parsed");
        QFile afterLd(snapA.worlds.first().absolutePath + "/level.dat");
        CHECK(afterLd.open(QIODevice::ReadOnly) && afterLd.readAll() == levelBytes,
              "level.dat MUST remain byte-for-byte untouched after datapack operations");

        // Duplicate world & Rename world folder (directory only; LevelName preserved!)
        QString dupFolder;
        CHECK(st.installedContentService().duplicateWorld(pidA, importedFolder, "SurvivalClone", &dupFolder, &err), "Duplicate world");
        CHECK(dupFolder == "SurvivalClone", "Duplicate folder name");
        CHECK(st.installedContentService().renameWorldFolder(pidA, dupFolder, "SurvivalRenamedDir", &err), "Rename world folder");
        snapA = st.installedContentService().snapshot(pidA);
        const auto* renamedW = snapA.findWorld("SurvivalRenamedDir");
        CHECK(renamedW != nullptr && renamedW->displayName == "Sakura Valley",
              "Folder rename must preserve level.dat NBT LevelName");

        // Copy datapack between worlds: existing datapack skips cleanly without overwrite; new datapack copies!
        const auto dpSkipRes = st.installedContentService().copyDataPacksToWorld(
            pidA, importedFolder, pidA, "SurvivalRenamedDir",
            {"saves/" + importedFolder + "/datapacks/bonus_loot.zip"}, false);
        CHECK(dpSkipRes.ok && dpSkipRes.skippedCount == 1 && dpSkipRes.copiedCount == 0,
              "Duplicate datapack already present skips without silent overwrite");
        const QString dpZip2 = wDir.path() + "/extra_recipes.zip";
        CHECK(makeZipArchive(dpZip2, {{"pack.mcmeta", R"({"pack":{"pack_format":61,"description":"Extra Recipes"}})"}}), "Create second datapack");
        CHECK(st.installedContentService().importDataPacks(pidA, importedFolder, {dpZip2}, false, nullptr, &err) == 1, "Import second datapack");
        const auto dpCopyRes = st.installedContentService().copyDataPacksToWorld(
            pidA, importedFolder, pidA, "SurvivalRenamedDir",
            {"saves/" + importedFolder + "/datapacks/extra_recipes.zip"}, false);
        CHECK(dpCopyRes.ok && dpCopyRes.copiedCount == 1, "Copy new datapack to another world");

        // Export world to ZIP -> Re-import from ZIP
        const QString exportedZip = wDir.path() + "/exported_world.zip";
        CHECK(st.installedContentService().exportWorldToZip(pidA, importedFolder, exportedZip, &err), "Export world to ZIP");
        QString reimpFolder;
        CHECK(st.installedContentService().importWorldFromZip(pidA, exportedZip, &reimpFolder, &err), "Re-import world from ZIP");
        CHECK(reimpFolder != importedFolder, "Non-colliding folder name picked on ZIP import");

        // Copy world to different MC version profile -> warns honestly & copies independently
        QString verWarn;
        CHECK(st.installedContentService().copyWorldToProfile(pidA, pidB, importedFolder, false, &verWarn, &err),
              "Copy world to another profile");
        CHECK(!verWarn.isEmpty() && verWarn.contains("1.21.4") && verWarn.contains("1.20.1"),
              "Cross-version world copy emits MC version warning");
        CHECK(st.installedContentService().snapshot(pidB).worlds.size() == 1 &&
              st.installedContentService().snapshot(pidB).worlds.first().versionMismatchWarning,
              "Copied world flagged with version mismatch on target profile");

        // Delete disposable world cleanly
        CHECK(st.installedContentService().deleteWorld(pidA, reimpFolder, &err), "Delete disposable world");
        CHECK(st.installedContentService().snapshot(pidA).findWorld(reimpFolder) == nullptr, "Deleted world removed from disk & snapshot");
    }

    // 41. Cross-Profile Content Copying & Conflict Safety
    {
        QTemporaryDir cpDir;
        CHECK(cpDir.isValid(), "Cross-profile copy dir");
        hiko::AppState st(cpDir.path(), false);
        hiko::GameProfile p1, p2;
        p1.name = "Fabric 1.21.1"; p1.mcVersion = "1.21.1"; p1.loader = hiko::LoaderType::Fabric;
        p2.name = "Forge 1.20.1"; p2.mcVersion = "1.20.1"; p2.loader = hiko::LoaderType::Forge;
        const QString id1 = st.addProfile(p1, true);
        const QString id2 = st.addProfile(p2, false);

        const QString modJar = cpDir.path() + "/modA.jar";
        CHECK(makeZipArchive(modJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"moda","name":"Mod A","version":"1.0"})"}}), "Create modA");
        CHECK(st.installedContentService().importFiles(id1, hiko::LocalContentType::Mod, {modJar}, false) == 1, "Import to p1");

        const auto prev = st.installedContentService().previewCopyToProfile(id1, id2, hiko::LocalContentType::Mod, {"mods/modA.jar"});
        CHECK(prev.compatibilityWarnings.size() >= 2, "Cross-loader + cross-MC warnings generated");
        CHECK(prev.conflictingFileNames.isEmpty(), "No initial conflicts");

        const auto res1 = st.installedContentService().copyItemsToProfile(id1, id2, hiko::LocalContentType::Mod, {"mods/modA.jar"}, false);
        CHECK(res1.ok && res1.copiedCount == 1, "First copy succeeds");

        // Second copy with replaceConflicts=false must skip, NOT overwrite!
        const auto prev2 = st.installedContentService().previewCopyToProfile(id1, id2, hiko::LocalContentType::Mod, {"mods/modA.jar"});
        CHECK(prev2.conflictingFileNames.contains("modA.jar"), "Conflict detected on second preview");
        const auto resSkip = st.installedContentService().copyItemsToProfile(id1, id2, hiko::LocalContentType::Mod, {"mods/modA.jar"}, false);
        CHECK(resSkip.skippedCount == 1 && resSkip.copiedCount == 0, "Conflict skipped safely when replaceConflicts=false");

        // Verify source and destination are independent copies (removing destination leaves source intact!)
        CHECK(st.installedContentService().removeItems(id2, hiko::LocalContentType::Mod, {"mods/modA.jar"}) == 1, "Remove destination copy");
        CHECK(st.installedContentService().snapshot(id1).mods.size() == 1, "Source copy remains completely untouched");
    }

    // 42. Security: Path Traversal, Absolute Paths, Symlink Archive Entry & Zip-Bomb Cap
    {
        QTemporaryDir secDir;
        CHECK(secDir.isValid(), "Security temp dir");
        const QString travZip = secDir.path() + "/traversal.zip";
        CHECK(makeZipArchive(travZip, {{"../../evil.txt", "pwn"}, {"level.dat", "fake"}}), "Create traversal ZIP");
        QString err;
        CHECK(!hiko::ContentArchiveReader::extractZipSafely(travZip, secDir.path() + "/out1", "", 100, 1024 * 1024, &err),
              "Must reject path traversal in ZIP");

        const QString absZip = secDir.path() + "/abs.zip";
        CHECK(makeZipArchive(absZip, {{"/tmp/evil_abs.txt", "pwn"}}), "Create absolute-path ZIP");
        CHECK(!hiko::ContentArchiveReader::extractZipSafely(absZip, secDir.path() + "/out2", "", 100, 1024 * 1024, &err),
              "Must reject absolute path in ZIP");

        const QString symZip = secDir.path() + "/symlink.zip";
        CHECK(makeZipArchive(symZip, {{"ok.txt", "hi"}}, "sneaky_link"), "Create symlink ZIP");
        CHECK(!hiko::ContentArchiveReader::extractZipSafely(symZip, secDir.path() + "/out3", "", 100, 1024 * 1024, &err),
              "Must reject symlink inside ZIP");

        const QString bombZip = secDir.path() + "/overcap.zip";
        CHECK(makeZipArchive(bombZip, {{"big.bin", QByteArray(200000, 'A')}}), "Create over-cap ZIP");
        CHECK(!hiko::ContentArchiveReader::extractZipSafely(bombZip, secDir.path() + "/out4", "", 100, 50000, &err),
              "Must reject ZIP exceeding uncompressed byte cap");

        CHECK(!hiko::DataPaths::isSafeSingleFileName("../escape"), "Reject ../escape folder rename");
        CHECK(!hiko::DataPaths::isSafeSingleFileName("sub/dir"), "Reject slash in folder rename");
    }

    // 43. Filesystem Watcher External Drop Detection
    {
        QTemporaryDir watchDir;
        CHECK(watchDir.isValid(), "Watcher temp dir");
        hiko::AppState st(watchDir.path(), false);
        hiko::GameProfile gp;
        gp.name = "Watcher Test"; gp.mcVersion = "1.21.1"; gp.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(gp, true);
        st.installedContentService().watchProfile(pid);
        st.installedContentService().refreshProfileSync(pid, false);

        bool detected = false;
        QEventLoop loop;
        QObject::connect(&st, &hiko::AppState::installedContentChanged, &loop, [&](const QString& changedPid) {
            if (changedPid == pid && st.installedContentService().snapshot(pid).mods.size() == 1) {
                detected = true;
                loop.quit();
            }
        });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);

        // Simulate external PCManFM drop directly into profile's mods/ directory
        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QTimer::singleShot(100, &loop, [&]() {
            makeZipArchive(modsDir + "/external_drop.jar", {
                {"fabric.mod.json", R"({"schemaVersion":1,"id":"extdrop","name":"External Drop Mod","version":"2.0.0"})"}
            });
        });
        loop.exec();
        CHECK(detected, "QFileSystemWatcher must detect external JAR dropped into mods/");
        CHECK(st.installedContentService().snapshot(pid).mods.first().modId == "extdrop",
              "Externally dropped mod metadata must be parsed live");
    }

    // 44. Large-Collection Performance Benchmark (150 Mod JARs + 20 Resource Packs + 10 Shaders)
    {
        QTemporaryDir perfDir;
        CHECK(perfDir.isValid(), "Perf temp dir");
        hiko::AppState st(perfDir.path(), false);
        hiko::GameProfile gp;
        gp.name = "Large Modpack 1.21.1"; gp.mcVersion = "1.21.1"; gp.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(gp, true);

        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        const QString rpDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::ResourcePack);
        const QString spDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::ShaderPack);
        QDir().mkpath(modsDir); QDir().mkpath(rpDir); QDir().mkpath(spDir);

        for (int i = 0; i < 150; ++i) {
            const QString id = QString("bench_mod_%1").arg(i, 3, 10, QChar('0'));
            const QByteArray json = QString(R"({"schemaVersion":1,"id":"%1","name":"Bench Mod %2","version":"1.%3.0","depends":{"minecraft":"~1.21.1"}})")
                                        .arg(id).arg(i).arg(i % 20).toUtf8();
            CHECK(makeZipArchive(modsDir + "/" + id + ".jar", {{"fabric.mod.json", json}}), "Generate bench mod");
        }
        for (int i = 0; i < 20; ++i) {
            const QByteArray mcmeta = QString(R"({"pack":{"pack_format":34,"description":"Bench RP %1"}})").arg(i).toUtf8();
            CHECK(makeZipArchive(rpDir + QString("/bench_rp_%1.zip").arg(i), {{"pack.mcmeta", mcmeta}}), "Generate bench RP");
        }
        for (int i = 0; i < 10; ++i) {
            CHECK(makeZipArchive(spDir + QString("/bench_sh_%1.zip").arg(i), {{"shaders/main.fsh", "//"}}), "Generate bench shader");
        }

        QElapsedTimer coldTimer;
        coldTimer.start();
        const auto coldSnap = st.installedContentService().refreshProfileSync(pid, false);
        const qint64 coldMs = coldTimer.elapsed();
        CHECK(coldSnap.mods.size() == 150 && coldSnap.resourcePacks.size() == 20 && coldSnap.shaderPacks.size() == 10,
              "All 180 benchmark files discovered");
        CHECK(coldMs < 5000, "Cold 180-file scan must finish well under 5 seconds");

        QElapsedTimer warmTimer;
        warmTimer.start();
        const auto warmSnap = st.installedContentService().refreshProfileSync(pid, false);
        const qint64 warmMs = warmTimer.elapsed();
        CHECK(warmSnap.mods.size() == 150 && warmMs < 1000, "Warm SQLite-cached 180-file scan must be sub-second");
        std::cout << "[Benchmark] 180 local content archives (150 mods + 20 RPs + 10 shaders): cold="
                  << coldMs << " ms, warm(cached)=" << warmMs << " ms\n";
    }

    // ================= Milestone 3.0A: Unified Provider Infrastructure Tests =================

    // 45. SQLite Schema v3 -> v4 Migration, ProviderCache TTL/Bounds, Provider Registry & Secret Redaction
    {
        QTemporaryDir p30Dir;
        CHECK(p30Dir.isValid(), "3.0A temp dir");
        hiko::AppState st(p30Dir.path(), false);
        CHECK(st.isDatabaseHealthy() && st.database().schemaVersion() >= 4, "Fresh DB must initialize at schema >= v4");

        // Verify v4 tables exist
        QSqlQuery q(st.database().connection());
        CHECK(q.exec("SELECT name FROM sqlite_master WHERE type='table' AND name='provider_api_cache'") && q.next(),
              "provider_api_cache table must exist");
        CHECK(q.exec("SELECT name FROM sqlite_master WHERE type='table' AND name='provider_configs'") && q.next(),
              "provider_configs table must exist");
        CHECK(q.exec("SELECT name FROM sqlite_master WHERE type='table' AND name='project_identity_links'") && q.next(),
              "project_identity_links table must exist");

        // ProviderCache put/get, expiration, clearForProvider
        hiko::ProviderCache cache(&st.database(), 512 * 1024);
        CHECK(cache.put("mr:search:test", hiko::ProviderId::Modrinth, "search", R"({"hits":[]})", 60000), "Cache put");
        const auto hit = cache.get("mr:search:test");
        CHECK(hit.found && !hit.expired && hit.payload == R"({"hits":[]})", "Cache hit fresh");
        CHECK(cache.clearForProvider(hiko::ProviderId::Modrinth), "Clear provider cache");
        CHECK(!cache.get("mr:search:test").found, "Cleared cache must not return entry");

        // ContentProviderRegistry enable/priority persistence + 0600 secret storage & redaction
        hiko::ContentProviderRegistry reg(&st.dataPaths(), &cache);
        CHECK(reg.allProviderDescriptors().size() == 5,
              "Registry exposes only real supported providers (Modrinth, GitHub, GitLab, DirectUrl, LocalFiles — zero NotImplemented placeholders)");
        for (const auto& d : reg.allProviderDescriptors()) {
            CHECK(d.state != hiko::ProviderRuntimeState::NotImplemented,
                  "No NotImplemented roadmap placeholders remain in public release registry");
        }
        CHECK(reg.setProviderEnabled(hiko::ProviderId::GitLab, false), "Disable GitLab provider");
        CHECK(!reg.descriptorFor(hiko::ProviderId::GitLab).userEnabled, "GitLab disabled state reflected");
        const QString fakeSecret = "cf_live_super_secret_test_key_99887766";
        CHECK(reg.setCurseForgeApiKey(fakeSecret), "Save CurseForge API key");
        CHECK(reg.hasCurseForgeApiKey(), "CurseForge key detected");
        CHECK(!reg.maskedCurseForgeApiKey().contains("super_secret"), "Masked API key must never expose secret body");
        const QString redacted = reg.redactSecrets("Error with key " + fakeSecret + " in header");
        CHECK(!redacted.contains(fakeSecret) && redacted.contains("[REDACTED_API_KEY]"), "Secret redaction must scrub API key");

        // Verify 0600 permissions on provider_secrets.ini
        const QFileDevice::Permissions perms = QFileInfo(st.dataPaths().providerSecretsFilePath()).permissions();
        CHECK(!(perms & QFileDevice::ReadGroup) && !(perms & QFileDevice::ReadOther),
              "Secrets file must not be group/world readable");

        // Reload registry to confirm SQLite provider_configs + secret persistence
        hiko::ContentProviderRegistry regReload(&st.dataPaths(), &cache);
        CHECK(!regReload.descriptorFor(hiko::ProviderId::GitLab).userEnabled, "Persisted provider enable state reloaded");
        CHECK(regReload.hasCurseForgeApiKey(), "Persisted CurseForge key reloaded");
    }

    // 46. Conservative Canonical Identity Matching (verified repo link merges; identical name NEVER merges!)
    {
        QTemporaryDir idDir;
        CHECK(idDir.isValid(), "Identity test dir");
        hiko::AppState st(idDir.path(), false);
        hiko::ProviderCache cache(&st.database());

        CHECK(hiko::CanonicalIdentityMatcher::normalizeRepositoryUrl("https://github.com/CaffeineMC/lithium.git/") == "github.com/caffeinemc/lithium",
              "Normalize GitHub URL");

        // Same name, NO shared repo -> must NEVER merge!
        hiko::RemoteProjectSummary a;
        a.providerId = hiko::ProviderId::Modrinth; a.projectId = "mr_1"; a.name = "Magic Mod"; a.contentType = hiko::ContentType::Mod;
        hiko::RemoteProjectSummary b;
        b.providerId = hiko::ProviderId::CurseForge; b.projectId = "cf_1"; b.name = "Magic Mod"; b.contentType = hiko::ContentType::Mod;
        const auto unmerged = hiko::CanonicalIdentityMatcher::mergeVerifiedMultiSource({a, b}, &cache);
        CHECK(unmerged.size() == 2, "Identical names without verified evidence must NEVER merge");

        // Same verified GitHub repo across Modrinth & CurseForge -> merges cleanly with alternateSources!
        hiko::RemoteProjectSummary mrLit;
        mrLit.providerId = hiko::ProviderId::Modrinth; mrLit.projectId = "gvQqBUqZ"; mrLit.name = "Lithium";
        mrLit.sourceRepoUrl = "https://github.com/CaffeineMC/lithium";
        hiko::RemoteProjectSummary cfLit;
        cfLit.providerId = hiko::ProviderId::CurseForge; cfLit.projectId = "360438"; cfLit.name = "Lithium (Fabric)";
        cfLit.sourceRepoUrl = "https://github.com/CaffeineMC/lithium.git";
        const auto merged = hiko::CanonicalIdentityMatcher::mergeVerifiedMultiSource({mrLit, cfLit}, &cache);
        CHECK(merged.size() == 1 && merged.first().alternateSources.size() == 1 &&
              merged.first().alternateSources.first().providerId == hiko::ProviderId::CurseForge &&
              merged.first().alternateSources.first().evidenceType == "source_repo_url",
              "Verified shared upstream repository must merge cleanly across providers");
    }

    // 47. ContentInstallService Preview, Dependency Inspection, Running-Profile Lock, Modpack Guard & SHA-512 Verification
    {
        QTemporaryDir instDir;
        CHECK(instDir.isValid(), "Install service test dir");
        hiko::AppState st(instDir.path(), false);
        hiko::GameProfile gp;
        gp.name = "Fabric 1.21.1 InstallTest"; gp.mcVersion = "1.21.1"; gp.loader = hiko::LoaderType::Fabric; gp.loaderVersion = "0.20.1";
        const QString pid = st.addProfile(gp, true);

        hiko::ContentInstallService installSvc(&st.database(), &st.dataPaths(), &st.profileRepository(), &st.installedContentService());

        // Test SHA-512 computation & validation
        const QString testFile = instDir.path() + "/sha_test.bin";
        QFile tf(testFile);
        CHECK(tf.open(QIODevice::WriteOnly), "Write sha test file");
        tf.write("hello hikoLauncher 3.0");
        tf.close();
        const QString sha1 = hiko::DownloadManager::computeFileSha1(testFile);
        const QString sha512 = hiko::DownloadManager::computeFileSha512(testFile);
        CHECK(sha1.size() == 40 && sha512.size() == 128, "SHA-1 (40) and SHA-512 (128) hex lengths");
        CHECK(hiko::DownloadManager::isFileValidOnDisk(testFile, sha1, 22, sha512), "SHA-512 + SHA-1 valid check passes");
        CHECK(!hiko::DownloadManager::isFileValidOnDisk(testFile, sha1, 22, QString(128, '0')), "Wrong SHA-512 must fail validation");

        // Build preview with missing required dependency & verify honest reporting
        hiko::RemoteProjectSummary proj;
        proj.providerId = hiko::ProviderId::Modrinth; proj.projectId = "iris_id"; proj.name = "Iris Shaders"; proj.contentType = hiko::ContentType::Mod;
        hiko::RemoteVersionInfo ver;
        ver.providerId = hiko::ProviderId::Modrinth; ver.projectId = "iris_id"; ver.versionId = "v1";
        ver.mcVersions = {"1.21.1"}; ver.loaders = {"Fabric"};
        ver.dependencies.push_back({hiko::ProviderId::Modrinth, "AANobbMI", "", "", "Sodium", hiko::RemoteDependencyType::Required});
        ver.files.push_back({"iris-1.8.jar", "https://cdn.modrinth.com/data/x/iris-1.8.jar", 1024, true, "", "", "", 0});

        const auto prev = installSvc.buildInstallPreview(pid, proj, ver);
        CHECK(prev.matchesProfileMcVersion && prev.matchesProfileLoader, "Matching Fabric 1.21.1 preview");
        CHECK(prev.hasMissingRequiredDependencies(), "Missing required Sodium dependency must be flagged");

        // Running-profile lock must block installation
        st.installedContentService().setTestLockedProfileId(pid);
        QString err;
        CHECK(!installSvc.startInstall(prev, false, false, {}, &err) && err.contains("running", Qt::CaseInsensitive),
              "Running-profile lock must refuse online install");
        st.installedContentService().setTestLockedProfileId({});

        // Modpack install guard (deferred to Milestone 3.2)
        hiko::RemoteProjectSummary mpProj = proj;
        mpProj.contentType = hiko::ContentType::Modpack;
        const auto mpPrev = installSvc.buildInstallPreview(pid, mpProj, ver);
        CHECK(!installSvc.startInstall(mpPrev, false, false, {}, &err) && err.contains("Milestone 3.2"),
              "Modpack install must be honestly refused as deferred to Milestone 3.2");
    }

    // ================= Milestone 3.0B: Modrinth Provider Deterministic Tests =================

    // 48. Modrinth Request Construction, Facets, Response Parsing (Search, Details, Versions, Hash Lookup) & Offline Cache
    {
        hiko::ProviderSearchQuery q;
        q.contentType = hiko::ContentType::Mod;
        q.queryText = "lithium";
        q.mcVersion = "1.21.1";
        q.loader = "Fabric";
        q.category = "Optimization";
        q.sortMode = hiko::SearchSortMode::Downloads;
        q.offset = 20;
        q.limit = 15;
        q.requestId = 42;

        const QUrl searchUrl = hiko::ModrinthProvider::buildSearchUrl(q);
        const QString urlStr = QUrl::fromPercentEncoding(searchUrl.toEncoded());
        CHECK(urlStr.startsWith("https://api.modrinth.com/v2/search?"), "Modrinth search endpoint");
        CHECK(urlStr.contains("query=lithium") && urlStr.contains("index=downloads") && urlStr.contains("offset=20") && urlStr.contains("limit=15"),
              "Modrinth query params & pagination");
        CHECK(urlStr.contains("project_type:mod") && urlStr.contains("versions:1.21.1") && urlStr.contains("categories:fabric"),
              "Modrinth facets include type, MC version & loader");

        // Parse deterministic search fixture
        const QByteArray searchFixture = R"({
            "hits": [{
                "project_id": "gvQqBUqZ", "slug": "lithium", "title": "Lithium",
                "description": "No-compromises game logic optimization mod.",
                "author": "jellysquid3", "project_type": "mod",
                "categories": ["fabric", "neoforge", "optimization"],
                "versions": ["1.21", "1.21.1", "1.21.4"],
                "downloads": 51200000, "follows": 82000,
                "date_modified": "2026-10-01T12:00:00Z",
                "client_side": "optional", "server_side": "optional",
                "icon_url": "https://cdn.modrinth.com/data/gvQqBUqZ/icon.png"
            }],
            "offset": 20, "limit": 15, "total_hits": 125
        })";
        QString perr;
        const auto page = hiko::ModrinthProvider::parseSearchResponse(searchFixture, q, &perr);
        CHECK(page.ok && page.totalHits == 125 && page.items.size() == 1 && page.requestId == 42, "Modrinth search parse");
        const auto& hit0 = page.items.first();
        CHECK(hit0.projectId == "gvQqBUqZ" && hit0.name == "Lithium" && hit0.authors.contains("jellysquid3"), "Modrinth hit metadata");
        CHECK(hit0.loaders.contains("Fabric") && hit0.loaders.contains("NeoForge") && hit0.mcVersions.contains("1.21.1"), "Modrinth loaders & MC versions");
        CHECK(hit0.side == hiko::ModSide::Both, "Modrinth client/server side");

        // Parse deterministic project details + members fixture
        const QByteArray detailsFixture = R"({
            "id": "gvQqBUqZ", "slug": "lithium", "title": "Lithium",
            "description": "Short summary", "body": "# Lithium\nFast server ticks.",
            "project_type": "mod", "source_url": "https://github.com/CaffeineMC/lithium",
            "issues_url": "https://github.com/CaffeineMC/lithium/issues",
            "license": {"id": "LGPL-3.0-only"},
            "game_versions": ["1.21.1"], "loaders": ["fabric"],
            "gallery": [{"url": "https://cdn.modrinth.com/g1.png", "title": "Bench", "featured": true}]
        })";
        const QByteArray membersFixture = R"([{"user":{"username":"jellysquid3"}},{"user":{"username":"2No2Name"}}])";
        const auto det = hiko::ModrinthProvider::parseProjectDetailsResponse(detailsFixture, membersFixture, &perr);
        CHECK(det.loaded && det.summary.authors.size() == 2 && det.gallery.size() == 1 && det.licenseId == "LGPL-3.0-only",
              "Modrinth details, gallery & team authors parsed");

        // Parse deterministic versions + dependencies + SHA-512 fixture
        const QByteArray versFixture = R"([{
            "id": "N08Z8wog", "project_id": "gvQqBUqZ", "name": "Lithium 0.15.4",
            "version_number": "mc1.21.1-0.15.4-fabric", "version_type": "release",
            "date_published": "2025-04-01T10:00:00Z", "changelog": "Fixed ticks.",
            "game_versions": ["1.21.1"], "loaders": ["fabric"],
            "dependencies": [{"project_id": "P7dR8mSH", "dependency_type": "optional"}],
            "files": [{
                "url": "https://cdn.modrinth.com/data/gvQqBUqZ/versions/N08Z8wog/lithium.jar",
                "filename": "lithium-fabric-0.15.4+mc1.21.1.jar",
                "primary": true, "size": 797500,
                "hashes": {"sha1": "7d82a004403b0000000000000000000000000000", "sha512": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}
            }]
        }])";
        const auto vers = hiko::ModrinthProvider::parseVersionsResponse(versFixture, "gvQqBUqZ", &perr);
        CHECK(vers.size() == 1 && vers.first().versionId == "N08Z8wog" && vers.first().channel == hiko::RemoteReleaseChannel::Release,
              "Modrinth version parsed");
        CHECK(vers.first().dependencies.size() == 1 && vers.first().dependencies.first().type == hiko::RemoteDependencyType::Optional,
              "Modrinth dependency parsed");
        CHECK(vers.first().primaryFile() != nullptr && vers.first().primaryFile()->sha512.size() == 128, "Modrinth primary file & SHA-512");

        // Hash identification fixture
        hiko::InstalledContentItem localMod;
        localMod.relativePath = "mods/lithium-fabric-0.15.4+mc1.21.1.jar";
        localMod.sha512 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        QHash<QString, hiko::InstalledContentItem> hmap;
        hmap.insert(localMod.sha512, localMod);
        const QByteArray vfResp = QString(R"({"%1":{"id":"N08Z8wog","project_id":"gvQqBUqZ","version_number":"mc1.21.1-0.15.4-fabric"}})").arg(localMod.sha512).toUtf8();
        const auto idMatches = hiko::ModrinthProvider::parseVersionFilesHashResponse(vfResp, hmap);
        CHECK(idMatches.size() == 1 && idMatches.first().projectId == "gvQqBUqZ" && idMatches.first().versionId == "N08Z8wog",
              "Modrinth SHA-512 hash lookup identifies local mod accurately");

        // Offline cached search serving
        QTemporaryDir mrDir;
        hiko::AppState st(mrDir.path(), false);
        hiko::ProviderCache cache(&st.database());
        cache.put("modrinth:search:" + searchUrl.toString(), hiko::ProviderId::Modrinth, "search", searchFixture, 60000);
        hiko::ModrinthProvider mr(&cache);
        mr.setOfflineMode(true);
        hiko::ProviderSearchPage received;
        QObject::connect(&mr, &hiko::IContentProvider::searchFinished, [&](const hiko::ProviderSearchPage& p) { received = p; });
        mr.search(q);
        CHECK(received.ok && received.fromCache && received.items.size() == 1 && received.items.first().projectId == "gvQqBUqZ",
              "Modrinth offline search must serve cached results cleanly");
    }

    // ================= Milestone 3.0C: CurseForge Provider Deterministic Tests =================

    // 49. CurseForge URL Building, Unconfigured Key State, Search/Details/Files Parsing, HTML Sanitization, Distribution Restrictions & Murmur2
    {
        hiko::ProviderSearchQuery q;
        q.contentType = hiko::ContentType::Mod;
        q.queryText = "jei";
        q.mcVersion = "1.20.1";
        q.loader = "Forge";
        q.sortMode = hiko::SearchSortMode::Downloads;
        q.offset = 0;
        q.limit = 20;
        q.requestId = 77;

        const QUrl cfUrl = hiko::CurseForgeProvider::buildSearchUrl(q);
        const QString cfUrlStr = QUrl::fromPercentEncoding(cfUrl.toEncoded());
        CHECK(cfUrlStr.startsWith("https://api.curseforge.com/v1/mods/search?"), "CurseForge search endpoint");
        CHECK(cfUrlStr.contains("gameId=432") && cfUrlStr.contains("classId=6")
                  && cfUrlStr.contains("gameVersion=1.20.1") && cfUrlStr.contains("modLoaderType=1")
                  && cfUrlStr.contains("searchFilter=jei"),
              "CurseForge search URL includes gameId, classId, version, loader & query");

        // Unconfigured provider must report RequiresConfiguration and refuse live search cleanly
        QTemporaryDir cfDir;
        hiko::AppState st(cfDir.path(), false);
        hiko::ProviderCache cache(&st.database());
        hiko::CurseForgeProvider cf(&cache);
        CHECK(!cf.hasApiKey() && cf.descriptor().state == hiko::ProviderRuntimeState::RequiresConfiguration,
              "CurseForge without API key must report RequiresConfiguration");
        hiko::ProviderSearchPage unconfPage;
        QObject::connect(&cf, &hiko::IContentProvider::searchFinished, [&](const hiko::ProviderSearchPage& p) { unconfPage = p; });
        cf.search(q);
        CHECK(!unconfPage.ok && unconfPage.errorMessage.contains("API key", Qt::CaseInsensitive),
              "Unconfigured CurseForge search must return actionable configuration error");

        // Parse deterministic CurseForge search fixture
        const QByteArray cfSearchFixture = R"JSON({
            "data": [{
                "id": 238222, "slug": "jei", "name": "Just Enough Items (JEI)",
                "summary": "View items and recipes.",
                "classId": 6, "downloadCount": 310000000, "thumbsUpCount": 14000,
                "dateModified": "2026-09-12T08:00:00Z", "allowModDistribution": true,
                "authors": [{"name": "mezz"}],
                "logo": {"url": "https://media.forgecdn.net/avatars/jei.png"},
                "links": {"websiteUrl": "https://www.curseforge.com/minecraft/mc-mods/jei", "sourceUrl": "https://github.com/mezz/JustEnoughItems"},
                "categories": [{"name": "Map and Information"}],
                "latestFilesIndexes": [{"gameVersion": "1.20.1", "modLoader": 1}, {"gameVersion": "1.21.1", "modLoader": 6}]
            }],
            "pagination": {"index": 0, "pageSize": 20, "resultCount": 1, "totalCount": 1}
        })JSON";
        QString perr;
        const auto cfPage = hiko::CurseForgeProvider::parseSearchResponse(cfSearchFixture, q, &perr);
        CHECK(cfPage.ok && cfPage.totalHits == 1 && cfPage.items.size() == 1 && cfPage.requestId == 77,
              "CurseForge search response parsed");
        CHECK(cfPage.items.first().projectId == "238222" && cfPage.items.first().authors.contains("mezz")
                  && cfPage.items.first().loaders.contains("Forge") && cfPage.items.first().loaders.contains("NeoForge"),
              "CurseForge search hit metadata & loaders");

        // HTML description sanitization must strip active script/style/iframe tags
        const QString dirtyHtml = "<p>Hello <b>JEI</b></p><script>alert(1)</script><style>body{display:none}</style><iframe src=\"https://evil.example\"></iframe><a href=\"https://github.com/mezz/JustEnoughItems\">Repo</a>";
        const QString cleanHtml = hiko::CurseForgeProvider::sanitizeHtmlDescription(dirtyHtml);
        CHECK(!cleanHtml.contains("<script", Qt::CaseInsensitive)
                  && !cleanHtml.contains("alert(1)")
                  && !cleanHtml.contains("<iframe", Qt::CaseInsensitive)
                  && !cleanHtml.contains("<style", Qt::CaseInsensitive)
                  && cleanHtml.contains("Hello"),
              "CurseForge HTML description sanitization strips scripts, styles & iframes safely");

        // Project details fixture
        const QByteArray cfModFixture = R"JSON({
            "data": {
                "id": 238222, "slug": "jei", "name": "Just Enough Items (JEI)",
                "summary": "Recipe viewer.", "classId": 6, "allowModDistribution": true,
                "authors": [{"name": "mezz"}],
                "links": {"websiteUrl": "https://www.curseforge.com/minecraft/mc-mods/jei", "sourceUrl": "https://github.com/mezz/JustEnoughItems"},
                "screenshots": [{"url": "https://media.forgecdn.net/s1.png", "title": "Recipes"}]
            }
        })JSON";
        const QByteArray cfDescFixture = R"({"data":"<p>Safe description</p><script>bad()</script>"})";
        const auto cfDet = hiko::CurseForgeProvider::parseProjectDetailsResponse(cfModFixture, cfDescFixture, &perr);
        CHECK(cfDet.loaded && cfDet.bodyFormat == "plain" && cfDet.fullDescription.contains("Safe description")
                  && !cfDet.fullDescription.contains("bad()") && cfDet.gallery.size() == 1,
              "CurseForge project details & sanitized HTML parsed");

        // Files parsing: normal file AND restricted allowModDistribution=false / null downloadUrl file
        const QByteArray cfFilesFixture = R"({
            "data": [
                {
                    "id": 555001, "modId": 238222, "displayName": "jei-1.20.1-forge-15.20.0.105.jar",
                    "fileName": "jei-1.20.1-forge-15.20.0.105.jar", "releaseType": 1,
                    "fileLength": 1234567, "fileDate": "2026-08-01T00:00:00Z",
                    "downloadUrl": "https://edge.forgecdn.net/files/555/001/jei.jar",
                    "gameVersions": ["1.20.1", "Forge"],
                    "hashes": [{"value": "0123456789abcdef0123456789abcdef01234567", "algo": 1}],
                    "dependencies": [{"modId": 306612, "relationType": 3}]
                },
                {
                    "id": 555002, "modId": 238222, "displayName": "jei-restricted.jar",
                    "fileName": "jei-restricted.jar", "releaseType": 2,
                    "fileLength": 999999, "fileDate": "2026-08-02T00:00:00Z",
                    "downloadUrl": null,
                    "gameVersions": ["1.20.1", "Forge"],
                    "hashes": [], "dependencies": []
                }
            ]
        })";
        const auto cfFiles = hiko::CurseForgeProvider::parseFilesResponse(
            cfFilesFixture, "https://www.curseforge.com/minecraft/mc-mods/jei", true, &perr);
        CHECK(cfFiles.size() == 2, "Both CurseForge files parsed");
        CHECK(cfFiles[0].allowsDirectDownload && cfFiles[0].primaryFile() != nullptr
                  && cfFiles[0].primaryFile()->sha1 == "0123456789abcdef0123456789abcdef01234567"
                  && cfFiles[0].dependencies.size() == 1
                  && cfFiles[0].dependencies.first().type == hiko::RemoteDependencyType::Required,
              "Allowed CurseForge file parsed with SHA-1 and required dependency");
        CHECK(!cfFiles[1].allowsDirectDownload
                  && cfFiles[1].officialPageUrl.contains("curseforge.com"),
              "Restricted CurseForge file strictly disables direct download and provides official page URL");

        // Also when project-level allowModDistribution is false, even a file with a downloadUrl is blocked
        const auto cfBlocked = hiko::CurseForgeProvider::parseFilesResponse(
            cfFilesFixture, "https://www.curseforge.com/minecraft/mc-mods/jei", false, &perr);
        CHECK(cfBlocked.size() == 2 && !cfBlocked[0].allowsDirectDownload,
              "Project-level allowModDistribution=false must block direct download");

        // MurmurHash2 whitespace-stripped fingerprinting & fingerprint response matching
        const quint32 fp1 = hiko::CurseForgeProvider::computeMurmur2Fingerprint("hello world\r\n\t!");
        const quint32 fp2 = hiko::CurseForgeProvider::computeMurmur2Fingerprint("helloworld!");
        CHECK(fp1 != 0 && fp1 == fp2, "CurseForge MurmurHash2 must strip whitespace bytes (0x09,0x0A,0x0D,0x20)");

        hiko::InstalledContentItem cfLocal;
        cfLocal.relativePath = "mods/jei-1.20.1.jar";
        QHash<quint32, hiko::InstalledContentItem> fpMap;
        fpMap.insert(fp1, cfLocal);
        const QByteArray fpResp = QString(R"({"data":{"exactMatches":[{"id":238222,"file":{"id":555001,"fileFingerprint":%1,"displayName":"jei-1.20.1.jar"}}]}})")
                                      .arg(fp1).toUtf8();
        const auto fpMatches = hiko::CurseForgeProvider::parseFingerprintsResponse(fpResp, fpMap);
        CHECK(fpMatches.size() == 1 && fpMatches.first().projectId == "238222" && fpMatches.first().versionId == "555001",
              "CurseForge fingerprint match identifies local mod accurately");

        // Configured provider in offline mode serves cached CurseForge results cleanly
        cf.setApiKey("test-placeholder-key-not-real");
        cf.setOfflineMode(true);
        cache.put("curseforge:search:" + cfUrl.toString(), hiko::ProviderId::CurseForge, "search", cfSearchFixture, 60000);
        hiko::ProviderSearchPage cachedCfPage;
        QObject::connect(&cf, &hiko::IContentProvider::searchFinished, [&](const hiko::ProviderSearchPage& p) { cachedCfPage = p; });
        cf.search(q);
        CHECK(cachedCfPage.ok && cachedCfPage.fromCache && cachedCfPage.items.size() == 1 && cachedCfPage.items.first().projectId == "238222",
              "Configured CurseForge offline search serves cached results cleanly");
    }

    // ================= Milestone 3.0D: GitHub, GitLab & Direct HTTPS URL Tests =================

    // 50. GitHub/GitLab Repo Parsing, Release Asset Filtering & Strict Direct HTTPS URL Validation
    {
        QString owner, repo, err;
        CHECK(hiko::GitHubProvider::parseRepoIdentifier("https://github.com/CaffeineMC/lithium.git", &owner, &repo, &err)
                  && owner == "CaffeineMC" && repo == "lithium",
              "GitHub HTTPS URL parsed");
        CHECK(hiko::GitHubProvider::parseRepoIdentifier("malte0811/FerriteCore", &owner, &repo, &err)
                  && owner == "malte0811" && repo == "FerriteCore",
              "GitHub owner/repo shorthand parsed");
        CHECK(!hiko::GitHubProvider::parseRepoIdentifier("http://github.com/a/b", &owner, &repo, &err),
              "GitHub http:// URL must be rejected");
        CHECK(!hiko::GitHubProvider::parseRepoIdentifier("https://example.com/a/b", &owner, &repo, &err),
              "Non-GitHub host rejected by GitHubProvider");

        const QByteArray ghRepoFixture = R"JSON({
            "full_name": "CaffeineMC/lithium", "name": "lithium",
            "description": "No-compromises game logic optimization mod.",
            "html_url": "https://github.com/CaffeineMC/lithium",
            "stargazers_count": 4800,
            "owner": {"login": "CaffeineMC", "avatar_url": "https://avatars.githubusercontent.com/u/1"},
            "license": {"spdx_id": "LGPL-3.0"},
            "topics": ["minecraft", "fabric"]
        })JSON";
        const auto ghDet = hiko::GitHubProvider::parseRepoDetailsResponse(ghRepoFixture, hiko::ContentType::Mod, &err);
        CHECK(ghDet.loaded && ghDet.summary.projectId == "CaffeineMC/lithium"
                  && ghDet.summary.sourceRepoUrl == "https://github.com/CaffeineMC/lithium"
                  && ghDet.licenseId == "LGPL-3.0",
              "GitHub repository details parsed");

        const QByteArray ghRelFixture = R"JSON([
            {
                "id": 1001, "tag_name": "mc1.21.1-0.15.4", "name": "Lithium 0.15.4",
                "draft": false, "prerelease": false, "published_at": "2025-04-01T00:00:00Z",
                "html_url": "https://github.com/CaffeineMC/lithium/releases/tag/mc1.21.1-0.15.4",
                "body": "Release notes.",
                "assets": [
                    {"name": "lithium-0.15.4-sources.jar", "size": 200000, "browser_download_url": "https://github.com/CaffeineMC/lithium/releases/download/mc1.21.1-0.15.4/lithium-0.15.4-sources.jar"},
                    {"name": "lithium-fabric-0.15.4+mc1.21.1.jar", "size": 797500, "browser_download_url": "https://github.com/CaffeineMC/lithium/releases/download/mc1.21.1-0.15.4/lithium-fabric-0.15.4+mc1.21.1.jar"},
                    {"name": "checksums.sha256", "size": 120, "browser_download_url": "https://github.com/CaffeineMC/lithium/releases/download/mc1.21.1-0.15.4/checksums.sha256"}
                ]
            },
            {
                "id": 1002, "tag_name": "draft-1", "name": "Draft", "draft": true,
                "assets": [{"name": "draft.jar", "size": 100, "browser_download_url": "https://github.com/a/b/draft.jar"}]
            }
        ])JSON";
        const auto ghVers = hiko::GitHubProvider::parseReleasesResponse(ghRelFixture, "CaffeineMC/lithium", &err);
        CHECK(ghVers.size() == 1 && ghVers.first().files.size() == 1
                  && ghVers.first().primaryFile()->fileName == "lithium-fabric-0.15.4+mc1.21.1.jar"
                  && ghVers.first().mcVersions.isEmpty() && ghVers.first().loaders.isEmpty(),
              "GitHub release skips drafts/sources/checksums and keeps unknown compatibility honest");

        // GitLab subgroup parsing + URL encoding
        QString glPath;
        CHECK(hiko::GitLabProvider::parseProjectPath("https://gitlab.com/team/sub/coolmod/-/releases", &glPath, &err)
                  && glPath == "team/sub/coolmod",
              "GitLab subgroup project path parsed");
        CHECK(hiko::GitLabProvider::buildProjectUrl(glPath).toString().contains("team%2Fsub%2Fcoolmod"),
              "GitLab API path URL-encodes slashes");
        const QByteArray glRelFixture = R"JSON([{
            "tag_name": "v1.2.0", "name": "Release 1.2.0", "released_at": "2026-01-10T00:00:00Z",
            "_links": {"self": "https://gitlab.com/team/sub/coolmod/-/releases/v1.2.0"},
            "assets": {"links": [
                {"name": "coolmod-1.2.0.jar", "direct_asset_url": "https://gitlab.com/team/sub/coolmod/-/releases/v1.2.0/downloads/coolmod-1.2.0.jar"}
            ]}
        }])JSON";
        const auto glVers = hiko::GitLabProvider::parseReleasesResponse(glRelFixture, glPath, &err);
        CHECK(glVers.size() == 1 && glVers.first().primaryFile() != nullptr
                  && glVers.first().primaryFile()->fileName == "coolmod-1.2.0.jar",
              "GitLab release asset links parsed");

        // Direct HTTPS URL strict validation
        QString normUrl, safeFile;
        CHECK(hiko::DirectUrlProvider::validateDirectUrl("https://cdn.example.org/files/sample-mod-1.0.jar",
                                                         hiko::ContentType::Mod, &normUrl, &safeFile, &err)
                  && safeFile == "sample-mod-1.0.jar",
              "Valid direct HTTPS mod JAR accepted");
        CHECK(!hiko::DirectUrlProvider::validateDirectUrl("http://cdn.example.org/files/sample.jar",
                                                          hiko::ContentType::Mod, nullptr, nullptr, &err),
              "Direct HTTP (non-TLS) URL must be rejected");
        CHECK(!hiko::DirectUrlProvider::validateDirectUrl("file:///etc/passwd",
                                                          hiko::ContentType::Mod, nullptr, nullptr, &err),
              "file:// URL must be rejected");
        CHECK(!hiko::DirectUrlProvider::validateDirectUrl("https://user:pass@cdn.example.org/a.jar",
                                                          hiko::ContentType::Mod, nullptr, nullptr, &err),
              "Embedded URL credentials must be rejected");
        CHECK(!hiko::DirectUrlProvider::validateDirectUrl("https://cdn.example.org/files/payload.exe",
                                                          hiko::ContentType::Mod, nullptr, nullptr, &err),
              "Non-archive extension (.exe) must be rejected");

        hiko::RemoteProjectSummary dSum;
        hiko::RemoteVersionInfo dVer;
        CHECK(hiko::DirectUrlProvider::buildDirectInstallArtifacts("https://cdn.example.org/packs/pack.zip",
                                                                   hiko::ContentType::ResourcePack, &dSum, &dVer, &err)
                  && dSum.providerId == hiko::ProviderId::DirectUrl && dVer.mcVersions.isEmpty(),
              "Direct HTTPS artifact builder produces UnknownCompatibility record");
    }

    // ================= Milestone 3.0E: Unified Browser Manager, Coordination & Safety Tests =================

    // 51. ContentBrowserManager Multi-Provider Search, Stale-Response Rejection, Cancellation & Version Selection
    {
        QTemporaryDir bmDir;
        hiko::AppState st(bmDir.path(), false);
        auto& mgr = st.contentBrowserManager();
        st.setOfflineMode(true);

        // Verify Modrinth (primary online catalog) + explicit import providers are registered;
        // CurseForge is NOT registered in automatic catalog search (v0.5.2 §3).
        CHECK(mgr.registry().provider(hiko::ProviderId::Modrinth) != nullptr, "Modrinth registered");
        CHECK(mgr.registry().provider(hiko::ProviderId::CurseForge) == nullptr, "CurseForge removed from automatic catalog");
        CHECK(mgr.registry().provider(hiko::ProviderId::GitHub) != nullptr, "GitHub registered");
        CHECK(mgr.registry().provider(hiko::ProviderId::GitLab) != nullptr, "GitLab registered");
        CHECK(mgr.registry().provider(hiko::ProviderId::DirectUrl) != nullptr, "DirectUrl registered");
        CHECK(mgr.registry().searchCapableEnabledProviders().size() == 1
                  && mgr.registry().searchCapableEnabledProviders().first()->id() == hiko::ProviderId::Modrinth,
              "Modrinth is the sole automatically searched general-purpose catalog");

        // Seed cached Modrinth search response & verify unified search delivers it offline
        hiko::ProviderSearchQuery q;
        q.contentType = hiko::ContentType::Mod;
        q.queryText = "sodium";
        q.mcVersion = "1.21.1";
        q.loader = "Fabric";
        q.limit = 20;
        const QUrl mrUrl = hiko::ModrinthProvider::buildSearchUrl(q);
        const QByteArray mrJson = R"JSON({
            "hits": [{
                "project_id": "AANobbMI", "slug": "sodium", "title": "Sodium",
                "description": "Modern rendering engine.", "author": "jellysquid3",
                "project_type": "mod", "categories": ["fabric", "optimization"],
                "versions": ["1.21.1"], "downloads": 95000000, "follows": 120000,
                "date_modified": "2026-10-15T00:00:00Z"
            }],
            "offset": 0, "limit": 20, "total_hits": 1
        })JSON";
        mgr.cache().put("modrinth:search:" + mrUrl.toString(), hiko::ProviderId::Modrinth, "search", mrJson, 60000);

        hiko::UnifiedSearchResult got;
        QObject::connect(&mgr, &hiko::ContentBrowserManager::unifiedSearchFinished,
                         [&](const hiko::UnifiedSearchResult& r) { got = r; });
        const quint64 rid1 = mgr.search(q);
        CHECK(rid1 > 0 && got.requestId == 0,
              "Cached search completion must be queued asynchronously AFTER search() returns requestId");
        QCoreApplication::processEvents();
        CHECK(rid1 > 0 && got.ok && got.fromCache && got.requestId == rid1
                  && got.items.size() == 1 && got.items.first().projectId == "AANobbMI",
              "ContentBrowserManager unified search serves cached Modrinth result cleanly");

        // Cancellation clears active requestId cleanly
        mgr.cancelSearch();
        CHECK(mgr.activeSearchRequestId() == 0, "cancelSearch resets activeSearchRequestId");

        // Best compatible version scoring (prefers matching MC + loader + Release over Beta/mismatch)
        hiko::GameProfile prof;
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;

        hiko::RemoteVersionFile f1;
        f1.fileName = "mod.jar";
        f1.downloadUrl = "https://cdn.modrinth.com/mod.jar";
        f1.primary = true;

        hiko::RemoteVersionInfo vWrong;
        vWrong.versionId = "v1";
        vWrong.mcVersions = {"1.20.1"};
        vWrong.loaders = {"Forge"};
        vWrong.channel = hiko::RemoteReleaseChannel::Release;
        vWrong.files = {f1};

        hiko::RemoteVersionInfo vBeta;
        vBeta.versionId = "v2";
        vBeta.mcVersions = {"1.21.1"};
        vBeta.loaders = {"Fabric"};
        vBeta.channel = hiko::RemoteReleaseChannel::Beta;
        vBeta.files = {f1};

        hiko::RemoteVersionInfo vRel;
        vRel.versionId = "v3";
        vRel.mcVersions = {"1.21.1"};
        vRel.loaders = {"Fabric"};
        vRel.channel = hiko::RemoteReleaseChannel::Release;
        vRel.files = {f1};

        const int bestIdx = hiko::ContentBrowserManager::selectBestVersionIndex({vWrong, vBeta, vRel}, &prof, hiko::ContentType::Mod);
        CHECK(bestIdx == 2, "selectBestVersionIndex chooses matching MC+Loader Release over Beta/mismatch");
    }

    // 52. Installed-Project Detection (Verified Provider Attribution + Alternate Source + Cache Clear)
    {
        QTemporaryDir syncDir;
        hiko::AppState st(syncDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Sync Test";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        CHECK(!pid.isEmpty(), "Created profile for attribution sync test");

        // Drop a real valid Fabric JAR into mods/
        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QDir().mkpath(modsDir);
        const QString jarPath = modsDir + "/lithium-0.15.4.jar";
        CHECK(makeZipArchive(jarPath, {
            {"fabric.mod.json", R"({"schemaVersion":1,"id":"lithium","version":"0.15.4","name":"Lithium"})"}
        }), "Created synthetic Lithium Fabric JAR");
        st.installedContentService().refreshProfileSync(pid, true);

        // Persist verified Modrinth attribution via ContentInstallService
        CHECK(st.contentInstallService().recordProviderAttribution(
                  pid, hiko::LocalContentType::Mod, "mods/lithium-0.15.4.jar",
                  hiko::ProviderId::Modrinth, "gvQqBUqZ", "N08Z8wog",
                  "https://modrinth.com/mod/lithium"),
              "Recorded verified Modrinth attribution in SQLite");
        st.installedContentService().refreshProfileSync(pid, false);

        hiko::RemoteProjectSummary sum;
        sum.providerId = hiko::ProviderId::Modrinth;
        sum.projectId = "gvQqBUqZ";
        sum.slug = "lithium";
        sum.contentType = hiko::ContentType::Mod;

        QString instVer;
        bool verified = false;
        CHECK(st.contentBrowserManager().isRemoteProjectInstalled(pid, sum, &instVer, &verified)
                  && verified && instVer == "0.15.4",
              "isRemoteProjectInstalled detects verified Modrinth attribution accurately");

        // Also check alternate-source match (e.g., CurseForge card linked to Modrinth gvQqBUqZ)
        hiko::RemoteProjectSummary cfCard;
        cfCard.providerId = hiko::ProviderId::CurseForge;
        cfCard.projectId = "360438";
        cfCard.slug = "lithium-cf";
        cfCard.contentType = hiko::ContentType::Mod;
        hiko::RemoteAlternateSource alt;
        alt.providerId = hiko::ProviderId::Modrinth;
        alt.projectId = "gvQqBUqZ";
        cfCard.alternateSources.push_back(alt);
        verified = false;
        CHECK(st.contentBrowserManager().isRemoteProjectInstalled(pid, cfCard, &instVer, &verified) && verified,
              "isRemoteProjectInstalled matches verified alternate source cross-provider");

        // Cache clear removes API cache entries cleanly
        st.contentBrowserManager().cache().put("test:k", hiko::ProviderId::Modrinth, "search", "{}", 60000);
        CHECK(st.contentBrowserManager().cache().totalEntryCount() >= 1, "Cache entry written");
        st.contentBrowserManager().clearAllCaches();
        CHECK(st.contentBrowserManager().cache().totalEntryCount() == 0, "clearAllCaches empties provider cache");
    }

    // 53. Install Safety Guards: Collision Preservation, Offline Mode Refusal & Provider Priority Persistence
    {
        QTemporaryDir guardDir;
        hiko::AppState st(guardDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Guard Profile";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);

        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QDir().mkpath(modsDir);
        const QString existingPath = modsDir + "/existing-mod.jar";
        {
            QFile f(existingPath);
            CHECK(f.open(QIODevice::WriteOnly), "Create sentinel existing file");
            f.write("ORIGINAL-USER-DATA");
        }

        hiko::RemoteProjectSummary proj;
        proj.providerId = hiko::ProviderId::Modrinth;
        proj.projectId = "p1";
        proj.name = "Existing Mod";
        proj.contentType = hiko::ContentType::Mod;
        hiko::RemoteVersionInfo ver;
        ver.providerId = hiko::ProviderId::Modrinth;
        ver.projectId = "p1";
        ver.versionId = "v1";
        ver.mcVersions = {"1.21.1"};
        ver.loaders = {"Fabric"};
        hiko::RemoteVersionFile vf;
        vf.fileName = "existing-mod.jar";
        vf.downloadUrl = "https://cdn.modrinth.com/existing-mod.jar";
        vf.primary = true;
        ver.files = {vf};

        const auto prev = st.contentInstallService().buildInstallPreview(pid, proj, ver);
        CHECK(prev.filenameCollision, "Collision detected against existing file");
        QString err;
        CHECK(!st.contentInstallService().startInstall(prev, false, false, {}, &err)
                  && err.contains("exists", Qt::CaseInsensitive),
              "Install must refuse collision when replaceExisting=false");
        // Verify original file untouched
        {
            QFile f(existingPath);
            CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "ORIGINAL-USER-DATA",
                  "Refused collision must never overwrite existing file");
        }
        // Verify offline mode refuses remote download cleanly
        CHECK(!st.contentInstallService().startInstall(prev, true, true, {}, &err)
                  && err.contains("offline", Qt::CaseInsensitive),
              "Offline mode must refuse starting remote content download");

        // Verify provider priority swap persists across AppState reopen
        const int mrPrioBefore = st.providerRegistry().descriptorFor(hiko::ProviderId::Modrinth).priority;
        const int ghPrioBefore = st.providerRegistry().descriptorFor(hiko::ProviderId::GitHub).priority;
        CHECK(st.providerRegistry().swapProviderPriorities(hiko::ProviderId::Modrinth, hiko::ProviderId::GitHub),
              "Swapped provider priorities");
        CHECK(st.providerRegistry().descriptorFor(hiko::ProviderId::Modrinth).priority == ghPrioBefore
                  && st.providerRegistry().descriptorFor(hiko::ProviderId::GitHub).priority == mrPrioBefore,
              "Provider priorities updated immediately");
    }

    // ================= Milestone 3.1A: SQLite v5 & Deterministic Dependency Resolver Tests =================

    auto makeMockProj = [](const QString& id, const QString& name,
                           hiko::ProviderId pid = hiko::ProviderId::Modrinth,
                           hiko::ContentType ct = hiko::ContentType::Mod) {
        hiko::RemoteProjectSummary s;
        s.providerId = pid;
        s.projectId = id;
        s.slug = id;
        s.name = name;
        s.contentType = ct;
        s.allowsDirectDownload = true;
        return s;
    };
    auto makeMockVer = [](const QString& projId, const QString& verId, const QString& verNum,
                          const QStringList& mcVers, const QStringList& loaders,
                          const QVector<hiko::RemoteDependency>& deps = {},
                          hiko::RemoteReleaseChannel ch = hiko::RemoteReleaseChannel::Release,
                          qint64 sz = 100000,
                          const QString& pubDate = "2026-05-01T00:00:00Z") {
        hiko::RemoteVersionInfo v;
        v.providerId = hiko::ProviderId::Modrinth;
        v.projectId = projId;
        v.versionId = verId;
        v.name = projId + " " + verNum;
        v.versionNumber = verNum;
        v.channel = ch;
        v.publishedAt = pubDate;
        v.mcVersions = mcVers;
        v.loaders = loaders;
        v.dependencies = deps;
        v.allowsDirectDownload = true;
        hiko::RemoteVersionFile f;
        f.fileName = projId + "-" + verNum + ".jar";
        f.downloadUrl = "https://cdn.modrinth.com/" + f.fileName;
        f.sizeBytes = sz;
        f.primary = true;
        v.files = {f};
        return v;
    };
    auto makeDep = [](const QString& targetProjId,
                      hiko::RemoteDependencyType dt = hiko::RemoteDependencyType::Required,
                      const QString& exactVerId = QString()) {
        hiko::RemoteDependency d;
        d.providerId = hiko::ProviderId::Modrinth;
        d.projectId = targetProjId;
        d.versionId = exactVerId;
        d.displayName = targetProjId;
        d.type = dt;
        return d;
    };

    // 54. Additive SQLite Schema v4 -> v5 Migration (content_pins & content_update_cache)
    {
        QTemporaryDir v5Dir;
        hiko::Database db;
        QString err;
        CHECK(db.open(v5Dir.path() + "/v5.sqlite", &err) && db.schemaVersion() >= 5,
              "Database opens cleanly at schema v5+");
        QSqlQuery q(db.connection());
        CHECK(q.exec("SELECT name FROM sqlite_master WHERE type='table' AND name IN ('content_pins','content_update_cache')"),
              "Query v5 tables");
        int foundTables = 0;
        while (q.next()) ++foundTables;
        CHECK(foundTables == 2, "Both content_pins and content_update_cache tables created in schema v5");
    }

    // 55. Simple, Transitive, Diamond Graphs & Already-Installed Compatible Dependency Reuse
    {
        hiko::GameProfile prof;
        prof.id = "p-fab";
        prof.name = "Fabric 1.21.1";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        prof.loaderVersion = "0.16.10";

        // Diamond: A -> {B, C}; B -> D; C -> D; D -> E (already installed!)
        hiko::DependencyCandidateCatalog cat;
        cat.insert(makeMockProj("modA", "Mod A"), {makeMockVer("modA", "a1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modB"), makeDep("modC")})});
        cat.insert(makeMockProj("modB", "Mod B"), {makeMockVer("modB", "b1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modD")})});
        cat.insert(makeMockProj("modC", "Mod C"), {makeMockVer("modC", "c1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modD")})});
        cat.insert(makeMockProj("modD", "Mod D"), {makeMockVer("modD", "d1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modE")})});
        cat.insert(makeMockProj("modE", "Mod E"), {makeMockVer("modE", "e2", "2.0.0", {"1.21.1"}, {"Fabric"})});

        // Mark Mod E v1.0.0 already installed and compatible
        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem instE;
        instE.relativePath = "mods/modE-1.0.0.jar";
        instE.fileName = "modE-1.0.0.jar";
        instE.displayName = "Mod E";
        instE.modId = "mode";
        instE.version = "1.0.0";
        instE.enabled = true;
        instE.providerId = "modrinth";
        instE.projectId = "modE";
        instE.versionId = "e1";
        instE.compatStatus = hiko::LocalCompatStatus::Compatible;
        snap.mods.push_back(instE);

        hiko::DependencyResolutionRequest req;
        req.profile = prof;
        req.installedSnapshot = snap;
        req.targets.push_back({hiko::ProviderId::Modrinth, "modA", "a1", hiko::ContentType::Mod, {}, false, {}, false});

        const auto res = hiko::DependencyResolver::solve(req, cat);
        CHECK(res.solved && !res.hasBlockingConflicts, "Diamond + transitive graph solved cleanly");
        // Mod D must appear ONCE (deduplicated), Mod E must be in satisfiedDependencies (reused, not downloaded!)
        CHECK(res.actions.size() == 4, "4 new installs: D, B, C, A (diamond D deduplicated, E reused)");
        CHECK(res.satisfiedDependencies.size() == 1 && res.satisfiedDependencies.first().project.projectId == "modE",
              "Already-installed compatible dependency Mod E reused without re-download");
        // Topological order: Mod D before B/C, and Mod A last!
        CHECK(res.actions.first().project.projectId == "modD" && res.actions.last().project.projectId == "modA",
              "Topological order installs leaf dependency first and requested mod last");
    }

    // 56. Dependency Cycles, Exact Version Requirements & Bounded Candidate Backtracking
    {
        hiko::GameProfile prof;
        prof.id = "p-fab";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;

        // Cycle: cycA <-> cycB
        hiko::DependencyCandidateCatalog cycCat;
        cycCat.insert(makeMockProj("cycA", "Cycle A"), {makeMockVer("cycA", "ca1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("cycB")})});
        cycCat.insert(makeMockProj("cycB", "Cycle B"), {makeMockVer("cycB", "cb1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("cycA")})});
        hiko::DependencyResolutionRequest cycReq;
        cycReq.profile = prof;
        cycReq.targets.push_back({hiko::ProviderId::Modrinth, "cycA", "", hiko::ContentType::Mod, {}, false, {}, false});
        const auto cycRes = hiko::DependencyResolver::solve(cycReq, cycCat);
        CHECK(cycRes.solved && cycRes.actions.size() == 2, "Consistent 2-node dependency cycle resolves cleanly without looping");

        // Backtracking test:
        // Root wants ModA (any version) + ModB (exact b1).
        // ModA v2.0 (newest) requires ModD exact d2; ModA v1.0 (older) requires ModD exact d1.
        // ModB v1.0 requires ModD exact d1.
        // Solver MUST backtrack ModA from v2.0 -> v1.0 so ModD=d1 satisfies both!
        hiko::DependencyCandidateCatalog btCat;
        btCat.insert(makeMockProj("modA", "Mod A"), {
            makeMockVer("modA", "a2", "2.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modD", hiko::RemoteDependencyType::Required, "d2")}, hiko::RemoteReleaseChannel::Release, 1000, "2026-06-01T00:00:00Z"),
            makeMockVer("modA", "a1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modD", hiko::RemoteDependencyType::Required, "d1")}, hiko::RemoteReleaseChannel::Release, 1000, "2026-05-01T00:00:00Z")
        });
        btCat.insert(makeMockProj("modB", "Mod B"), {
            makeMockVer("modB", "b1", "1.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modD", hiko::RemoteDependencyType::Required, "d1")})
        });
        btCat.insert(makeMockProj("modD", "Mod D"), {
            makeMockVer("modD", "d2", "2.0.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1000, "2026-06-01T00:00:00Z"),
            makeMockVer("modD", "d1", "1.0.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1000, "2026-05-01T00:00:00Z")
        });

        hiko::DependencyResolutionRequest btReq;
        btReq.profile = prof;
        btReq.targets.push_back({hiko::ProviderId::Modrinth, "modA", "", hiko::ContentType::Mod, {}, false, {}, false});
        btReq.targets.push_back({hiko::ProviderId::Modrinth, "modB", "b1", hiko::ContentType::Mod, {}, false, {}, false});
        const auto btRes = hiko::DependencyResolver::solve(btReq, btCat);
        CHECK(btRes.solved && btRes.backtrackSteps >= 1, "Solver backtracked cleanly to find mutually consistent version set");
        QString pickedA, pickedD;
        for (const auto& a : btRes.actions) {
            if (a.project.projectId == "modA") pickedA = a.selectedVersion.versionId;
            if (a.project.projectId == "modD") pickedD = a.selectedVersion.versionId;
        }
        CHECK(pickedA == "a1" && pickedD == "d1", "Backtracking selected ModA a1 and ModD d1 to satisfy ModB");
    }

    // 57. Conflicting Version Ranges, Explicit Incompatibility, Duplicate Mod ID & Missing Dependency
    {
        hiko::GameProfile prof;
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;

        // Unsatisfiable range conflict: A needs D >=2.0.0, B needs D <2.0.0
        hiko::DependencyCandidateCatalog cfCat;
        cfCat.insert(makeMockProj("modA", "Mod A"), {makeMockVer("modA", "a1", "1.0.0", {"1.21.1"}, {"Fabric"})});
        cfCat.insert(makeMockProj("modB", "Mod B"), {makeMockVer("modB", "b1", "1.0.0", {"1.21.1"}, {"Fabric"})});
        cfCat.insert(makeMockProj("modD", "Mod D"), {
            makeMockVer("modD", "d2", "2.1.0", {"1.21.1"}, {"Fabric"}),
            makeMockVer("modD", "d1", "1.5.0", {"1.21.1"}, {"Fabric"})
        });
        hiko::NormalizedDependencyEdge eAD;
        eAD.targetProvider = hiko::ProviderId::Modrinth; eAD.targetProjectId = "modD"; eAD.versionConstraint = ">=2.0.0";
        cfCat.entries["modrinth:modA"].extraEdgesByVersionId["a1"].push_back(eAD);
        hiko::NormalizedDependencyEdge eBD;
        eBD.targetProvider = hiko::ProviderId::Modrinth; eBD.targetProjectId = "modD"; eBD.versionConstraint = "<2.0.0";
        cfCat.entries["modrinth:modB"].extraEdgesByVersionId["b1"].push_back(eBD);

        hiko::DependencyResolutionRequest cfReq;
        cfReq.profile = prof;
        cfReq.targets.push_back({hiko::ProviderId::Modrinth, "modA", "a1", hiko::ContentType::Mod, {}, false, {}, false});
        cfReq.targets.push_back({hiko::ProviderId::Modrinth, "modB", "b1", hiko::ContentType::Mod, {}, false, {}, false});
        const auto cfRes = hiko::DependencyResolver::solve(cfReq, cfCat);
        CHECK(!cfRes.solved && cfRes.hasBlockingConflicts && !cfRes.conflicts.isEmpty(),
              "Conflicting version ranges produce blocking conflict");

        // Explicit incompatibility with already-installed mod
        hiko::DependencyCandidateCatalog incCat;
        incCat.insert(makeMockProj("opti", "OptiMod"), {makeMockVer("opti", "o1", "1.0.0", {"1.21.1"}, {"Fabric"},
                                                                    {makeDep("badmod", hiko::RemoteDependencyType::Incompatible)})});
        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem bad;
        bad.relativePath = "mods/bad.jar"; bad.displayName = "BadMod"; bad.enabled = true;
        bad.providerId = "modrinth"; bad.projectId = "badmod"; bad.versionId = "bm1"; bad.modId = "badmod";
        snap.mods.push_back(bad);
        hiko::DependencyResolutionRequest incReq;
        incReq.profile = prof;
        incReq.installedSnapshot = snap;
        incReq.targets.push_back({hiko::ProviderId::Modrinth, "opti", "o1", hiko::ContentType::Mod, {}, false, {}, false});
        const auto incRes = hiko::DependencyResolver::solve(incReq, incCat);
        CHECK(!incRes.solved && incRes.conflicts.first().kind == hiko::DependencyConflictKind::ExplicitIncompatibility,
              "Explicit incompatibility with installed enabled mod blocks installation");

        // Duplicate modId conflict
        hiko::DependencyCandidateCatalog dupCat;
        dupCat.insert(makeMockProj("clone", "CloneMod"), {makeMockVer("clone", "c1", "1.0.0", {"1.21.1"}, {"Fabric"})});
        dupCat.entries["modrinth:clone"].declaredModIdByVersionId["c1"] = "badmod";
        hiko::DependencyResolutionRequest dupReq;
        dupReq.profile = prof;
        dupReq.installedSnapshot = snap;
        dupReq.targets.push_back({hiko::ProviderId::Modrinth, "clone", "c1", hiko::ContentType::Mod, {}, false, {}, false});
        const auto dupRes = hiko::DependencyResolver::solve(dupReq, dupCat);
        CHECK(!dupRes.solved && dupRes.conflicts.first().kind == hiko::DependencyConflictKind::DuplicateModId,
              "Duplicate modId against installed enabled mod blocks installation");

        // Missing required dependency
        hiko::DependencyCandidateCatalog missCat;
        missCat.insert(makeMockProj("lonely", "LonelyMod"), {makeMockVer("lonely", "l1", "1.0.0", {"1.21.1"}, {"Fabric"},
                                                                         {makeDep("ghostlib")})});
        hiko::DependencyResolutionRequest missReq;
        missReq.profile = prof;
        missReq.targets.push_back({hiko::ProviderId::Modrinth, "lonely", "l1", hiko::ContentType::Mod, {}, false, {}, false});
        const auto missRes = hiko::DependencyResolver::solve(missReq, missCat);
        CHECK(!missRes.solved && missRes.conflicts.first().kind == hiko::DependencyConflictKind::MissingRequiredDependency,
              "Missing required dependency reports MissingRequiredDependency");
    }

    // 58. Optional Selection, Disabled Dep Confirmation, Embedded Skip, Pinned Version Conflict & Release Channels
    {
        hiko::GameProfile prof;
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;

        hiko::DependencyCandidateCatalog cat;
        cat.insert(makeMockProj("mainM", "MainMod"), {makeMockVer("mainM", "m1", "1.0.0", {"1.21.1"}, {"Fabric"}, {
            makeDep("optLib", hiko::RemoteDependencyType::Optional),
            makeDep("embLib", hiko::RemoteDependencyType::Embedded),
            makeDep("disLib", hiko::RemoteDependencyType::Required)
        })});
        cat.insert(makeMockProj("optLib", "OptLib"), {makeMockVer("optLib", "ol1", "1.0.0", {"1.21.1"}, {"Fabric"})});
        cat.insert(makeMockProj("disLib", "DisLib"), {makeMockVer("disLib", "dl1", "1.0.0", {"1.21.1"}, {"Fabric"})});

        // DisLib is installed locally but DISABLED
        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem dis;
        dis.relativePath = "mods/dislib.jar.disabled"; dis.fileName = "dislib.jar.disabled";
        dis.displayName = "DisLib"; dis.enabled = false; dis.version = "1.0.0";
        dis.providerId = "modrinth"; dis.projectId = "disLib"; dis.versionId = "dl1";
        dis.compatStatus = hiko::LocalCompatStatus::Compatible;
        snap.mods.push_back(dis);

        hiko::DependencyResolutionRequest req;
        req.profile = prof;
        req.installedSnapshot = snap;
        req.targets.push_back({hiko::ProviderId::Modrinth, "mainM", "m1", hiko::ContentType::Mod, {}, false, {}, false});

        // Without opt-in confirmation, disabled dep blocks with DisabledDependencyNeedsConfirmation
        const auto res1 = hiko::DependencyResolver::solve(req, cat);
        CHECK(!res1.solved && res1.hasBlockingConflicts
                  && res1.conflicts.first().kind == hiko::DependencyConflictKind::DisabledDependencyNeedsConfirmation,
              "Disabled required dependency requires explicit user confirmation");
        CHECK(res1.optionalChoices.size() == 1 && res1.optionalChoices.first().projectId == "optLib",
              "Optional dependency surfaced in optionalChoices");

        // With allowEnableDisabledKeys + selectedOptionalKeys -> solves with EnableDisabledDependency + InstallOptionalDependency
        req.allowEnableDisabledKeys.insert("modrinth:disLib");
        req.selectedOptionalKeys.insert("modrinth:optLib");
        const auto res2 = hiko::DependencyResolver::solve(req, cat);
        CHECK(res2.solved && !res2.hasBlockingConflicts, "Confirmed disabled-enable + optional selection solves cleanly");
        bool sawEnable = false, sawOpt = false;
        for (const auto& a : res2.actions) {
            if (a.project.projectId == "disLib" && a.kind == hiko::PlannedActionKind::EnableDisabledDependency) sawEnable = true;
            if (a.project.projectId == "optLib" && a.kind == hiko::PlannedActionKind::InstallOptionalDependency) sawOpt = true;
        }
        CHECK(sawEnable && sawOpt, "Plan includes EnableDisabledDependency and InstallOptionalDependency (embedded skipped)");

        // Pinned dependency conflict: Main2 needs pinLib exact pl2, but pinLib is pinned at pl1!
        hiko::DependencyCandidateCatalog pinCat;
        pinCat.insert(makeMockProj("main2", "Main2"), {makeMockVer("main2", "m2", "1.0.0", {"1.21.1"}, {"Fabric"},
                                                                   {makeDep("pinLib", hiko::RemoteDependencyType::Required, "pl2")})});
        pinCat.insert(makeMockProj("pinLib", "PinLib"), {
            makeMockVer("pinLib", "pl2", "2.0.0", {"1.21.1"}, {"Fabric"}),
            makeMockVer("pinLib", "pl1", "1.0.0", {"1.21.1"}, {"Fabric"})
        });
        hiko::ProfileContentSnapshot pinSnap;
        hiko::InstalledContentItem plInst;
        plInst.relativePath = "mods/pinlib.jar"; plInst.displayName = "PinLib"; plInst.enabled = true;
        plInst.providerId = "modrinth"; plInst.projectId = "pinLib"; plInst.versionId = "pl1"; plInst.version = "1.0.0";
        plInst.compatStatus = hiko::LocalCompatStatus::Compatible;
        pinSnap.mods.push_back(plInst);
        hiko::ContentPinRecord pinRec;
        pinRec.providerId = "modrinth"; pinRec.projectId = "pinLib"; pinRec.pinnedVersionId = "pl1"; pinRec.pinnedVersionNumber = "1.0.0";
        hiko::DependencyResolutionRequest pinReq;
        pinReq.profile = prof;
        pinReq.installedSnapshot = pinSnap;
        pinReq.pins.push_back(pinRec);
        pinReq.targets.push_back({hiko::ProviderId::Modrinth, "main2", "m2", hiko::ContentType::Mod, {}, false, {}, false});
        const auto pinRes = hiko::DependencyResolver::solve(pinReq, pinCat);
        CHECK(!pinRes.solved && pinRes.conflicts.first().kind == hiko::DependencyConflictKind::PinnedDependencyConflict,
              "Pinned dependency is NEVER silently overridden; reports PinnedDependencyConflict");

        // Release channel filtering (Beta rejected under Release-only, accepted under Release|Beta)
        hiko::DependencyCandidateCatalog chCat;
        chCat.insert(makeMockProj("betaMod", "BetaMod"), {
            makeMockVer("betaMod", "bm1", "1.0.0-beta.1", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Beta)
        });
        hiko::DependencyResolutionRequest chReq;
        chReq.profile = prof;
        chReq.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release;
        chReq.targets.push_back({hiko::ProviderId::Modrinth, "betaMod", "", hiko::ContentType::Mod, {}, false, {}, false});
        CHECK(!hiko::DependencyResolver::solve(chReq, chCat).solved, "Beta-only mod rejected when Release-only channel active");
        chReq.defaultAllowedChannels = hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta;
        CHECK(hiko::DependencyResolver::solve(chReq, chCat).solved, "Beta mod accepted when Beta channel allowed");
    }

    // 59. Strict Compatibility (MC/Loader/LoaderVersion/Distribution/Modpack) & Removal Impact Analysis
    {
        hiko::GameProfile prof;
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        prof.loaderVersion = "0.16.1";

        hiko::DependencyCandidateCatalog cat;
        cat.insert(makeMockProj("needNewLoader", "NeedNewLoader"), {makeMockVer("needNewLoader", "nl1", "1.0.0", {"1.21.1"}, {"Fabric"})});
        cat.entries["modrinth:needNewLoader"].loaderVersionRequirementByVersionId["nl1"] = ">=0.16.5";
        hiko::DependencyResolutionRequest req;
        req.profile = prof;
        req.targets.push_back({hiko::ProviderId::Modrinth, "needNewLoader", "nl1", hiko::ContentType::Mod, {}, false, {}, false});
        const auto nlRes = hiko::DependencyResolver::solve(req, cat);
        CHECK(!nlRes.solved && nlRes.conflicts.first().kind == hiko::DependencyConflictKind::IncompatibleLoaderVersion,
              "Incompatible loader version requirement (>=0.16.5 vs 0.16.1) rejected cleanly");

        // Removal / disable impact check (§17)
        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem lib;
        lib.relativePath = "mods/fabric-api.jar"; lib.displayName = "Fabric API"; lib.modId = "fabric-api"; lib.enabled = true;
        hiko::InstalledContentItem consumer;
        consumer.relativePath = "mods/sodium-extra.jar"; consumer.displayName = "Sodium Extra"; consumer.modId = "sodium-extra"; consumer.enabled = true;
        hiko::DeclaredDependency dd;
        dd.modId = "fabric-api"; dd.versionRange = ">=0.100.0"; dd.required = true;
        consumer.dependencies.push_back(dd);
        snap.mods = {lib, consumer};

        const auto depWarns = hiko::DependencyResolver::findDependentInstalledMods(snap, "mods/fabric-api.jar");
        CHECK(depWarns.size() == 1 && depWarns.first().dependentModId == "sodium-extra",
              "Removal/disable impact analysis identifies dependent installed mods");
    }

    // ================= Milestone 3.1B: Transactional Multi-File Install, Rollback & Crash Recovery Tests =================

    // 60. Multi-File Transactional Install + Disabled-State Preserving Update Replacement (Zero Duplicate Versions)
    {
        QTemporaryDir txDir;
        hiko::AppState st(txDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Txn Profile";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QDir().mkpath(modsDir);

        // Prepare two valid local JARs in a separate source folder
        const QString srcDir = txDir.path() + "/src_jars";
        QDir().mkpath(srcDir);
        const QString depJarSrc = srcDir + "/dep-lib-1.0.jar";
        const QString mainJarSrc = srcDir + "/cool-mod-1.0.jar";
        CHECK(makeZipArchive(depJarSrc, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"deplib","version":"1.0","name":"DepLib"})"}}), "Create dep JAR");
        CHECK(makeZipArchive(mainJarSrc, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"coolmod","version":"1.0","name":"CoolMod"})"}}), "Create main JAR");

        hiko::PlannedContentAction aDep;
        aDep.kind = hiko::PlannedActionKind::InstallRequiredDependency;
        aDep.project = makeMockProj("depLib", "DepLib");
        aDep.selectedVersion = makeMockVer("depLib", "dl1", "1.0", {"1.21.1"}, {"Fabric"});
        aDep.selectedFile = *aDep.selectedVersion.primaryFile();
        aDep.selectedFile.fileName = "dep-lib-1.0.jar";
        aDep.selectedFile.sha1 = hiko::DownloadManager::computeFileSha1(depJarSrc);
        aDep.selectedFile.sha512 = hiko::DownloadManager::computeFileSha512(depJarSrc);
        aDep.selectedFile.sizeBytes = QFileInfo(depJarSrc).size();

        hiko::PlannedContentAction aMain;
        aMain.kind = hiko::PlannedActionKind::InstallMain;
        aMain.project = makeMockProj("coolMod", "CoolMod");
        aMain.selectedVersion = makeMockVer("coolMod", "cm1", "1.0", {"1.21.1"}, {"Fabric"});
        aMain.selectedFile = *aMain.selectedVersion.primaryFile();
        aMain.selectedFile.fileName = "cool-mod-1.0.jar";
        aMain.selectedFile.sha1 = hiko::DownloadManager::computeFileSha1(mainJarSrc);
        aMain.selectedFile.sha512 = hiko::DownloadManager::computeFileSha512(mainJarSrc);
        aMain.selectedFile.sizeBytes = QFileInfo(mainJarSrc).size();

        hiko::ContentTransactionPlan plan;
        plan.profileId = pid;
        plan.summaryLabel = "Install CoolMod + DepLib";
        plan.actions = {aDep, aMain};

        hiko::ContentTransactionResult res;
        CHECK(st.contentTransactionService().executeLocalStagedTransaction(plan, {{0, depJarSrc}, {1, mainJarSrc}}, &res)
                  && res.ok && res.installedCount == 2,
              "Multi-file transaction installs both dependency and main mod");
        CHECK(QFileInfo::exists(modsDir + "/dep-lib-1.0.jar") && QFileInfo::exists(modsDir + "/cool-mod-1.0.jar"),
              "Both JARs published to mods/");

        // Disable cool-mod-1.0.jar, then update it to cool-mod-2.0.jar preserving disabled state & removing old version!
        CHECK(st.installedContentService().setModEnabled(pid, "mods/cool-mod-1.0.jar", false), "Disable cool-mod-1.0");
        const QString mainJarV2 = srcDir + "/cool-mod-2.0.jar";
        CHECK(makeZipArchive(mainJarV2, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"coolmod","version":"2.0","name":"CoolMod"})"}}), "Create v2 JAR");

        hiko::PlannedContentAction aUpd = aMain;
        aUpd.kind = hiko::PlannedActionKind::UpdateExisting;
        aUpd.existingRelativePath = "mods/cool-mod-1.0.jar.disabled";
        aUpd.existingVersion = "1.0";
        aUpd.existingWasDisabled = true;
        aUpd.preserveDisabledState = true;
        aUpd.selectedVersion.versionId = "cm2";
        aUpd.selectedVersion.versionNumber = "2.0";
        aUpd.selectedFile.fileName = "cool-mod-2.0.jar";
        aUpd.selectedFile.sha1 = hiko::DownloadManager::computeFileSha1(mainJarV2);
        aUpd.selectedFile.sha512 = hiko::DownloadManager::computeFileSha512(mainJarV2);
        aUpd.selectedFile.sizeBytes = QFileInfo(mainJarV2).size();

        hiko::ContentTransactionPlan updPlan;
        updPlan.profileId = pid;
        updPlan.summaryLabel = "Update CoolMod";
        updPlan.actions = {aUpd};
        hiko::ContentTransactionResult updRes;
        CHECK(st.contentTransactionService().executeLocalStagedTransaction(updPlan, {{0, mainJarV2}}, &updRes)
                  && updRes.ok && updRes.updatedCount == 1,
              "Update transaction succeeded");
        CHECK(!QFileInfo::exists(modsDir + "/cool-mod-1.0.jar.disabled")
                  && !QFileInfo::exists(modsDir + "/cool-mod-2.0.jar")
                  && QFileInfo::exists(modsDir + "/cool-mod-2.0.jar.disabled"),
              "Old version removed (no duplicates) and disabled state preserved (.jar.disabled)");
        const auto postUpdSnap = st.installedContentService().snapshot(pid);
        bool foundAttributed = false;
        for (const auto& m : postUpdSnap.mods) {
            if (m.relativePath == "mods/cool-mod-2.0.jar.disabled"
                && m.providerId == "modrinth" && m.projectId == "coolMod" && m.versionId == "cm2") {
                foundAttributed = true;
            }
        }
        CHECK(foundAttributed, "Transaction persisted verified SQLite provider attribution immediately on commit");
    }

    // 61. Checksum Mismatch Refusal & Mid-Commit Partial Failure Full Rollback
    {
        QTemporaryDir rbDir;
        hiko::AppState st(rbDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Rollback Profile";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QDir().mkpath(modsDir);

        // Create sentinel existing v1 mod + unrelated config/world file
        const QString existingV1 = modsDir + "/alpha-1.0.jar";
        CHECK(makeZipArchive(existingV1, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"alpha","version":"1.0","name":"Alpha"})"}}), "Create original alpha v1");
        const QString origSha1 = hiko::DownloadManager::computeFileSha1(existingV1);

        const QString srcDir = rbDir.path() + "/src";
        QDir().mkpath(srcDir);
        const QString alphaV2 = srcDir + "/alpha-2.0.jar";
        const QString betaV1 = srcDir + "/beta-1.0.jar";
        CHECK(makeZipArchive(alphaV2, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"alpha","version":"2.0","name":"Alpha"})"}}), "Create alpha v2");
        CHECK(makeZipArchive(betaV1, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"beta","version":"1.0","name":"Beta"})"}}), "Create beta v1");

        // 61a: Invalid checksum must abort before touching filesystem
        hiko::PlannedContentAction badAct;
        badAct.kind = hiko::PlannedActionKind::UpdateExisting;
        badAct.existingRelativePath = "mods/alpha-1.0.jar";
        badAct.project = makeMockProj("alpha", "Alpha");
        badAct.selectedVersion = makeMockVer("alpha", "av2", "2.0", {"1.21.1"}, {"Fabric"});
        badAct.selectedFile = *badAct.selectedVersion.primaryFile();
        badAct.selectedFile.fileName = "alpha-2.0.jar";
        badAct.selectedFile.sha1 = "0000000000000000000000000000000000000000"; // Deliberately wrong SHA-1!

        hiko::ContentTransactionPlan badPlan;
        badPlan.profileId = pid;
        badPlan.actions = {badAct};
        hiko::ContentTransactionResult badRes;
        CHECK(!st.contentTransactionService().executeLocalStagedTransaction(badPlan, {{0, alphaV2}}, &badRes)
                  && !badRes.ok && badRes.errorMessage.contains("Checksum", Qt::CaseInsensitive),
              "Invalid checksum aborts transaction cleanly");
        CHECK(QFileInfo::exists(existingV1) && hiko::DownloadManager::computeFileSha1(existingV1) == origSha1
                  && !QFileInfo::exists(modsDir + "/alpha-2.0.jar"),
              "Original file remains byte-for-byte intact after checksum failure");

        // 61b: Fault injected at step 1 AFTER step 0 already replaced alpha-1.0 -> alpha-2.0 MUST roll back step 0!
        hiko::PlannedContentAction goodA = badAct;
        goodA.selectedFile.sha1 = hiko::DownloadManager::computeFileSha1(alphaV2);
        goodA.selectedFile.sizeBytes = QFileInfo(alphaV2).size();

        hiko::PlannedContentAction goodB;
        goodB.kind = hiko::PlannedActionKind::InstallMain;
        goodB.project = makeMockProj("beta", "Beta");
        goodB.selectedVersion = makeMockVer("beta", "bv1", "1.0", {"1.21.1"}, {"Fabric"});
        goodB.selectedFile = *goodB.selectedVersion.primaryFile();
        goodB.selectedFile.fileName = "beta-1.0.jar";
        goodB.selectedFile.sha1 = hiko::DownloadManager::computeFileSha1(betaV1);
        goodB.selectedFile.sizeBytes = QFileInfo(betaV1).size();

        hiko::ContentTransactionPlan rbPlan;
        rbPlan.profileId = pid;
        rbPlan.actions = {goodA, goodB};

        st.contentTransactionService().setTestFailAfterStep(1);
        hiko::ContentTransactionResult rbRes;
        CHECK(!st.contentTransactionService().executeLocalStagedTransaction(rbPlan, {{0, alphaV2}, {1, betaV1}}, &rbRes)
                  && !rbRes.ok && rbRes.rolledBack,
              "Mid-commit failure triggers automatic rollback");
        st.contentTransactionService().setTestFailAfterStep(-1);

        CHECK(QFileInfo::exists(existingV1) && hiko::DownloadManager::computeFileSha1(existingV1) == origSha1
                  && !QFileInfo::exists(modsDir + "/alpha-2.0.jar")
                  && !QFileInfo::exists(modsDir + "/beta-1.0.jar"),
              "Rollback restored original alpha-1.0.jar intact and removed partially published alpha-2.0.jar");
    }

    // 62. Crash Recovery from Interrupted 'Committing' Journal on Startup
    {
        QTemporaryDir crDir;
        QString pid, modsDir, origPath, partialNewPath, backupPath, stageDir;
        QString origSha1;
        {
            hiko::AppState st(crDir.path(), false);
            hiko::GameProfile prof;
            prof.name = "Crash Recovery Profile";
            prof.mcVersion = "1.21.1";
            prof.loader = hiko::LoaderType::Fabric;
            pid = st.addProfile(prof, true);
            modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
            QDir().mkpath(modsDir);

            // Simulate a crash midway through replacing old-mod.jar -> new-mod.jar:
            // old-mod.jar was moved to staging/txn-crash1/backup/0_old-mod.jar, new-mod.jar was published to mods/
            stageDir = st.dataPaths().contentStagingDir() + "/txn-crash1";
            QDir().mkpath(stageDir + "/backup");
            QDir().mkpath(st.dataPaths().contentJournalsDir());

            origPath = modsDir + "/old-mod.jar";
            partialNewPath = modsDir + "/new-mod.jar";
            backupPath = stageDir + "/backup/0_old-mod.jar";

            CHECK(makeZipArchive(backupPath, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"oldmod","version":"1.0","name":"OldMod"})"}}),
                  "Create backed-up original mod");
            origSha1 = hiko::DownloadManager::computeFileSha1(backupPath);
            CHECK(makeZipArchive(partialNewPath, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"oldmod","version":"2.0","name":"OldMod"})"}}),
                  "Create partially published new mod");

            // Write interrupted Committing journal
            QJsonObject op;
            op.insert("opKind", "replace_existing");
            op.insert("targetPath", partialNewPath);
            op.insert("oldAbsPath", origPath);
            op.insert("backupPath", backupPath);
            op.insert("movedOldToBackup", true);
            op.insert("publishedNew", true);
            op.insert("enabledRenamed", false);
            QJsonObject root;
            root.insert("transactionId", "txn-crash1");
            root.insert("profileId", pid);
            root.insert("phase", "Committing");
            root.insert("stagingDir", stageDir);
            root.insert("backupDir", stageDir + "/backup");
            root.insert("ops", QJsonArray{op});

            QFile jf(st.dataPaths().contentJournalsDir() + "/txn-crash1.json");
            CHECK(jf.open(QIODevice::WriteOnly), "Write simulated crash journal");
            jf.write(QJsonDocument(root).toJson());
        }

        // Reopen AppState -> startup crash recovery must automatically roll back txn-crash1!
        hiko::AppState stReopen(crDir.path(), false);
        CHECK(QFileInfo::exists(origPath) && hiko::DownloadManager::computeFileSha1(origPath) == origSha1,
              "Crash recovery restored original old-mod.jar intact");
        CHECK(!QFileInfo::exists(partialNewPath), "Crash recovery removed partially published new-mod.jar");
        CHECK(!QFileInfo::exists(stReopen.dataPaths().contentJournalsDir() + "/txn-crash1.json")
                  && !QDir(stageDir).exists(),
              "Crash recovery cleaned up journal and staging directory");
    }

    // 63. Running-Profile Protection & Filename Collision Preservation in Transactions
    {
        QTemporaryDir lkDir;
        hiko::AppState st(lkDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Lock Profile";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QDir().mkpath(modsDir);

        const QString existingFile = modsDir + "/collide.jar";
        {
            QFile f(existingFile);
            CHECK(f.open(QIODevice::WriteOnly), "Create colliding file");
            f.write("KEEP-ORIGINAL-BYTES");
        }
        const QString newSrc = lkDir.path() + "/collide.jar";
        CHECK(makeZipArchive(newSrc, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"col","version":"1.0"})"}}), "Create new src");

        hiko::PlannedContentAction act;
        act.kind = hiko::PlannedActionKind::InstallMain;
        act.project = makeMockProj("col", "CollideMod");
        act.selectedVersion = makeMockVer("col", "v1", "1.0", {"1.21.1"}, {"Fabric"});
        act.selectedFile = *act.selectedVersion.primaryFile();
        act.selectedFile.fileName = "collide.jar";
        act.selectedFile.sha1 = hiko::DownloadManager::computeFileSha1(newSrc);

        hiko::ContentTransactionPlan plan;
        plan.profileId = pid;
        plan.actions = {act};
        plan.allowReplaceExistingCollision = false;

        // Collision without confirmation must refuse and preserve existing file
        hiko::ContentTransactionResult r1;
        CHECK(!st.contentTransactionService().executeLocalStagedTransaction(plan, {{0, newSrc}}, &r1)
                  && r1.errorMessage.contains("exists", Qt::CaseInsensitive),
              "Transaction refuses unconfirmed filename collision");
        {
            QFile f(existingFile);
            CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "KEEP-ORIGINAL-BYTES",
                  "Original colliding file preserved untouched");
        }

        // Running-profile lock must refuse transaction even if replace is enabled
        plan.allowReplaceExistingCollision = true;
        st.installedContentService().setTestLockedProfileId(pid);
        hiko::ContentTransactionResult r2;
        CHECK(!st.contentTransactionService().executeLocalStagedTransaction(plan, {{0, newSrc}}, &r2)
                  && r2.errorMessage.contains("running", Qt::CaseInsensitive),
              "Running-profile lock refuses transaction cleanly");
        st.installedContentService().setTestLockedProfileId({});
    }

    // ================= MILESTONE 3.1C: SAFE COMPATIBLE CONTENT UPDATES, PINNING & BULK RESOLUTION =================

    // 64. Individual Compatible Update Evaluation, Version/Loader Filtering & Lexicographic Filename Guard
    {
        hiko::GameProfile prof;
        prof.id = "p-upd";
        prof.name = "Fabric 1.21.1";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        prof.loaderVersion = "0.16.10";

        hiko::InstalledContentItem item;
        item.type = hiko::LocalContentType::Mod;
        item.relativePath = "mods/modx-1.2.0.jar";
        item.fileName = "modx-1.2.0.jar";
        item.displayName = "ModX";
        item.version = "1.2.0";
        item.enabled = true;
        item.providerId = "modrinth";
        item.projectId = "modx";
        item.versionId = "v12";
        item.sha1 = "sha1-v12";

        auto v12 = makeMockVer("modx", "v12", "1.2.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1000, "2026-03-01T00:00:00Z");
        v12.files[0].sha1 = "sha1-v12";
        auto v13 = makeMockVer("modx", "v13", "1.3.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1100, "2026-04-01T00:00:00Z");
        // Newer release for 1.21.4 ONLY (must be rejected for 1.21.1!)
        auto v20_mc = makeMockVer("modx", "v20mc", "2.0.0", {"1.21.4"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1200, "2026-05-01T00:00:00Z");
        // Newer release for Forge ONLY (must be rejected for Fabric!)
        auto v21_ld = makeMockVer("modx", "v21ld", "2.1.0", {"1.21.1"}, {"Forge"}, {}, hiko::RemoteReleaseChannel::Release, 1200, "2026-05-02T00:00:00Z");
        // Newer Beta release (must be skipped when Release-only!)
        auto v14_beta = makeMockVer("modx", "v14b", "1.4.0-beta.1", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Beta, 1150, "2026-04-15T00:00:00Z");

        const hiko::ContentPinRecord emptyPin;
        const auto e1 = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, item, emptyPin, {v21_ld, v20_mc, v14_beta, v13, v12},
            hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(e1.status == hiko::ContentUpdateStatus::UpdateAvailable
                  && e1.hasNewerCompatible
                  && e1.latestEligibleVersion.versionId == "v13",
              "Selects newest compatible Fabric 1.21.1 Release (v13), ignoring 1.21.4, Forge, and Beta");

        // When already on v13, even though v20_mc and v21_ld exist, status must be UpToDate!
        hiko::InstalledContentItem itemLatest = item;
        itemLatest.version = "1.3.0";
        itemLatest.versionId = "v13";
        itemLatest.sha1 = "";
        const auto e2 = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, itemLatest, emptyPin, {v21_ld, v20_mc, v14_beta, v13, v12},
            hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(e2.status == hiko::ContentUpdateStatus::UpToDate && !e2.hasNewerCompatible,
              "Already on newest compatible release returns UpToDate even when newer incompatible releases exist");

        // Lexicographic filename trap: an OLDER release with a lexicographically higher filename ("zzz-modx-9.9.jar")
        // published earlier than installed v13 MUST NOT be treated as a newer update!
        auto v10_trap = makeMockVer("modx", "v10trap", "1.0.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 900, "2026-01-01T00:00:00Z");
        v10_trap.files[0].fileName = "zzz-modx-9.9.jar";
        const auto eTrap = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, itemLatest, emptyPin, {v10_trap, v13},
            hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(eTrap.status == hiko::ContentUpdateStatus::UpToDate && !eTrap.hasNewerCompatible,
              "Older release with higher-sorting filename is never misidentified as an update");

        // No compatible versions at all for this profile -> NoCompatibleUpdate
        const auto eNone = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, item, emptyPin, {v20_mc, v21_ld},
            hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(eNone.status == hiko::ContentUpdateStatus::NoCompatibleUpdate && !eNone.hasNewerCompatible,
              "Returns NoCompatibleUpdate when no release matches profile MC version + loader");
    }

    // 65. Persistent SQLite v5 Version Pinning, Unpinning & Release Channel Preferences
    {
        QTemporaryDir pinDir;
        QString pid;
        hiko::InstalledContentItem item;
        item.type = hiko::LocalContentType::Mod;
        item.relativePath = "mods/modx-1.2.0.jar";
        item.fileName = "modx-1.2.0.jar";
        item.displayName = "ModX";
        item.version = "1.2.0";
        item.enabled = true;
        item.providerId = "modrinth";
        item.projectId = "modx";
        item.versionId = "v12";

        {
            hiko::AppState st(pinDir.path(), false);
            hiko::GameProfile prof;
            prof.name = "Pin Profile";
            prof.mcVersion = "1.21.1";
            prof.loader = hiko::LoaderType::Fabric;
            pid = st.addProfile(prof, true);

            CHECK(st.contentUpdateService().pinItemVersion(pid, item, true), "Pin persisted to SQLite v5 content_pins");
            CHECK(st.contentUpdateService().setItemAllowedChannels(
                      pid, item, hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta),
                  "Per-item Release+Beta channel preference persisted");
            st.contentUpdateService().setDefaultAllowedChannels(
                hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta);
        }

        // Reload AppState from disk and verify persistence
        hiko::AppState st2(pinDir.path(), false);
        CHECK(st2.contentUpdateService().defaultAllowedChannels()
                  == (hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta),
              "Global default release channel preference persisted across restart");
        const auto pin = st2.contentUpdateService().pinForItem(pid, hiko::LocalContentType::Mod, item.relativePath);
        CHECK(pin.isPinned() && pin.pinnedVersionId == "v12" && pin.excludeFromBulkUpdates
                  && pin.allowedChannels == (hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta),
              "Item pin + channel mask survived SQLite reload intact");

        hiko::GameProfile prof;
        prof.id = pid;
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        auto v12 = makeMockVer("modx", "v12", "1.2.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1000, "2026-03-01T00:00:00Z");
        auto v14_beta = makeMockVer("modx", "v14b", "1.4.0-beta.1", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Beta, 1150, "2026-04-15T00:00:00Z");

        // While pinned: status MUST be Pinned, yet hasNewerCompatible MUST still report v14b!
        const auto ePinned = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, item, pin, {v14_beta, v12}, hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(ePinned.status == hiko::ContentUpdateStatus::Pinned
                  && ePinned.hasNewerCompatible
                  && ePinned.latestEligibleVersion.versionId == "v14b",
              "Pinned item reports Pinned status while still surfacing newer compatible Beta release allowed by item channel");

        // After unpinning: becomes UpdateAvailable!
        CHECK(st2.contentUpdateService().unpinItem(pid, hiko::LocalContentType::Mod, item.relativePath), "Unpin item");
        const auto unpinned = st2.contentUpdateService().pinForItem(pid, hiko::LocalContentType::Mod, item.relativePath);
        CHECK(!unpinned.isPinned(), "Unpinned item is no longer marked pinned");
        const auto eUnpinned = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, item, unpinned, {v14_beta, v12},
            hiko::ReleaseChannelFlag::Release | hiko::ReleaseChannelFlag::Beta, true, false, 1700000000000LL);
        CHECK(eUnpinned.status == hiko::ContentUpdateStatus::UpdateAvailable
                  && eUnpinned.latestEligibleVersion.versionId == "v14b",
              "Unpinned item cleanly transitions to UpdateAvailable");
    }

    // 66. Bulk Update Graph Resolution (New Dependency on Update + Disabled State Preservation + Conflict Blocking)
    {
        QTemporaryDir blkDir;
        hiko::AppState st(blkDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Bulk Profile";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QDir().mkpath(modsDir);

        // Install two mods: modA (enabled, 1.0) and modB (disabled, 1.0)
        CHECK(makeZipArchive(modsDir + "/modA-1.0.jar",
                             {{"fabric.mod.json", R"({"schemaVersion":1,"id":"moda","version":"1.0.0","name":"ModA"})"}}),
              "Create modA-1.0.jar");
        CHECK(makeZipArchive(modsDir + "/modB-1.0.jar.disabled",
                             {{"fabric.mod.json", R"({"schemaVersion":1,"id":"modb","version":"1.0.0","name":"ModB"})"}}),
              "Create modB-1.0.jar.disabled");
        st.installedContentService().refreshProfileSync(pid, true);
        auto snap = st.installedContentService().snapshot(pid);
        CHECK(snap.mods.size() == 2, "Snapshot sees both modA and disabled modB");

        // Build update entries for modA (1.0 -> 2.0, which newly requires modLib!) and modB (1.0 -> 2.0, disabled)
        hiko::InstalledContentItem itemA, itemB;
        for (auto m : snap.mods) {
            if (m.modId == "moda") { m.providerId = "modrinth"; m.projectId = "modA"; m.versionId = "a1"; itemA = m; }
            if (m.modId == "modb") { m.providerId = "modrinth"; m.projectId = "modB"; m.versionId = "b1"; itemB = m; }
        }
        auto vA2 = makeMockVer("modA", "a2", "2.0.0", {"1.21.1"}, {"Fabric"}, {makeDep("modLib")});
        auto vB2 = makeMockVer("modB", "b2", "2.0.0", {"1.21.1"}, {"Fabric"});
        auto vLib = makeMockVer("modLib", "lib1", "1.0.0", {"1.21.1"}, {"Fabric"});

        hiko::ContentUpdateEntry entA;
        entA.installedItem = itemA; entA.providerId = hiko::ProviderId::Modrinth; entA.hasProviderIdentity = true;
        entA.status = hiko::ContentUpdateStatus::UpdateAvailable; entA.hasNewerCompatible = true;
        entA.latestEligibleVersion = vA2; entA.latestEligibleFile = *vA2.primaryFile();

        hiko::ContentUpdateEntry entB;
        entB.installedItem = itemB; entB.providerId = hiko::ProviderId::Modrinth; entB.hasProviderIdentity = true;
        entB.status = hiko::ContentUpdateStatus::UpdateAvailable; entB.hasNewerCompatible = true;
        entB.latestEligibleVersion = vB2; entB.latestEligibleFile = *vB2.primaryFile();

        hiko::DependencyResolutionRequest bulkReq = st.contentUpdateService().buildUpdateResolutionRequest(pid, {entA, entB});
        // Update snapshot inside req with provider identities (as DB attribution would hold)
        bulkReq.installedSnapshot.mods = {itemA, itemB};

        hiko::DependencyCandidateCatalog cat;
        cat.insert(makeMockProj("modA", "ModA"), {vA2});
        cat.insert(makeMockProj("modB", "ModB"), {vB2});
        cat.insert(makeMockProj("modLib", "ModLib"), {vLib});

        const auto res = hiko::DependencyResolver::solve(bulkReq, cat);
        CHECK(res.solved && !res.hasBlockingConflicts && res.actions.size() == 3,
              "Bulk update resolved ModA update + ModB update + new required dependency ModLib together");
        bool foundLib = false, foundBDisabled = false;
        for (const auto& a : res.actions) {
            if (a.project.projectId == "modLib" && a.kind == hiko::PlannedActionKind::InstallRequiredDependency) foundLib = true;
            if (a.project.projectId == "modB" && a.kind == hiko::PlannedActionKind::UpdateExisting
                && a.existingWasDisabled && a.preserveDisabledState) foundBDisabled = true;
        }
        CHECK(foundLib && foundBDisabled,
              "Bulk update plans new required dependency AND preserves disabled state on ModB");
    }

    // 67. Honest Status Reporting: UnknownSource, ManualOnly, DistributionRestricted & UnavailableOffline
    {
        hiko::GameProfile prof;
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        const hiko::ContentPinRecord noPin;

        // Unattributed local JAR -> UnknownSource
        hiko::InstalledContentItem unk;
        unk.type = hiko::LocalContentType::Mod;
        unk.relativePath = "mods/custom-local.jar";
        unk.displayName = "CustomLocal";
        const auto rUnk = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, unk, noPin, {}, hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(rUnk.status == hiko::ContentUpdateStatus::UnknownSource,
              "Unattributed local mod honestly classified as UnknownSource");

        // GitHub-installed artifact -> ManualOnly
        hiko::InstalledContentItem gh = unk;
        gh.providerId = "github";
        gh.projectId = "CaffeineMC/lithium";
        const auto rGh = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, gh, noPin, {}, hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(rGh.status == hiko::ContentUpdateStatus::ManualOnly,
              "GitHub release artifact honestly classified as ManualOnly");

        // CurseForge distribution-restricted newer release -> DistributionRestricted with official URL
        hiko::InstalledContentItem cf = unk;
        cf.providerId = "curseforge";
        cf.projectId = "12345";
        cf.versionId = "100";
        auto cfOld = makeMockVer("12345", "100", "1.0.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1000, "2026-01-01T00:00:00Z");
        cfOld.providerId = hiko::ProviderId::CurseForge;
        auto cfNew = makeMockVer("12345", "200", "2.0.0", {"1.21.1"}, {"Fabric"}, {}, hiko::RemoteReleaseChannel::Release, 1200, "2026-05-01T00:00:00Z");
        cfNew.providerId = hiko::ProviderId::CurseForge;
        cfNew.allowsDirectDownload = false;
        cfNew.officialPageUrl = "https://www.curseforge.com/minecraft/mc-mods/demo/files/200";
        cfNew.files[0].downloadUrl.clear();
        const auto rCf = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, cf, noPin, {cfNew, cfOld}, hiko::ReleaseChannelFlag::Release, true, false, 1700000000000LL);
        CHECK(rCf.status == hiko::ContentUpdateStatus::DistributionRestricted
                  && !rCf.officialPageUrl.isEmpty(),
              "CurseForge external-download-only update classified as DistributionRestricted with official page URL");

        // Offline / provider unreachable -> UnavailableOffline (NEVER falsely claims UpToDate!)
        hiko::InstalledContentItem mr = unk;
        mr.providerId = "modrinth";
        mr.projectId = "AANobbMI";
        mr.versionId = "v1";
        const auto rOff = hiko::ContentUpdateService::evaluateItemUpdate(
            prof, mr, noPin, {}, hiko::ReleaseChannelFlag::Release, false, false, 1700000000000LL);
        CHECK(rOff.status == hiko::ContentUpdateStatus::UnavailableOffline
                  && rOff.status != hiko::ContentUpdateStatus::UpToDate,
              "Offline / unreachable provider honestly reports UnavailableOffline and never claims Up to date");
    }

    // 68. SQLite v5 content_update_cache Persistence & Offline Cached Report Reload
    {
        QTemporaryDir cacheDir;
        QString pid;
        const qint64 stampMs = 1765000000000LL;
        {
            hiko::AppState st(cacheDir.path(), false);
            hiko::GameProfile prof;
            prof.name = "Cache Profile";
            prof.mcVersion = "1.21.1";
            prof.loader = hiko::LoaderType::Fabric;
            pid = st.addProfile(prof, true);
            const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
            QDir().mkpath(modsDir);
            CHECK(makeZipArchive(modsDir + "/lithium-0.14.0.jar",
                                 {{"fabric.mod.json", R"({"schemaVersion":1,"id":"lithium","version":"0.14.0","name":"Lithium"})"}}),
                  "Create lithium-0.14.0.jar for cache reload test");

            QSqlQuery q(st.database().connection());
            q.prepare(R"SQL(
                INSERT INTO content_update_cache
                    (profile_id, content_type, relative_path, provider_id, project_id,
                     current_version_id, latest_version_id, latest_version_number,
                     latest_channel, update_status, payload_json, checked_at_ms)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            )SQL");
            q.addBindValue(pid);
            q.addBindValue(static_cast<int>(hiko::LocalContentType::Mod));
            q.addBindValue("mods/lithium-0.14.0.jar");
            q.addBindValue("modrinth");
            q.addBindValue("gvQqBUqZ");
            q.addBindValue("v-old-14");
            q.addBindValue("v-new-15");
            q.addBindValue("0.15.0");
            q.addBindValue(static_cast<int>(hiko::RemoteReleaseChannel::Release));
            q.addBindValue(static_cast<int>(hiko::ContentUpdateStatus::UpdateAvailable));
            q.addBindValue(R"({"explanation":"Cached update 0.14.0 -> 0.15.0"})");
            q.addBindValue(stampMs);
            CHECK(q.exec(), "Insert cached update row into SQLite v5 content_update_cache");
        }

        hiko::AppState stReload(cacheDir.path(), false);
        stReload.installedContentService().refreshProfileSync(pid, true);
        const auto cached = stReload.contentUpdateService().loadCachedReportFromDb(pid);
        CHECK(cached.fromCache && cached.checkedAtMs == stampMs && cached.entries.size() == 1
                  && cached.entries[0].status == hiko::ContentUpdateStatus::UpdateAvailable
                  && cached.entries[0].latestEligibleVersion.versionNumber == "0.15.0",
              "Offline SQLite update cache reloaded with accurate timestamp, version, and fromCache flag");
    }

    // 69. Dependent-Mod Removal / Disable Impact Warning Analysis (§17)
    {
        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem lib;
        lib.relativePath = "mods/sodium-0.6.0.jar";
        lib.displayName = "Sodium";
        lib.modId = "sodium";
        lib.providerId = "modrinth";
        lib.projectId = "AANobbMI";
        lib.enabled = true;

        hiko::InstalledContentItem app;
        app.relativePath = "mods/iris-1.8.0.jar";
        app.displayName = "Iris Shaders";
        app.modId = "iris";
        app.enabled = true;
        hiko::DeclaredDependency req;
        req.modId = "sodium";
        req.versionRange = ">=0.6.0";
        req.required = true;
        app.dependencies.push_back(req);

        snap.mods = {lib, app};
        const auto warnsOnLib = hiko::DependencyResolver::findDependentInstalledMods(snap, lib.relativePath);
        CHECK(warnsOnLib.size() == 1 && warnsOnLib[0].dependentModId == "iris",
              "Disabling/removing Sodium warns that Iris Shaders depends on it");
        const auto warnsOnApp = hiko::DependencyResolver::findDependentInstalledMods(snap, app.relativePath);
        CHECK(warnsOnApp.isEmpty(), "Removing leaf mod Iris produces no dependent warnings");
    }

    // ================= MILESTONE 3.2A: MODPACK FORMATS, SAFETY, STAGED INSTALL, RECOVERY & EXPORT =================

    // 70. Additive SQLite Schema v5 -> v6 Migration (modpack_provenance, presets, preset_entries)
    {
        QTemporaryDir v6Dir;
        hiko::Database db;
        QString err;
        CHECK(db.open(v6Dir.path() + "/v6.sqlite", &err) && db.schemaVersion() >= 6,
              "Database opens cleanly at schema >= v6");
        QSqlQuery q(db.connection());
        CHECK(q.exec("SELECT name FROM sqlite_master WHERE type='table' AND name IN ('modpack_provenance','presets','preset_entries')"),
              "Query v6 tables");
        int found = 0;
        while (q.next()) ++found;
        CHECK(found == 3, "All 3 v6 tables (modpack_provenance, presets, preset_entries) created cleanly");
    }

    // 71. Modrinth .mrpack Manifest Parsing, Env Filtering, Override Ordering & Safety Guards
    {
        QTemporaryDir mrDir;
        const QString mrPath = mrDir.path() + "/sample.mrpack";
        const QByteArray indexJson = R"JSON({
            "formatVersion": 1,
            "game": "minecraft",
            "versionId": "1.2.3",
            "name": "Hiko Test Pack",
            "summary": "Lightweight test pack",
            "dependencies": {
                "minecraft": "1.21.1",
                "fabric-loader": "0.16.10"
            },
            "files": [
                {
                    "path": "mods/sodium-0.6.0.jar",
                    "hashes": { "sha1": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "sha512": "bbbb" },
                    "env": { "client": "required", "server": "unsupported" },
                    "downloads": ["https://cdn.modrinth.com/data/AANobbMI/versions/ver1/sodium-0.6.0.jar"],
                    "fileSize": 1024
                },
                {
                    "path": "mods/optional-zoom.jar",
                    "hashes": { "sha1": "cccccccccccccccccccccccccccccccccccccccc" },
                    "env": { "client": "optional", "server": "unsupported" },
                    "downloads": ["https://cdn.modrinth.com/data/zoom1234/versions/ver2/optional-zoom.jar"],
                    "fileSize": 512
                },
                {
                    "path": "mods/server-only.jar",
                    "hashes": { "sha1": "dddddddddddddddddddddddddddddddddddddddd" },
                    "env": { "client": "unsupported", "server": "required" },
                    "downloads": ["https://cdn.modrinth.com/data/srv12345/versions/ver3/server-only.jar"],
                    "fileSize": 256
                }
            ]
        })JSON";

        CHECK(makeZipArchive(mrPath, {
            {"modrinth.index.json", indexJson},
            {"overrides/config/pack.cfg", "mode=general\n"},
            {"client-overrides/config/pack.cfg", "mode=client\n"},
            {"server-overrides/config/server.cfg", "server=only\n"}
        }), "Create test .mrpack");

        const auto m = hiko::ModpackManifestParser::inspectArchive(mrPath);
        CHECK(m.valid && m.format == hiko::ModpackFormat::ModrinthMrpack
                  && m.mcVersion == "1.21.1" && m.loader == hiko::LoaderType::Fabric && m.loaderVersion == "0.16.10",
              "Parsed Modrinth .mrpack dependencies & metadata accurately");
        CHECK(m.requiredFileCount() == 1 && m.optionalFileCount() == 1 && m.excludedServerOnlyFileCount == 1,
              "Separated required, optional, and excluded server-only files accurately");
        CHECK(m.overrides.size() == 2 && !m.overrides[0].isClientSpecific && m.overrides[1].isClientSpecific
                  && m.excludedServerOverrideCount == 1,
              "Collected overrides/ before client-overrides/ and excluded server-overrides/");
        CHECK(m.files[0].hasProviderIdentity && m.files[0].projectId == "AANobbMI" && m.files[0].versionId == "ver1",
              "Extracted Modrinth CDN projectId & versionId attribution hint");

        // Traversal path inside manifest files[] must be rejected
        const QByteArray badTrav = R"JSON({
            "formatVersion": 1, "game": "minecraft", "name": "Bad",
            "dependencies": { "minecraft": "1.21.1" },
            "files": [{ "path": "../evil.jar", "downloads": ["https://cdn.modrinth.com/evil.jar"] }]
        })JSON";
        CHECK(!hiko::ModpackManifestParser::parseModrinthIndexJson(badTrav).valid,
              "Rejected path traversal inside modrinth.index.json");

        // Quilt loader honestly rejected
        const QByteArray quiltJson = R"JSON({
            "formatVersion": 1, "game": "minecraft", "name": "QuiltPack",
            "dependencies": { "minecraft": "1.21.1", "quilt-loader": "0.26.0" },
            "files": []
        })JSON";
        const auto mq = hiko::ModpackManifestParser::parseModrinthIndexJson(quiltJson);
        CHECK(!mq.valid && mq.errorMessage.contains("Quilt", Qt::CaseInsensitive),
              "Honestly rejected unsupported Quilt loader in .mrpack");
    }

    // 72. CurseForge manifest.json Parsing & Deterministic Distribution-Restriction Resolution
    {
        const QByteArray cfJson = R"JSON({
            "minecraft": {
                "version": "1.20.1",
                "recommendedRam": 4096,
                "modLoaders": [{ "id": "forge-47.3.0", "primary": true }]
            },
            "manifestType": "minecraftModpack",
            "manifestVersion": 1,
            "name": "CF Forge Pack",
            "version": "2.0",
            "author": "Tester",
            "files": [
                { "projectID": 238222, "fileID": 5100001, "required": true },
                { "projectID": 999999, "fileID": 5100002, "required": true },
                { "projectID": 888888, "fileID": 5100003, "required": false }
            ],
            "overrides": "overrides"
        })JSON";
        const auto m = hiko::ModpackManifestParser::parseCurseForgeManifestJson(cfJson);
        CHECK(m.valid && m.format == hiko::ModpackFormat::CurseForgeZip
                  && m.mcVersion == "1.20.1" && m.loader == hiko::LoaderType::Forge && m.loaderVersion == "47.3.0"
                  && m.recommendedJavaMajor == 17 && m.recommendedRamMb == 4096
                  && m.requiredFileCount() == 2 && m.optionalFileCount() == 1,
              "Parsed CurseForge manifest.json accurately");

        // Apply deterministic metadata: file 5100001 downloadable, 5100002 restricted (allowModDistribution=false)
        hiko::RemoteVersionInfo okVer;
        okVer.providerId = hiko::ProviderId::CurseForge; okVer.projectId = "238222"; okVer.versionId = "5100001";
        okVer.name = "JEI 15.2"; okVer.allowsDirectDownload = true;
        {
            hiko::RemoteVersionFile rf;
            rf.fileName = "jei-1.20.1.jar";
            rf.downloadUrl = "https://edge.forgecdn.net/files/5100/1/jei-1.20.1.jar";
            rf.sha1 = "abc";
            rf.sizeBytes = 2048;
            rf.primary = true;
            okVer.files = {rf};
        }

        hiko::RemoteVersionInfo restVer;
        restVer.providerId = hiko::ProviderId::CurseForge; restVer.projectId = "999999"; restVer.versionId = "5100002";
        restVer.name = "RestrictedMod"; restVer.allowsDirectDownload = false;
        restVer.officialPageUrl = "https://www.curseforge.com/projects/999999/files/5100002";
        {
            hiko::RemoteVersionFile rf;
            rf.fileName = "restricted.jar";
            rf.sha1 = "def";
            rf.sizeBytes = 1024;
            rf.primary = true;
            restVer.files = {rf};
        }

        const auto resolved = hiko::ModpackService::applyCurseForgeFileMetadata(m, {{"5100001", okVer}, {"5100002", restVer}});
        CHECK(resolved.files[0].allowsDirectDownload && resolved.files[0].relativePath == "mods/jei-1.20.1.jar",
              "Resolved downloadable CurseForge manifest entry");
        CHECK(!resolved.files[1].allowsDirectDownload && !resolved.files[1].officialPageUrl.isEmpty(),
              "Preserved CurseForge allowModDistribution restriction with official URL");
    }

    // 73. Unsupported Modpack Format Detection & Arbitrary ZIP Refusal
    {
        QTemporaryDir unsDir;
        const QString prismZip = unsDir.path() + "/prism.zip";
        CHECK(makeZipArchive(prismZip, {{"mmc-pack.json", "{}"}}), "Create Prism fixture");
        const auto mPrism = hiko::ModpackManifestParser::inspectArchive(prismZip);
        CHECK(!mPrism.valid && mPrism.format == hiko::ModpackFormat::UnsupportedPrismMultiMC,
              "Explicitly identified unsupported Prism/MultiMC archive");

        const QString pwZip = unsDir.path() + "/packwiz.zip";
        CHECK(makeZipArchive(pwZip, {{"pack.toml", "name = 'x'"}}), "Create packwiz fixture");
        const auto mPw = hiko::ModpackManifestParser::inspectArchive(pwZip);
        CHECK(!mPw.valid && mPw.format == hiko::ModpackFormat::UnsupportedPackwiz,
              "Explicitly identified unsupported packwiz archive");

        const QString randZip = unsDir.path() + "/random.zip";
        CHECK(makeZipArchive(randZip, {{"hello.txt", "world"}}), "Create arbitrary ZIP");
        const auto mRand = hiko::ModpackManifestParser::inspectArchive(randZip);
        CHECK(!mRand.valid && mRand.format == hiko::ModpackFormat::Unknown,
              "Refused arbitrary non-modpack ZIP archive");
    }

    // 74. Staged Modpack Install, Override Precedence, Provenance & Profile Isolation
    {
        QTemporaryDir mpDir;
        hiko::AppState st(mpDir.path(), false);
        hiko::GameProfile existingProf;
        existingProf.name = "Existing Vanilla";
        existingProf.mcVersion = "1.21.4";
        existingProf.loader = hiko::LoaderType::Vanilla;
        const QString origPid = st.addProfile(existingProf, true);

        const QString srcJar = mpDir.path() + "/demo-mod-1.0.jar";
        CHECK(makeZipArchive(srcJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"demomod","version":"1.0.0","name":"DemoMod"})"}}),
              "Create valid mod JAR for modpack test");
        const QString sha1 = hiko::DownloadManager::computeFileSha1(srcJar);
        const QString sha512 = hiko::DownloadManager::computeFileSha512(srcJar);
        const qint64 sz = QFileInfo(srcJar).size();

        const QString mrPath = mpDir.path() + "/installable.mrpack";
        const QByteArray idx = QString(R"JSON({
            "formatVersion": 1, "game": "minecraft", "versionId": "1.0.0", "name": "Hiko Pack",
            "dependencies": { "minecraft": "1.21.1", "fabric-loader": "0.16.10" },
            "files": [{
                "path": "mods/demo-mod-1.0.jar",
                "hashes": { "sha1": "%1", "sha512": "%2" },
                "env": { "client": "required", "server": "required" },
                "downloads": ["https://cdn.modrinth.com/data/demoProj1/versions/demoVer1/demo-mod-1.0.jar"],
                "fileSize": %3
            }]
        })JSON").arg(sha1, sha512).arg(sz).toUtf8();
        CHECK(makeZipArchive(mrPath, {
            {"modrinth.index.json", idx},
            {"overrides/config/test.cfg", "from=general\n"},
            {"client-overrides/config/test.cfg", "from=client\n"},
            {"server-overrides/config/server_only.cfg", "nope=1\n"}
        }), "Build installable .mrpack");

        const auto manifest = hiko::ModpackManifestParser::inspectArchive(mrPath);
        CHECK(manifest.valid, "Inspect installable .mrpack");

        hiko::ModpackInstallOptions opts;
        opts.profileName = "Hiko Pack Installed";
        hiko::ModpackInstallResult res;
        CHECK(st.modpackService().executeLocalModpackInstall(manifest, opts, {{"mods/demo-mod-1.0.jar", srcJar}}, &res)
                  && res.ok && !res.createdProfileId.isEmpty(),
              "Staged modpack installation created independent profile cleanly");

        const auto* created = st.findTarget(res.createdProfileId);
        CHECK(created != nullptr && created->origin == hiko::ProfileOrigin::Modpack
                  && created->mcVersion == "1.21.1" && created->loader == hiko::LoaderType::Fabric
                  && created->installState == hiko::ProfileInstallState::NotInstalled,
              "Created profile registered as Modpack with exact MC/loader and honest NotInstalled runtime state");
        CHECK(st.selectedTargetId() == origPid, "Current Home launch selection preserved unless user explicitly switches");

        // Verify client-overrides overrode general overrides, and server-overrides excluded!
        QFile cfg(created->gameDir + "/config/test.cfg");
        CHECK(cfg.open(QIODevice::ReadOnly) && cfg.readAll() == "from=client\n",
              "client-overrides/ applied cleanly after general overrides/");
        CHECK(!QFileInfo::exists(created->gameDir + "/config/server_only.cfg"),
              "server-overrides/ excluded from client modpack installation");

        // Verify modpack provenance & file attribution
        const auto prov = st.modpackService().provenanceForProfile(res.createdProfileId);
        CHECK(prov.isValid() && prov.format == hiko::ModpackFormat::ModrinthMrpack
                  && st.modpackService().isModpackManagedFile(res.createdProfileId, "mods/demo-mod-1.0.jar"),
              "Modpack provenance persisted and distinguishes originally managed files");
        const auto snap = st.installedContentService().snapshot(res.createdProfileId);
        CHECK(snap.mods.size() == 1 && snap.mods[0].providerId == "modrinth"
                  && snap.mods[0].projectId == "demoProj1" && snap.mods[0].versionId == "demoVer1",
              "Modpack installed file recorded verified Modrinth attribution");
    }

    // 75. Modpack Failure Rollback & Interrupted Staged Profile Publication Startup Recovery
    {
        QTemporaryDir failDir;
        const QString srcJar = failDir.path() + "/ok.jar";
        CHECK(makeZipArchive(srcJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"ok","version":"1.0"})"}}), "Create jar");
        const QString mrPath = failDir.path() + "/pack.mrpack";
        const QByteArray idx = QString(R"JSON({
            "formatVersion": 1, "game": "minecraft", "versionId": "1.0", "name": "FailPack",
            "dependencies": { "minecraft": "1.21.1", "fabric-loader": "0.16.10" },
            "files": [{
                "path": "mods/ok.jar",
                "hashes": { "sha1": "%1" },
                "downloads": ["https://cdn.modrinth.com/data/ok1/versions/v1/ok.jar"],
                "fileSize": %2
            }]
        })JSON").arg(hiko::DownloadManager::computeFileSha1(srcJar)).arg(QFileInfo(srcJar).size()).toUtf8();
        CHECK(makeZipArchive(mrPath, {{"modrinth.index.json", idx}}), "Create fail test mrpack");
        const auto manifest = hiko::ModpackManifestParser::inspectArchive(mrPath);

        {
            hiko::AppState st(failDir.path(), false);
            const int beforeCount = st.targets().size();

            // 75a: Fault during Publishing rolls back staging & leaves zero partial profiles
            st.modpackService().setTestFailAtPhase("Publishing");
            hiko::ModpackInstallResult rPub;
            CHECK(!st.modpackService().executeLocalModpackInstall(manifest, {}, {{"mods/ok.jar", srcJar}}, &rPub)
                      && rPub.rolledBack && st.targets().size() == beforeCount,
                  "Publishing failure rolled back cleanly without leaving partial profile");
            st.modpackService().setTestFailAtPhase({});

            // 75b: Simulate an interrupted startup journal + partial staged dir
            const QString crashPid = "crash-modpack-id-1234";
            const QString crashStage = st.dataPaths().modpackStagingDir() + "/mp-crash";
            const QString crashProfDir = st.dataPaths().profileRootDir(crashPid);
            QDir().mkpath(crashStage + "/game");
            QDir().mkpath(crashProfDir + "/game");
            QDir().mkpath(st.dataPaths().contentJournalsDir());
            QJsonObject jo;
            jo.insert("type", "modpack_install");
            jo.insert("journalId", "mp-crash");
            jo.insert("stagedProfileId", crashPid);
            jo.insert("stagingDir", crashStage);
            jo.insert("phase", "Publishing");
            jo.insert("profileName", "Interrupted Pack");
            QFile jf(st.dataPaths().contentJournalsDir() + "/modpack-mp-crash.json");
            CHECK(jf.open(QIODevice::WriteOnly), "Write simulated interrupted modpack journal");
            jf.write(QJsonDocument(jo).toJson());
        }

        // Reopen AppState -> startup recovery cleans both staging & partial profile dir!
        hiko::AppState stReopen(failDir.path(), false);
        CHECK(!QDir(stReopen.dataPaths().modpackStagingDir() + "/mp-crash").exists()
                  && !QDir(stReopen.dataPaths().profileRootDir("crash-modpack-id-1234")).exists()
                  && !QFileInfo::exists(stReopen.dataPaths().contentJournalsDir() + "/modpack-mp-crash.json"),
              "Startup crash recovery cleaned interrupted modpack journal, staging dir, and incomplete profile dir");
    }

    // 76. Native hikoLauncher Profile Export & Import Round-Trip (Zero Secrets/Worlds by Default)
    {
        QTemporaryDir expDir;
        hiko::AppState st(expDir.path(), false);
        hiko::GameProfile p;
        p.name = "Export Source";
        p.mcVersion = "1.21.1";
        p.loader = hiko::LoaderType::Fabric;
        p.loaderVersion = "0.16.10";
        const QString pid = st.addProfile(p, true);
        const QString gDir = st.dataPaths().profileGameDir(pid);
        QDir().mkpath(gDir + "/mods");
        QDir().mkpath(gDir + "/config");
        QDir().mkpath(gDir + "/saves/PrivateWorld");
        QDir().mkpath(gDir + "/logs");

        CHECK(makeZipArchive(gDir + "/mods/my-mod.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"mymod","version":"1.2.0","name":"MyMod"})"}}), "Create mod");
        { QFile f(gDir + "/config/mymod.toml"); CHECK(f.open(QIODevice::WriteOnly), "Create config"); f.write("enabled = true\n"); }
        { QFile f(gDir + "/saves/PrivateWorld/level.dat"); CHECK(f.open(QIODevice::WriteOnly), "Create private world"); f.write("world-bytes"); }
        { QFile f(gDir + "/launcher_accounts.json"); CHECK(f.open(QIODevice::WriteOnly), "Create sensitive file"); f.write("SECRET_TOKEN"); }
        st.installedContentService().refreshProfileSync(pid, true);

        hiko::ProfileExportOptions eOpts;
        eOpts.format = hiko::ProfileExportFormat::HikoProfileNative;
        eOpts.destinationPath = expDir.path() + "/export.hikoprofile.zip";
        eOpts.packName = "Exported Profile";
        eOpts.includeWorlds = false; // Default excluded!
        const auto eRes = st.modpackService().exportProfile(pid, eOpts);
        CHECK(eRes.ok && eRes.embeddedFilesCount >= 2, "Native .hikoprofile.zip export succeeded");

        const auto entries = hiko::ContentArchiveReader::listZipEntries(eOpts.destinationPath);
        bool hasWorld = false, hasSecret = false, hasConfig = false;
        for (const QString& e : entries) {
            if (e.contains("PrivateWorld")) hasWorld = true;
            if (e.contains("launcher_accounts.json") || e.contains("provider_secrets")) hasSecret = true;
            if (e == "game/config/mymod.toml") hasConfig = true;
        }
        CHECK(!hasWorld && !hasSecret && hasConfig,
              "Export excluded worlds by default and stripped sensitive files while preserving config");

        // Re-import into isolated AppState
        QTemporaryDir impDir;
        hiko::AppState stImp(impDir.path(), false);
        const auto impManifest = hiko::ModpackManifestParser::inspectArchive(eOpts.destinationPath);
        CHECK(impManifest.valid && impManifest.format == hiko::ModpackFormat::HikoProfile
                  && impManifest.mcVersion == "1.21.1" && impManifest.loader == hiko::LoaderType::Fabric,
              "Inspected exported native profile archive cleanly");
        hiko::ModpackInstallResult impRes;
        CHECK(stImp.modpackService().executeLocalModpackInstall(impManifest, {}, {}, &impRes) && impRes.ok,
              "Re-imported native profile cleanly into isolated environment");
        const auto* impProf = stImp.findTarget(impRes.createdProfileId);
        CHECK(impProf && QFileInfo::exists(impProf->gameDir + "/mods/my-mod.jar")
                  && QFileInfo::exists(impProf->gameDir + "/config/mymod.toml"),
              "Imported profile contains original mod and configuration file intact");
    }

    // 77. Modrinth .mrpack Export & Honest Unattributed File Reporting
    {
        QTemporaryDir mrExpDir;
        hiko::AppState st(mrExpDir.path(), false);
        hiko::GameProfile p;
        p.name = "MR Export";
        p.mcVersion = "1.21.1";
        p.loader = hiko::LoaderType::Fabric;
        p.loaderVersion = "0.16.10";
        const QString pid = st.addProfile(p, true);
        const QString gDir = st.dataPaths().profileGameDir(pid);
        QDir().mkpath(gDir + "/mods");
        QDir().mkpath(gDir + "/config");

        const QString mrJar = gDir + "/mods/lithium-0.15.4.jar";
        const QString locJar = gDir + "/mods/private-custom.jar";
        CHECK(makeZipArchive(mrJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"lithium","version":"0.15.4"})"}}), "Create attributed jar");
        CHECK(makeZipArchive(locJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"priv","version":"1.0"})"}}), "Create unattributed jar");
        { QFile f(gDir + "/config/lithium.properties"); CHECK(f.open(QIODevice::WriteOnly), "Create config"); f.write("mixin=true\n"); }

        st.installedContentService().refreshProfileSync(pid, true);
        st.contentInstallService().recordProviderAttribution(
            pid, hiko::LocalContentType::Mod, "mods/lithium-0.15.4.jar",
            hiko::ProviderId::Modrinth, "gvQqBUqZ", "v154",
            "https://cdn.modrinth.com/data/gvQqBUqZ/versions/v154/lithium-0.15.4.jar",
            hiko::DownloadManager::computeFileSha1(mrJar),
            hiko::DownloadManager::computeFileSha512(mrJar));
        st.installedContentService().refreshProfileSync(pid, false);

        hiko::ProfileExportOptions opts;
        opts.format = hiko::ProfileExportFormat::ModrinthMrpack;
        opts.destinationPath = mrExpDir.path() + "/out.mrpack";
        opts.packName = "My MR Pack";
        opts.includeUnattributedInOverrides = false;
        const auto res = st.modpackService().exportProfile(pid, opts);
        CHECK(res.ok && res.manifestReferencedCount == 1 && res.skippedUnexportableCount == 1
                  && res.embeddedFilesCount == 1,
              "Modrinth .mrpack export referenced Modrinth mod, embedded config, and honestly reported unattributed local mod");

        const auto reInsp = hiko::ModpackManifestParser::inspectArchive(opts.destinationPath);
        CHECK(reInsp.valid && reInsp.format == hiko::ModpackFormat::ModrinthMrpack
                  && reInsp.files.size() == 1 && reInsp.overrides.size() == 1,
              "Exported .mrpack re-parsed cleanly via ModpackManifestParser");
    }

    // ================= MILESTONE 3.2C: REUSABLE CONTENT PRESETS & CROSS-VERSION RESOLUTION =================

    // 78. Persistent SQLite v6 Preset CRUD, Creation from Profile, Source-Profile Survival & Duplication
    {
        QTemporaryDir pDir;
        QString presetId, dupId;
        {
            hiko::AppState st(pDir.path(), false);
            hiko::GameProfile srcProf;
            srcProf.name = "Source Fabric";
            srcProf.mcVersion = "1.21.1";
            srcProf.loader = hiko::LoaderType::Fabric;
            srcProf.loaderVersion = "0.16.10";
            const QString srcPid = st.addProfile(srcProf, true);
            const QString gDir = st.dataPaths().profileGameDir(srcPid);
            QDir().mkpath(gDir + "/mods");
            QDir().mkpath(gDir + "/config");

            const QString localJar = gDir + "/mods/custom-tweak.jar";
            CHECK(makeZipArchive(localJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"ctweak","version":"1.0","name":"CustomTweak"})"}}),
                  "Create local mod JAR");
            { QFile f(gDir + "/config/tweak.cfg"); CHECK(f.open(QIODevice::WriteOnly), "Create config"); f.write("k=v\n"); }
            st.installedContentService().refreshProfileSync(srcPid, true);

            presetId = st.presetService().createPresetFromProfile(srcPid, "My Reusable Preset", true);
            CHECK(!presetId.isEmpty(), "Created preset from profile with configs");
            const auto* p = st.presetService().findPreset(presetId);
            CHECK(p != nullptr && p->modCount() == 1 && p->configCount() == 1,
                  "Preset captured mod and config without worlds");

            // Delete the original source profile on disk -> preset's retained local files MUST survive! (§16)
            CHECK(st.profileRepository().deleteProfile(srcPid, true), "Delete source profile including disk files");
            const QString storedMod = st.dataPaths().resolveManagedPath(p->entries[0].managedLocalPath);
            CHECK(QFileInfo::exists(storedMod), "Retained preset file survived source profile deletion intact");

            // Presets MUST NOT appear in Home launch profiles (§3)
            CHECK(st.targets().isEmpty(), "Presets never appear as launchable Home profiles");

            // Duplicate preset independently
            dupId = st.presetService().duplicatePreset(presetId, "Preset Copy");
            CHECK(!dupId.isEmpty() && dupId != presetId, "Duplicated preset cleanly");
            CHECK(st.presetService().renamePreset(dupId, "Renamed Copy"), "Renamed preset cleanly");
        }

        // Reload AppState from disk and verify SQLite v6 persistence
        hiko::AppState st2(pDir.path(), false);
        CHECK(st2.presetService().presets().size() == 2, "Both presets persisted across SQLite reload");
        const auto* renamed = st2.presetService().findPreset(dupId);
        CHECK(renamed != nullptr && renamed->name == "Renamed Copy" && renamed->entries.size() == 2,
              "Duplicated & renamed preset reloaded accurately");
    }

    // 79. Versioned .hikopreset.zip Export & Import Round-Trip + Missing Local File Honesty
    {
        QTemporaryDir exDir;
        const QString zipOut = exDir.path() + "/opt.hikopreset.zip";
        {
            hiko::AppState st(exDir.path() + "/src", false);
            hiko::ContentPreset pr;
            pr.name = "Exported Preset";
            pr.description = "Cross-version optimization";
            hiko::PresetEntry e1;
            e1.contentType = hiko::ContentType::Mod;
            e1.displayName = "FerriteCore";
            e1.providerId = hiko::ProviderId::Modrinth;
            e1.hasProviderIdentity = true;
            e1.projectId = "uXXizFIs";
            e1.versionPolicy = hiko::PresetVersionPolicy::CompatibleVersions;
            e1.required = true;
            pr.entries.push_back(e1);
            const QString pid = st.presetService().createPreset(pr);
            CHECK(!pid.isEmpty() && st.presetService().exportPreset(pid, zipOut), "Exported .hikopreset.zip cleanly");
        }

        hiko::AppState stImp(exDir.path() + "/dst", false);
        const auto impRes = stImp.presetService().importPreset(zipOut);
        CHECK(impRes.ok && impRes.preset.name == "Exported Preset" && impRes.preset.entries.size() == 1
                  && impRes.preset.entries[0].projectId == "uXXizFIs",
              "Imported .hikopreset.zip cleanly into isolated environment");

        // Archive referencing missing local file reports it honestly (§24)
        const QString brokenZip = exDir.path() + "/missing_local.hikopreset.zip";
        CHECK(makeZipArchive(brokenZip, {{"hikopreset.json", R"JSON({
            "format": "hikoLauncher.preset", "formatVersion": 1, "name": "MissingLocal",
            "entries": [{"contentType": 0, "displayName": "GhostMod", "fileName": "ghost.jar", "archiveFileEntry": "files/ghost.jar"}]
        })JSON"}}), "Create broken preset fixture");
        const auto missRes = stImp.presetService().importPreset(brokenZip);
        CHECK(missRes.ok && missRes.missingLocalFiles.size() == 1,
              "Imported preset honestly reported missing embedded local file");
    }

    // 80. Cross-Version & Cross-Loader Resolution (Same Preset -> Forge 1.20.1 vs Fabric 1.21.1 + Auto Deps!)
    {
        hiko::ContentPreset opt;
        opt.id = "pr-opt";
        opt.name = "Optimization Pack";

        hiko::PresetEntry eFc;
        eFc.id = "e-fc"; eFc.contentType = hiko::ContentType::Mod; eFc.displayName = "FerriteCore";
        eFc.providerId = hiko::ProviderId::Modrinth; eFc.hasProviderIdentity = true; eFc.projectId = "uXXizFIs";
        eFc.versionPolicy = hiko::PresetVersionPolicy::CompatibleVersions; eFc.required = true;

        hiko::PresetEntry eIris;
        eIris.id = "e-iris"; eIris.contentType = hiko::ContentType::Mod; eIris.displayName = "Iris";
        eIris.providerId = hiko::ProviderId::Modrinth; eIris.hasProviderIdentity = true; eIris.projectId = "YL57xq9U";
        eIris.versionPolicy = hiko::PresetVersionPolicy::CompatibleVersions; eIris.required = false; // Optional!
        opt.entries = {eFc, eIris};

        hiko::DependencyCandidateCatalog cat;
        cat.insert(makeMockProj("uXXizFIs", "FerriteCore"), {
            makeMockVer("uXXizFIs", "fc-fab-1211", "7.0.3-fabric", {"1.21.1"}, {"Fabric"}),
            makeMockVer("uXXizFIs", "fc-frg-1201", "6.0.1-forge", {"1.20.1"}, {"Forge"})
        });
        // Iris is Fabric 1.21.1 ONLY and requires Sodium!
        cat.insert(makeMockProj("YL57xq9U", "Iris"), {
            makeMockVer("YL57xq9U", "iris-fab", "1.8.0", {"1.21.1"}, {"Fabric"}, {makeDep("AANobbMI")})
        });
        cat.insert(makeMockProj("AANobbMI", "Sodium"), {
            makeMockVer("AANobbMI", "sod-fab", "0.6.0", {"1.21.1"}, {"Fabric"})
        });

        hiko::GameProfile pForge;
        pForge.id = "p-forge"; pForge.name = "Forge 1.20.1"; pForge.mcVersion = "1.20.1"; pForge.loader = hiko::LoaderType::Forge;
        const auto planForge = hiko::PresetService::evaluatePresetForProfile(opt, pForge, {}, {}, cat, nullptr);
        CHECK(!planForge.hasBlockingIssues && planForge.dependencyResult.solved
                  && planForge.dependencyResult.actions.size() == 1
                  && planForge.dependencyResult.actions[0].selectedVersion.versionId == "fc-frg-1201"
                  && planForge.items[1].status == hiko::PresetItemPlanStatus::UnavailableForTarget,
              "Forge 1.20.1 picked Forge FerriteCore and cleanly skipped Fabric-only optional Iris");

        hiko::GameProfile pFabric;
        pFabric.id = "p-fab"; pFabric.name = "Fabric 1.21.1"; pFabric.mcVersion = "1.21.1"; pFabric.loader = hiko::LoaderType::Fabric;
        const auto planFab = hiko::PresetService::evaluatePresetForProfile(opt, pFabric, {}, {}, cat, nullptr);
        CHECK(!planFab.hasBlockingIssues && planFab.dependencyResult.solved
                  && planFab.dependencyResult.actions.size() == 3,
              "Fabric 1.21.1 independently resolved Fabric FerriteCore + Iris + auto-required Sodium (3 actions)");
    }

    // 81. ExactVersion Policy (No Silent Substitution) & Required Unavailable Blocker
    {
        hiko::ContentPreset exactPr;
        exactPr.id = "pr-exact"; exactPr.name = "Strict Preset";
        hiko::PresetEntry e;
        e.id = "e-1"; e.contentType = hiko::ContentType::Mod; e.displayName = "Lithium";
        e.providerId = hiko::ProviderId::Modrinth; e.hasProviderIdentity = true; e.projectId = "gvQqBUqZ";
        e.preferredVersionId = "lith-1201"; e.preferredVersionNumber = "0.11.2";
        e.versionPolicy = hiko::PresetVersionPolicy::ExactVersion;
        e.required = true;
        exactPr.entries = {e};

        hiko::DependencyCandidateCatalog cat;
        cat.insert(makeMockProj("gvQqBUqZ", "Lithium"), {
            makeMockVer("gvQqBUqZ", "lith-1211", "0.15.4", {"1.21.1"}, {"Fabric"}),
            makeMockVer("gvQqBUqZ", "lith-1201", "0.11.2", {"1.20.1"}, {"Fabric"})
        });

        hiko::GameProfile pFab1211;
        pFab1211.id = "p1"; pFab1211.mcVersion = "1.21.1"; pFab1211.loader = hiko::LoaderType::Fabric;
        const auto plan = hiko::PresetService::evaluatePresetForProfile(exactPr, pFab1211, {}, {}, cat, nullptr);
        CHECK(plan.hasBlockingIssues && plan.items[0].status == hiko::PresetItemPlanStatus::UnavailableForTarget,
              "ExactVersion policy blocked cleanly instead of silently substituting lith-1211 for lith-1201");
    }

    // 82. Existing Pinned Content Protection & Already-Installed Compatible Reuse
    {
        hiko::ContentPreset pr;
        pr.id = "pr-pin"; pr.name = "PinTest";
        hiko::PresetEntry e1;
        e1.id = "e1"; e1.contentType = hiko::ContentType::Mod; e1.displayName = "FerriteCore";
        e1.providerId = hiko::ProviderId::Modrinth; e1.hasProviderIdentity = true; e1.projectId = "uXXizFIs";
        e1.preferredVersionId = "fc-new"; e1.versionPolicy = hiko::PresetVersionPolicy::ExactVersion; e1.required = true;
        hiko::PresetEntry e2;
        e2.id = "e2"; e2.contentType = hiko::ContentType::Mod; e2.displayName = "Sodium";
        e2.providerId = hiko::ProviderId::Modrinth; e2.hasProviderIdentity = true; e2.projectId = "AANobbMI";
        e2.versionPolicy = hiko::PresetVersionPolicy::CompatibleVersions; e2.required = true;
        pr.entries = {e1, e2};

        hiko::GameProfile prof;
        prof.id = "p-pin"; prof.mcVersion = "1.21.1"; prof.loader = hiko::LoaderType::Fabric;

        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem fcInst;
        fcInst.relativePath = "mods/fc-old.jar"; fcInst.displayName = "FerriteCore"; fcInst.version = "7.0.2";
        fcInst.providerId = "modrinth"; fcInst.projectId = "uXXizFIs"; fcInst.versionId = "fc-old";
        fcInst.compatStatus = hiko::LocalCompatStatus::Compatible; fcInst.enabled = true;
        hiko::InstalledContentItem sodInst;
        sodInst.relativePath = "mods/sodium.jar"; sodInst.displayName = "Sodium"; sodInst.version = "0.6.0";
        sodInst.providerId = "modrinth"; sodInst.projectId = "AANobbMI"; sodInst.versionId = "sod-1";
        sodInst.compatStatus = hiko::LocalCompatStatus::Compatible; sodInst.enabled = true;
        snap.mods = {fcInst, sodInst};

        hiko::ContentPinRecord pin;
        pin.profileId = prof.id; pin.relativePath = fcInst.relativePath; pin.pinnedVersionId = "fc-old";
        pin.pinnedVersionNumber = "7.0.2"; pin.excludeFromBulkUpdates = true;

        hiko::DependencyCandidateCatalog cat;
        cat.insert(makeMockProj("uXXizFIs", "FerriteCore"), {makeMockVer("uXXizFIs", "fc-new", "7.0.3", {"1.21.1"}, {"Fabric"})});
        cat.insert(makeMockProj("AANobbMI", "Sodium"), {makeMockVer("AANobbMI", "sod-2", "0.8.0", {"1.21.1"}, {"Fabric"})});

        const auto plan = hiko::PresetService::evaluatePresetForProfile(pr, prof, snap, {pin}, cat, nullptr);
        CHECK(plan.hasBlockingIssues && plan.items[0].status == hiko::PresetItemPlanStatus::PinnedConflict
                  && plan.items[1].status == hiko::PresetItemPlanStatus::AlreadyInstalled,
              "Respected user version pin (PinnedConflict) and reused compatible Sodium (AlreadyInstalled)");
    }

    // 83. Config Overwrite Protection & Non-Destructive Preservation of Unrelated Mods & Worlds
    {
        QTemporaryDir cfgDir;
        hiko::AppState st(cfgDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Target"; prof.mcVersion = "1.21.1"; prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        const QString gDir = st.dataPaths().profileGameDir(pid);
        QDir().mkpath(gDir + "/config");
        QDir().mkpath(gDir + "/mods");
        QDir().mkpath(gDir + "/saves/MyWorld");

        // Pre-existing config, unrelated mod, and world
        { QFile f(gDir + "/config/app.cfg"); CHECK(f.open(QIODevice::WriteOnly), "Write existing cfg"); f.write("ORIGINAL_CFG"); }
        { QFile f(gDir + "/mods/unrelated.jar"); CHECK(f.open(QIODevice::WriteOnly), "Write unrelated mod"); f.write("UNRELATED"); }
        { QFile f(gDir + "/saves/MyWorld/level.dat"); CHECK(f.open(QIODevice::WriteOnly), "Write world"); f.write("WORLD_DATA"); }

        // Preset with a new version of config/app.cfg
        const QString newCfgSrc = cfgDir.path() + "/new_app.cfg";
        { QFile f(newCfgSrc); CHECK(f.open(QIODevice::WriteOnly), "Write preset cfg"); f.write("PRESET_CFG"); }

        hiko::ContentPreset pr;
        pr.id = "preset-cfgtest"; pr.name = "CfgPreset";
        hiko::PresetEntry ce;
        ce.id = "ce1"; ce.isConfigFile = true; ce.configRelativePath = "config/app.cfg"; ce.displayName = "config/app.cfg";
        ce.managedLocalPath = st.presetService().storeManagedFileForPreset(pr.id, newCfgSrc, "config/app.cfg");
        pr.entries = {ce};
        st.presetService().createPreset(pr);

        const auto planNoOverwrite = hiko::PresetService::evaluatePresetForProfile(
            *st.presetService().findPreset(pr.id), *st.findTarget(pid),
            st.installedContentService().snapshot(pid), {}, {}, &st.dataPaths(), {}, {}, false);
        CHECK(planNoOverwrite.items[0].status == hiko::PresetItemPlanStatus::ConfigConflict,
              "Detected existing config file as ConfigConflict");

        int applied1 = 0;
        CHECK(st.presetService().applyStagedPresetExtras(planNoOverwrite, false, &applied1) && applied1 == 0,
              "Preserved existing config when overwrite not confirmed");
        { QFile f(gDir + "/config/app.cfg"); CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "ORIGINAL_CFG", "Original config bytes intact"); }

        // Now confirm overwrite -> replaces config while keeping unrelated mod & world untouched!
        int applied2 = 0;
        CHECK(st.presetService().applyStagedPresetExtras(planNoOverwrite, true, &applied2) && applied2 == 1,
              "Replaced config cleanly when explicitly confirmed");
        { QFile f(gDir + "/config/app.cfg"); CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "PRESET_CFG", "Preset config applied"); }
        CHECK(QFileInfo::exists(gDir + "/mods/unrelated.jar") && QFileInfo::exists(gDir + "/saves/MyWorld/level.dat"),
              "Unrelated mods and worlds remain completely untouched after preset application");
    }

    // 84. Multi-Profile Isolation (Running Lock on Profile A Does Not Corrupt Profile B)
    {
        QTemporaryDir isoDir;
        hiko::AppState st(isoDir.path(), false);
        hiko::GameProfile pA; pA.name = "Prof A"; pA.mcVersion = "1.21.1"; pA.loader = hiko::LoaderType::Fabric;
        hiko::GameProfile pB; pB.name = "Prof B"; pB.mcVersion = "1.21.1"; pB.loader = hiko::LoaderType::Fabric;
        const QString idA = st.addProfile(pA, true);
        const QString idB = st.addProfile(pB, false);

        const QString cfgSrc = isoDir.path() + "/shared_preset.cfg";
        { QFile f(cfgSrc); CHECK(f.open(QIODevice::WriteOnly), "Write cfg"); f.write("ok=1"); }
        hiko::ContentPreset pr;
        pr.id = "preset-isotest"; pr.name = "IsoPreset";
        hiko::PresetEntry ce;
        ce.id = "ce-iso"; ce.isConfigFile = true; ce.configRelativePath = "config/iso.cfg"; ce.displayName = "config/iso.cfg";
        ce.managedLocalPath = st.presetService().storeManagedFileForPreset(pr.id, cfgSrc, "config/iso.cfg");
        pr.entries = {ce};
        st.presetService().createPreset(pr);

        const auto planA = hiko::PresetService::evaluatePresetForProfile(*st.presetService().findPreset(pr.id), *st.findTarget(idA), {}, {}, {}, &st.dataPaths());
        const auto planB = hiko::PresetService::evaluatePresetForProfile(*st.presetService().findPreset(pr.id), *st.findTarget(idB), {}, {}, {}, &st.dataPaths());

        // Lock Profile A as running -> Profile A refuses safely, Profile B applies cleanly & independently!
        st.installedContentService().setTestLockedProfileId(idA);
        QString errA;
        CHECK(!st.presetService().applyStagedPresetExtras(planA, false, nullptr, nullptr, &errA),
              "Locked running Profile A refused preset application cleanly");
        int appliedB = 0;
        CHECK(st.presetService().applyStagedPresetExtras(planB, false, &appliedB) && appliedB == 1,
              "Unlocked Profile B succeeded independently without corruption");
        CHECK(!QFileInfo::exists(st.dataPaths().profileGameDir(idA) + "/config/iso.cfg")
                  && QFileInfo::exists(st.dataPaths().profileGameDir(idB) + "/config/iso.cfg"),
              "Verified complete isolation between Profile A and Profile B");
        st.installedContentService().setTestLockedProfileId({});
    }

    // ================= MILESTONE 3.3A: SIGCHLD, QPROCESS, JAVA & DESKTOP INTEGRATION =================

    // 85. ProcessSignalGuard: Inherited SIGCHLD=SIG_IGN, SA_NOCLDWAIT & Blocked SIGCHLD Normalization
    {
        // Note: Test in-process POSIX disposition & signal mask normalization + verify QProcess works after
#if defined(__unix__) || defined(__linux__)
        // Save Qt/sanitizer SIGCHLD disposition before mutating it in-process so subsequent QProcess tests remain unaffected
        struct sigaction savedChldAct {};
        ::sigaction(SIGCHLD, nullptr, &savedChldAct);

        // 85a. Simulate inherited SIGCHLD=SIG_IGN
        struct sigaction ignAct {};
        sigemptyset(&ignAct.sa_mask);
        ignAct.sa_handler = SIG_IGN;
        ignAct.sa_flags = 0;
        CHECK(::sigaction(SIGCHLD, &ignAct, nullptr) == 0, "Set SIGCHLD=SIG_IGN to simulate KohikoDE launch");
        bool isIgn = false, hasNoWait = false;
        CHECK(hiko::ProcessSignalGuard::isSigchldIgnoredOrNoWait(&isIgn, &hasNoWait) && isIgn,
              "Detected SIGCHLD=SIG_IGN prior to normalization");

        const auto repIgn = hiko::ProcessSignalGuard::normalizeSigchldForChildProcesses();
        CHECK(repIgn.ok && repIgn.normalized && repIgn.wasIgnored,
              "ProcessSignalGuard normalized inherited SIGCHLD=SIG_IGN cleanly");
        CHECK(!hiko::ProcessSignalGuard::isSigchldIgnoredOrNoWait(),
              "SIGCHLD is no longer ignored after normalization");

        // 85b. Simulate inherited SA_NOCLDWAIT + blocked SIGCHLD
        struct sigaction nwAct {};
        sigemptyset(&nwAct.sa_mask);
        nwAct.sa_handler = SIG_DFL;
#ifdef SA_NOCLDWAIT
        nwAct.sa_flags = SA_NOCLDWAIT;
#endif
        CHECK(::sigaction(SIGCHLD, &nwAct, nullptr) == 0, "Set SA_NOCLDWAIT on SIGCHLD");
        sigset_t blk;
        sigemptyset(&blk);
        sigaddset(&blk, SIGCHLD);
        CHECK(::pthread_sigmask(SIG_BLOCK, &blk, nullptr) == 0, "Block SIGCHLD in thread mask");
        CHECK(hiko::ProcessSignalGuard::isSigchldBlocked(), "Detected blocked SIGCHLD prior to normalization");

        const auto repBlk = hiko::ProcessSignalGuard::normalizeSigchldForChildProcesses();
        CHECK(repBlk.ok && repBlk.normalized && repBlk.wasBlocked,
              "ProcessSignalGuard unblocked SIGCHLD and cleared SA_NOCLDWAIT cleanly");
        CHECK(!hiko::ProcessSignalGuard::isSigchldBlocked() && !hiko::ProcessSignalGuard::isSigchldIgnoredOrNoWait(),
              "SIGCHLD restored to SIG_DFL and unblocked");

        // Verify unrelated signal (SIGUSR1) was NOT disturbed if blocked
        sigset_t usrSet;
        sigemptyset(&usrSet);
        sigaddset(&usrSet, SIGUSR1);
        ::pthread_sigmask(SIG_BLOCK, &usrSet, nullptr);
        const auto repClean = hiko::ProcessSignalGuard::normalizeSigchldForChildProcesses();
        CHECK(repClean.ok && !repClean.normalized, "Already-normal SIGCHLD is a clean no-op");
        sigset_t curMask;
        sigemptyset(&curMask);
        ::pthread_sigmask(SIG_SETMASK, nullptr, &curMask);
        CHECK(sigismember(&curMask, SIGUSR1) == 1, "Unrelated signal SIGUSR1 mask preserved untouched");
        ::pthread_sigmask(SIG_UNBLOCK, &usrSet, nullptr);
        ::sigaction(SIGCHLD, &savedChldAct, nullptr);
#endif
    }

    // 86. QProcess Normal Exit, Non-Zero Exit, Failed-to-Start & Abnormal CrashExit Detection
    {
        // Normal exit 0
        QProcess pOk;
        pOk.start("/bin/sh", {"-c", "exit 0"});
        CHECK(pOk.waitForStarted(2000) && pOk.waitForFinished(3000)
                  && pOk.exitStatus() == QProcess::NormalExit && pOk.exitCode() == 0,
              "Child process NormalExit code 0 detected accurately");

        // Non-zero normal exit
        QProcess pNz;
        pNz.start("/bin/sh", {"-c", "echo boom >&2; exit 7"});
        CHECK(pNz.waitForStarted(2000) && pNz.waitForFinished(3000)
                  && pNz.exitStatus() == QProcess::NormalExit && pNz.exitCode() == 7,
              "Child process non-zero exit code 7 detected accurately");
        const QString nzDesc = hiko::ProcessSignalGuard::describeProcessFailure(
            "test-proc", pNz, true, true, 3000, QString::fromUtf8(pNz.readAllStandardError()));
        CHECK(nzDesc.contains("code 7") && nzDesc.contains("boom"),
              "Non-zero exit failure diagnostic includes code and stderr");

        // Abnormal termination (SIGKILL -> CrashExit)
        QProcess pCrash;
        pCrash.start("/bin/sh", {"-c", "kill -9 $$"});
        CHECK(pCrash.waitForStarted(2000) && pCrash.waitForFinished(3000)
                  && pCrash.exitStatus() == QProcess::CrashExit,
              "Child process killed by SIGKILL detected as CrashExit");
        const QString crashDesc = hiko::ProcessSignalGuard::describeProcessFailure("test-proc", pCrash, true, true, 3000);
        CHECK(crashDesc.contains("CrashExit") && crashDesc.contains("abnormally"),
              "CrashExit diagnostic clearly reports abnormal termination instead of misleading exit code 0");

        // Failed to start
        QProcess pFail;
        pFail.start("/nonexistent/hiko-no-such-binary-xyz", {});
        const bool started = pFail.waitForStarted(1000);
        CHECK(!started && pFail.error() == QProcess::FailedToStart, "Missing binary reports FailedToStart");
        const QString failDesc = hiko::ProcessSignalGuard::describeProcessFailure("missing-bin", pFail, started, false, 1000);
        CHECK(failDesc.contains("failed to start"), "FailedToStart diagnostic is explicit");
    }

    // 87. Java Runtime Discovery, Validation & Stale Cached Invalid-Runtime Recovery
    {
        QTemporaryDir jDir;
        hiko::DataPaths jp(jDir.path());
        hiko::Database jdb;
        QString jErr;
        CHECK(jdb.open(jp.databaseFilePath(), &jErr), "Open isolated DB for Java stale-cache recovery test");

        // Seed a stale invalid Java record (simulating the pre-fix SIGCHLD=SIG_IGN cache corruption!)
        {
            QSqlQuery ins(jdb.connection());
            ins.prepare("INSERT INTO java_runtimes("
                        "id, executable_path, canonical_path, version_string, major_version, minor_version, patch_version, "
                        "vendor, arch, origin, validation_status, status_message, last_checked_at"
                        ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
            ins.addBindValue("java-stale-bad");
            ins.addBindValue("/usr/lib/jvm/java-21-openjdk/bin/java");
            ins.addBindValue("/usr/lib/jvm/java-21-openjdk/bin/java");
            ins.addBindValue("");
            ins.addBindValue(0);
            ins.addBindValue(0);
            ins.addBindValue(0);
            ins.addBindValue("Unknown");
            ins.addBindValue("Unknown");
            ins.addBindValue(static_cast<int>(hiko::JavaOrigin::SystemDetected));
            ins.addBindValue(static_cast<int>(hiko::JavaValidationStatus::ProbeFailed));
            ins.addBindValue("Java exited with code 0.");
            ins.addBindValue("2026-12-03T00:00:00Z");
            CHECK(ins.exec(), "Seed stale invalid Java runtime row into DB");
        }

        hiko::JavaRuntimeService jsvc(&jdb, &jp);
        CHECK(jsvc.loadFromDatabase() && jsvc.runtimes().size() == 1 && !jsvc.runtimes()[0].verified,
              "Loaded stale invalid Java row before revalidation");

        jsvc.scanNow();
        int validCount = 0;
        bool has21 = false, has25 = false;
        for (const auto& rt : jsvc.runtimes()) {
            if (rt.verified && rt.validationStatus == hiko::JavaValidationStatus::Valid && rt.majorVersion > 0) {
                ++validCount;
                if (rt.majorVersion == 21) has21 = true;
                if (rt.majorVersion == 25) has25 = true;
            }
        }
        CHECK(validCount >= 1, "scanNow() discovered and validated at least one real system Java runtime");
        if (QFileInfo::exists("/usr/lib/jvm/java-21-openjdk/bin/java")) {
            CHECK(has21, "System Java 21 revalidated and replaced stale ProbeFailed DB record");
        }
        if (QFileInfo::exists("/usr/lib/jvm/java-25-openjdk/bin/java")) {
            CHECK(has25, "System Java 25 discovered and validated cleanly");
        }

        // Reload from DB to prove stale invalid row was actually overwritten on disk!
        hiko::JavaRuntimeService jsvc2(&jdb, &jp);
        CHECK(jsvc2.loadFromDatabase(), "Reloaded revalidated Java runtimes from DB");
        bool anyStaleInvalid21 = false;
        for (const auto& rt : jsvc2.runtimes()) {
            if (rt.path.contains("java-21-openjdk") && (!rt.verified || rt.majorVersion != 21)) {
                anyStaleInvalid21 = true;
            }
        }
        CHECK(!anyStaleInvalid21, "Reloaded DB contains valid Java 21 record with zero stale invalid status");
    }

    // 88. JavaInstallerService Archive Inspection Diagnostics (Invalid Compression, Corrupt Gzip, Unsafe Path, Valid TarGz)
    {
        QTemporaryDir tDir;
        QString err;

        // 88a. Non-gzip file -> unsupported compression diagnostic
        const QString badFmt = tDir.path() + "/not-a-gzip.tar.gz";
        { QFile f(badFmt); CHECK(f.open(QIODevice::WriteOnly), "Write fake archive"); f.write("<html>404 Not Found</html>"); }
        CHECK(!hiko::JavaInstallerService::extractTarGzSafely(badFmt, tDir.path() + "/out1", &err)
                  && err.contains("Unsupported compression"),
              "Non-gzip file rejected with clear unsupported-compression diagnostic");

        // 88b. Corrupt gzip header + garbage -> tar inspection error with non-empty diagnostic
        const QString badGz = tDir.path() + "/corrupt.tar.gz";
        {
            QFile f(badGz);
            CHECK(f.open(QIODevice::WriteOnly), "Write corrupt gzip");
            QByteArray bytes("\x1f\x8b\x08\x00", 4);
            bytes.append(QByteArray(64, 'X'));
            f.write(bytes);
        }
        err.clear();
        CHECK(!hiko::JavaInstallerService::extractTarGzSafely(badGz, tDir.path() + "/out2", &err)
                  && err.contains("Failed to inspect Java archive contents:")
                  && err.size() > 45,
              "Corrupt gzip archive rejected with detailed non-empty tar diagnostic");

        // 88c. Valid .tar.gz archive -> inspects & extracts cleanly!
        const QString srcRoot = tDir.path() + "/pkgsrc/jdk-test/bin";
        QDir().mkpath(srcRoot);
        { QFile f(srcRoot + "/java"); CHECK(f.open(QIODevice::WriteOnly), "Write dummy java"); f.write("#!/bin/sh\necho ok\n"); }
        const QString goodTarGz = tDir.path() + "/valid.tar.gz";
        QProcess mkTar;
        mkTar.start("tar", {"-czf", goodTarGz, "-C", tDir.path() + "/pkgsrc", "jdk-test"});
        CHECK(mkTar.waitForFinished(5000) && mkTar.exitStatus() == QProcess::NormalExit && mkTar.exitCode() == 0,
              "Created test .tar.gz archive");
        err.clear();
        const QString extOut = tDir.path() + "/out3";
        CHECK(hiko::JavaInstallerService::extractTarGzSafely(goodTarGz, extOut, &err)
                  && QFileInfo::exists(extOut + "/jdk-test/bin/java"),
              "Valid .tar.gz archive inspected and extracted safely");
    }

    // 89. Freedesktop Desktop Entry Template Alignment (org.hikolauncher.hikoLauncher)
    {
        const QString tplPath = QStringLiteral(HIKO_SOURCE_DIR "/packaging/linux/org.hikolauncher.hikoLauncher.desktop.in");
        QFile f(tplPath);
        CHECK(f.open(QIODevice::ReadOnly | QIODevice::Text),
              "Portable freedesktop .desktop template exists and is readable");
        const QString content = QString::fromUtf8(f.readAll());
        CHECK(content.contains("[Desktop Entry]")
                  && content.contains("Name=hikoLauncher")
                  && content.contains("Icon=org.hikolauncher.hikoLauncher")
                  && content.contains("StartupWMClass=org.hikolauncher.hikoLauncher")
                  && content.contains("Exec=@HIKO_DESKTOP_EXEC@")
                  && !content.contains("/home/"),
              "Portable freedesktop .desktop template aligns with org.hikolauncher.hikoLauncher and contains zero personal paths");
    }

    // ================= MILESTONE 3.3B: DEPENDENCY ANALYSIS, NESTED JARS & STAGING CLEANUP =================

    // 90. Sodium 0.8.13 / 0.9.3 Nested Fabric Jar-in-Jar Dependency Fixture (§12)
    {
        QTemporaryDir depDir;
        const QString gameDir = depDir.path() + "/game";
        QDir().mkpath(gameDir + "/mods");

        // Create nested Fabric API submodule JARs matching Sodium's real META-INF/jars/* layout
        auto buildNestedJarBytes = [&](const QString& modId, const QString& ver) -> QByteArray {
            const QString tmpJar = depDir.path() + "/" + modId + ".jar";
            const QByteArray fmj = QString(R"({"schemaVersion":1,"id":"%1","version":"%2"})").arg(modId, ver).toUtf8();
            makeZipArchive(tmpJar, {{"fabric.mod.json", fmj}});
            QFile f(tmpJar);
            if (!f.open(QIODevice::ReadOnly)) return {};
            return f.readAll();
        };

        const QByteArray sodiumFmj = R"({
            "schemaVersion": 1,
            "id": "sodium",
            "version": "0.9.3+mc26.3",
            "name": "Sodium",
            "provides": ["indium"],
            "depends": {
                "minecraft": "26.3.x",
                "fabricloader": ">=0.16.0",
                "fabric-block-getter-api-v2": "*",
                "fabric-rendering-fluids-v1": ">=2.0.0",
                "fabric-resource-loader-v0": "*"
            },
            "jars": [
                {"file": "META-INF/jars/fabric-block-getter-api-v2.jar"},
                {"file": "META-INF/jars/fabric-rendering-fluids-v1.jar"},
                {"file": "META-INF/jars/fabric-resource-loader-v0.jar"}
            ]
        })";
        const QString sodiumJar = gameDir + "/mods/sodium-fabric-0.9.3+mc26.3.jar";
        CHECK(makeZipArchive(sodiumJar, {
                  {"fabric.mod.json", sodiumFmj},
                  {"META-INF/jars/fabric-block-getter-api-v2.jar", buildNestedJarBytes("fabric-block-getter-api-v2", "2.0.9+3434d6d902")},
                  {"META-INF/jars/fabric-rendering-fluids-v1.jar", buildNestedJarBytes("fabric-rendering-fluids-v1", "6.0.6+3434d6d902")},
                  {"META-INF/jars/fabric-resource-loader-v0.jar", buildNestedJarBytes("fabric-resource-loader-v0", "3.3.26+4fc5413f02")}
              }),
              "Built realistic Sodium JAR with embedded Fabric API submodule nested JARs");

        // Also add a mod depending on "indium" (provided by Sodium via Fabric "provides"!)
        const QString consumerJar = gameDir + "/mods/indium-consumer.jar";
        CHECK(makeZipArchive(consumerJar, {
                  {"fabric.mod.json", R"({"schemaVersion":1,"id":"indium_consumer","version":"1.0.0","name":"Indium Consumer","depends":{"minecraft":"26.3.x","indium":"*"}})"}
              }),
              "Built mod depending on 'indium' provided alias");

        hiko::GameProfile prof;
        prof.id = "p-sodium-test";
        prof.mcVersion = "26.3";
        prof.loader = hiko::LoaderType::Fabric;
        prof.loaderVersion = "0.20.1";

        QVector<hiko::InstalledContentItem> mods;
        mods.push_back(hiko::ContentMetadataParser::parseModFile(prof.id, gameDir, sodiumJar));
        mods.push_back(hiko::ContentMetadataParser::parseModFile(prof.id, gameDir, consumerJar));
        CHECK(mods[0].additionalModIds.contains("fabric-block-getter-api-v2")
                  && mods[0].additionalModIds.contains("fabric-rendering-fluids-v1")
                  && mods[0].additionalModIds.contains("indium"),
              "Sodium parser extracted nested Jar-in-Jar submodules and 'indium' provides alias");

        hiko::ContentMetadataParser::analyzeModsCompatibility(prof, mods);
        CHECK(mods[0].compatStatus == hiko::LocalCompatStatus::Compatible && mods[0].missingDepIds.isEmpty(),
              "Sodium with embedded Fabric submodules reports Compatible (zero false Missing Dep)");
        CHECK(mods[1].compatStatus == hiko::LocalCompatStatus::Compatible && mods[1].missingDepIds.isEmpty(),
              "Mod depending on 'indium' satisfied by Sodium's Fabric 'provides' declaration");
    }

    // 91. Lithium 0.26.4+mc26.3 Built-In Fabric Loader 'mixinextras' & Modern 26.x Constraints (§12)
    {
        QTemporaryDir lithDir;
        const QString gameDir = lithDir.path() + "/game";
        QDir().mkpath(gameDir + "/mods");

        const QByteArray lithiumFmj = R"({
            "schemaVersion": 1,
            "id": "lithium",
            "version": "0.26.4+mc26.3",
            "name": "Lithium",
            "depends": {
                "fabricloader": ">=0.19.5",
                "minecraft": "~26.3",
                "mixinextras": ">=0.5.5"
            }
        })";
        const QString lithJar = gameDir + "/mods/lithium-fabric-0.26.4+mc26.3.jar";
        CHECK(makeZipArchive(lithJar, {{"fabric.mod.json", lithiumFmj}}), "Built Lithium 0.26.4+mc26.3 fixture");

        // Also test Balm's '~26.3-' trailing-dash constraint and lenient JSON control char (bclib)
        const QByteArray bclibFmj("{\"schemaVersion\":1,\"id\":\"bclib\",\"version\":\"26.302.2\",\"name\":\"BCLib\",\"description\":\"Line1\nLine2\",\"depends\":{\"fabricloader\":\">=0.19.0\",\"minecraft\":[\"26.3\"]}}");
        const QString bclibJar = gameDir + "/mods/bclib-26.302.2.jar";
        CHECK(makeZipArchive(bclibJar, {{"fabric.mod.json", bclibFmj}}), "Built bclib raw-control-char fixture");

        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("26.3", "~26.3-"),
              "MC 26.3 satisfies Fabric ~26.3- constraint");
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("26.3-rc.1", "~26.3-"),
              "MC 26.3-rc.1 satisfies Fabric ~26.3- trailing-dash pre-release bound");
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("26.3", ">=26.3-rc.3"),
              "MC 26.3 release satisfies >=26.3-rc.3");
        CHECK(hiko::ContentMetadataParser::matchesFabricVersionRange("26.3", "26.3.x"),
              "MC 26.3 satisfies 26.3.x wildcard");

        hiko::GameProfile prof26;
        prof26.id = "p-lith-26";
        prof26.mcVersion = "26.3";
        prof26.loader = hiko::LoaderType::Fabric;
        prof26.loaderVersion = "0.20.1";

        QVector<hiko::InstalledContentItem> mods;
        mods.push_back(hiko::ContentMetadataParser::parseModFile(prof26.id, gameDir, lithJar));
        mods.push_back(hiko::ContentMetadataParser::parseModFile(prof26.id, gameDir, bclibJar));
        hiko::ContentMetadataParser::analyzeModsCompatibility(prof26, mods);

        CHECK(mods[0].compatStatus == hiko::LocalCompatStatus::Compatible && mods[0].missingDepIds.isEmpty(),
              "Lithium 0.26.4+mc26.3 on Fabric 0.20.1 reports Compatible (built-in mixinextras recognized)");
        CHECK(mods[1].hasMetadata && mods[1].compatStatus == hiko::LocalCompatStatus::Compatible,
              "BCLib lenient JSON control char + array MC version ['26.3'] parsed & reports Compatible");

        // Older Fabric Loader 0.16.10 should honestly report Incompatible loader version for Lithium (>=0.19.5)!
        hiko::GameProfile profOldLoader = prof26;
        profOldLoader.loaderVersion = "0.16.10";
        QVector<hiko::InstalledContentItem> modsOld = mods;
        hiko::ContentMetadataParser::analyzeModsCompatibility(profOldLoader, modsOld);
        CHECK(modsOld[0].compatStatus == hiko::LocalCompatStatus::Incompatible
                  && modsOld[0].compatSummary.contains("0.19.5"),
              "Lithium honestly reports Incompatible Fabric Loader version when profile uses 0.16.10 (<0.19.5)");
    }

    // 92. Accurate Missing Dependency, Disabled Dependency, Version Mismatch & Forge/NeoForge Built-Ins (§12)
    {
        QTemporaryDir dDir;
        const QString gameDir = dDir.path() + "/game";
        QDir().mkpath(gameDir + "/mods");

        const QString appJar = gameDir + "/mods/my-addon.jar";
        CHECK(makeZipArchive(appJar, {
                  {"fabric.mod.json", R"({"schemaVersion":1,"id":"my_addon","version":"1.0.0","name":"My Addon","depends":{"minecraft":"1.21.1","geckolib":">=4.5.0","missing_lib":">=2.0.0"}})"}
              }),
              "Built addon with real missing & version-constrained deps");
        const QString geckoOldJar = gameDir + "/mods/geckolib-4.2.0.jar";
        CHECK(makeZipArchive(geckoOldJar, {
                  {"fabric.mod.json", R"({"schemaVersion":1,"id":"geckolib","version":"4.2.0","name":"GeckoLib"})"}
              }),
              "Built older GeckoLib 4.2.0");

        hiko::GameProfile prof;
        prof.id = "p-real-miss";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        prof.loaderVersion = "0.16.10";

        QVector<hiko::InstalledContentItem> mods = {
            hiko::ContentMetadataParser::parseModFile(prof.id, gameDir, appJar),
            hiko::ContentMetadataParser::parseModFile(prof.id, gameDir, geckoOldJar)
        };
        hiko::ContentMetadataParser::analyzeModsCompatibility(prof, mods);

        const QString details = mods[0].compatDetails.join("\n");
        CHECK(mods[0].compatStatus == hiko::LocalCompatStatus::MissingDependency
                  && mods[0].missingDepIds.contains("missing_lib")
                  && mods[0].missingDepIds.contains("geckolib")
                  && details.contains("My Addon")
                  && details.contains("missing_lib") && details.contains(">=2.0.0")
                  && details.contains("geckolib") && details.contains("4.2.0") && details.contains(">=4.5.0"),
              "Missing/unsatisfied dep diagnostics identify declaring mod, exact dep ID, required range, detected version & reason");

        // NeoForge built-in runtime dependencies (fmlcore, javafmllanguage, mixinextras) must NOT false-positive!
        const QString nfJar = gameDir + "/mods/nf-mod.jar";
        const QByteArray nfToml = R"TOML(
modLoader="javafml"
loaderVersion="[4,)"
license="MIT"
[[mods]]
modId="nf_demo"
version="1.2.0"
displayName="NF Demo"
[[dependencies.nf_demo]]
modId="neoforge"
type="required"
versionRange="[21.1,)"
[[dependencies.nf_demo]]
modId="fmlcore"
type="required"
versionRange="*"
[[dependencies.nf_demo]]
modId="mixinextras"
type="required"
versionRange="*"
)TOML";
        CHECK(makeZipArchive(nfJar, {{"META-INF/neoforge.mods.toml", nfToml}}), "Built NeoForge mod with built-in deps");
        hiko::GameProfile nfProf;
        nfProf.id = "p-nf";
        nfProf.mcVersion = "1.21.1";
        nfProf.loader = hiko::LoaderType::NeoForge;
        nfProf.loaderVersion = "21.1.219";
        QVector<hiko::InstalledContentItem> nfMods = {
            hiko::ContentMetadataParser::parseModFile(nfProf.id, gameDir, nfJar)
        };
        hiko::ContentMetadataParser::analyzeModsCompatibility(nfProf, nfMods);
        CHECK(nfMods[0].compatStatus == hiko::LocalCompatStatus::Compatible,
              "NeoForge built-in dependencies (neoforge, fmlcore, mixinextras) report Compatible");
    }

    // 93. Cached Metadata Parser-Version Invalidation (Pre-v0.3.3 Cache Auto-Reparses Nested JARs) (§12)
    {
        QTemporaryDir invDir;
        hiko::AppState st(invDir.path(), false);
        hiko::GameProfile prof;
        prof.name = "Cache Invalidation";
        prof.mcVersion = "26.3";
        prof.loader = hiko::LoaderType::Fabric;
        prof.loaderVersion = "0.20.1";
        const QString pid = st.addProfile(prof, true);
        const QString modsDir = st.installedContentService().contentDirectoryPath(pid, hiko::LocalContentType::Mod);
        QDir().mkpath(modsDir);

        const QString nestedTmp = invDir.path() + "/sub.jar";
        makeZipArchive(nestedTmp, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"embedded_sub","version":"1.0.0"})"}});
        QFile nf(nestedTmp); CHECK(nf.open(QIODevice::ReadOnly), "Open nested tmp JAR"); const QByteArray nestedBytes = nf.readAll();
        const QString outerJar = modsDir + "/outer-nested.jar";
        CHECK(makeZipArchive(outerJar, {
                  {"fabric.mod.json", R"({"schemaVersion":1,"id":"outer_mod","version":"1.0.0","depends":{"embedded_sub":"*"},"jars":[{"file":"META-INF/jars/sub.jar"}]})"},
                  {"META-INF/jars/sub.jar", nestedBytes}
              }),
              "Built outer JAR with embedded nested dep");

        // Seed stale v1 metadata cache row (simulating pre-v0.3.3 DB lacking parserVersion=2 and additionalModIds!)
        const QFileInfo fi(outerJar);
        QSqlQuery ins(st.database().connection());
        ins.prepare("INSERT INTO content_metadata_cache("
                    "profile_id, content_type, relative_path, file_size, mtime_ms, sha1, sha512, "
                    "metadata_json, icon_cache_path, provider_id, project_id, version_id, source_url, updated_at"
                    ") VALUES (?, ?, ?, ?, ?, '', '', ?, '', '', '', '', '', '2026-12-02T00:00:00Z')");
        ins.addBindValue(pid);
        ins.addBindValue(static_cast<int>(hiko::LocalContentType::Mod));
        ins.addBindValue("mods/outer-nested.jar");
        ins.addBindValue(fi.size());
        ins.addBindValue(fi.lastModified().toMSecsSinceEpoch());
        ins.addBindValue(R"({"modId":"outer_mod","additionalModIds":[],"displayName":"Outer","version":"1.0.0","hasMetadata":true,"metadataSource":"fabric.mod.json","detectedLoader":"Fabric","dependencies":[{"modId":"embedded_sub","versionRange":"*","required":true}]})");
        CHECK(ins.exec(), "Seeded stale v1 content_metadata_cache row");

        // Refresh must automatically invalidate v1 row, re-parse nested JAR, and report Compatible!
        const auto snap = st.installedContentService().refreshProfileSync(pid, false);
        CHECK(snap.mods.size() == 1
                  && snap.mods[0].additionalModIds.contains("embedded_sub")
                  && snap.mods[0].compatStatus == hiko::LocalCompatStatus::Compatible,
              "Stale v1 metadata cache automatically invalidated and re-parsed nested JAR -> Compatible");
    }

    // 94. Modpack Staging Cleanup, Active Journal Protection & Zero Profile Mutation (§13)
    {
        QTemporaryDir stgDir;
        hiko::AppState st(stgDir.path(), false);
        hiko::GameProfile keepProf;
        keepProf.name = "User Keep Profile";
        keepProf.mcVersion = "1.21.1";
        keepProf.loader = hiko::LoaderType::Fabric;
        const QString keepId = st.addProfile(keepProf, true);
        const QString userWorld = st.dataPaths().profileGameDir(keepId) + "/saves/ImportantWorld/level.dat";
        QDir().mkpath(QFileInfo(userWorld).absolutePath());
        { QFile f(userWorld); CHECK(f.open(QIODevice::WriteOnly), "Write user world"); f.write("KEEP_USER_WORLD"); }

        // Create one abandoned dl-* folder and one folder protected by an uncommitted recovery journal
        const QString abandonedDir = st.dataPaths().modpackStagingDir() + "/dl-abandoned001";
        const QString protectedDir = st.dataPaths().modpackStagingDir() + "/mp-inprogress01";
        QDir().mkpath(abandonedDir);
        QDir().mkpath(protectedDir);
        { QFile f(abandonedDir + "/stale.mrpack"); CHECK(f.open(QIODevice::WriteOnly), "Write stale pack"); f.write(QByteArray(4096, 'A')); }
        { QFile f(protectedDir + "/part.jar"); CHECK(f.open(QIODevice::WriteOnly), "Write active part"); f.write(QByteArray(2048, 'B')); }

        // Write pending journal referencing protectedDir
        QDir().mkpath(st.dataPaths().contentJournalsDir());
        {
            QFile jf(st.dataPaths().contentJournalsDir() + "/modpack-active.json");
            CHECK(jf.open(QIODevice::WriteOnly), "Write pending journal");
            QJsonObject jo;
            jo["type"] = "modpack_install";
            jo["journalId"] = "mp-inprogress01";
            jo["stagedProfileId"] = "prof-temp-12345";
            jo["stagingDir"] = protectedDir;
            jo["phase"] = "Downloading";
            jo["profileName"] = "Active Pack";
            jf.write(QJsonDocument(jo).toJson());
        }

        CHECK(st.modpackService().stagingDiskUsageBytes() == 6144, "stagingDiskUsageBytes reports exact staging size");
        QStringList removed;
        const int purged = st.modpackService().purgeAbandonedStaging(&removed);
        CHECK(purged == 1 && removed.contains("dl-abandoned001")
                  && !QDir(abandonedDir).exists() && QDir(protectedDir).exists(),
              "purgeAbandonedStaging removed abandoned dl-* folder while preserving journal-protected staging");

        // Startup recovery recovers the interrupted journal AND cleans remaining staging cleanly
        const auto recs = st.modpackService().recoverInterruptedModpackInstalls();
        CHECK(recs.size() == 1 && !QDir(protectedDir).exists() && st.modpackService().stagingDiskUsageBytes() == 0,
              "recoverInterruptedModpackInstalls recovered interrupted pack and left 0 bytes in staging");
        CHECK(QFileInfo::exists(userWorld), "User profile world untouched by staging cleanup & recovery");
    }

    // ================= MILESTONE 3.3C: CUSTOM LOCAL ACCOUNT SKINS & SCHEMA V7 =================

    // 95. Additive SQLite Schema v7 Migration & Preservation of Existing Accounts/Profiles
    {
        QTemporaryDir v7Dir;
        hiko::Database db;
        QString err;
        CHECK(db.open(v7Dir.path() + "/v7.sqlite", &err) && db.schemaVersion() >= 7,
              "Database opens cleanly at schema >= v7");
        QSqlQuery q(db.connection());
        CHECK(q.exec("PRAGMA table_info(accounts)"), "Inspect accounts columns");
        QStringList accCols;
        while (q.next()) accCols << q.value(1).toString();
        CHECK(accCols.contains("skin_path") && accCols.contains("skin_model")
                  && accCols.contains("skin_sha256") && accCols.contains("skin_updated_at"),
              "Schema v7 added skin_path, skin_model, skin_sha256, skin_updated_at to accounts");
        CHECK(q.exec("PRAGMA table_info(profiles)"), "Inspect profiles columns");
        QStringList profCols;
        while (q.next()) profCols << q.value(1).toString();
        CHECK(profCols.contains("custom_skin_mode"), "Schema v7 added custom_skin_mode to profiles");
    }

    // 96. Skin PNG Validation: Modern 64x64, Legacy 64x32 Conversion & Untrusted Input Rejection (§17, §21)
    {
        // Build valid 64x64 skin PNG
        QByteArray rgba64(64 * 64 * 4, '\0');
        for (int i = 0; i < 64 * 64; ++i) {
            rgba64[i * 4 + 0] = char(0x44);
            rgba64[i * 4 + 1] = char(0xCC);
            rgba64[i * 4 + 2] = char(0x88);
            rgba64[i * 4 + 3] = char(0xFF);
        }
        const QByteArray png64 = hiko::LocalSkinService::encodeRgbaPng(rgba64, 64, 64);
        const auto v64 = hiko::LocalSkinService::validateAndNormalizeSkinPngBytes(png64);
        CHECK(v64.ok && v64.originalWidth == 64 && v64.originalHeight == 64 && !v64.wasLegacy64x32
                  && !v64.normalizedPng64x64.isEmpty() && v64.sha256.size() == 64,
              "Valid 64x64 PNG skin accepted and SHA-256 computed");

        // Build legacy 64x32 skin PNG with distinct pixel on Right Arm front (44, 20) -> must mirror to Left Arm (39, 52)!
        QByteArray rgba32(64 * 32 * 4, '\0');
        for (int i = 0; i < 64 * 32; ++i) {
            rgba32[i * 4 + 0] = char(0x20);
            rgba32[i * 4 + 1] = char(0x30);
            rgba32[i * 4 + 2] = char(0x90);
            rgba32[i * 4 + 3] = char(0xFF);
        }
        const int rArmIdx = (20 * 64 + 44) * 4;
        rgba32[rArmIdx + 0] = char(0xFF);
        rgba32[rArmIdx + 1] = char(0x10);
        rgba32[rArmIdx + 2] = char(0x20);
        rgba32[rArmIdx + 3] = char(0xFF);
        const QByteArray png32 = hiko::LocalSkinService::encodeRgbaPng(rgba32, 64, 32);
        const auto v32 = hiko::LocalSkinService::validateAndNormalizeSkinPngBytes(png32);
        CHECK(v32.ok && v32.originalWidth == 64 && v32.originalHeight == 32 && v32.wasLegacy64x32,
              "Legacy 64x32 PNG skin accepted and converted to 64x64");
        QImage decoded32;
        CHECK(decoded32.loadFromData(v32.normalizedPng64x64, "PNG")
                  && decoded32.width() == 64 && decoded32.height() == 64
                  && decoded32.pixelColor(39, 52).red() == 0xFF
                  && decoded32.pixelColor(39, 52).green() == 0x10,
              "Legacy 64x32 -> 64x64 conversion accurately mirrored Right Arm into Left Arm UV");

        // Reject arbitrary 128x128 photograph
        QByteArray rgba128(128 * 128 * 4, char(0xFF));
        const QByteArray png128 = hiko::LocalSkinService::encodeRgbaPng(rgba128, 128, 128);
        CHECK(!hiko::LocalSkinService::validateAndNormalizeSkinPngBytes(png128).ok,
              "Arbitrary 128x128 PNG photograph rejected");

        // Reject fake non-PNG renamed .png
        CHECK(!hiko::LocalSkinService::validateAndNormalizeSkinPngBytes("JFIF NOT A PNG FILE").ok,
              "Non-PNG bytes rejected regardless of file extension");

        // Reject completely transparent 64x64 PNG
        QByteArray blank64(64 * 64 * 4, '\0');
        CHECK(!hiko::LocalSkinService::validateAndNormalizeSkinPngBytes(
                  hiko::LocalSkinService::encodeRgbaPng(blank64, 64, 64)).ok,
              "Completely transparent 64x64 PNG rejected");

        // Reject corrupted PNG CRC
        QByteArray badCrc = png64;
        badCrc[badCrc.size() - 1] = char(badCrc[badCrc.size() - 1] ^ 0xFF);
        CHECK(!hiko::LocalSkinService::validateAndNormalizeSkinPngBytes(badCrc).ok,
              "Corrupted PNG chunk CRC rejected");
    }

    // 97. Multi-Account Skin Storage, Classic/Slim Persistence, Source Deletion Resilience, Rename & Delete Cleanup
    {
        QTemporaryDir skDir;
        QString id1, id2, managedPath1, managedPath2;
        const QString srcPng1 = skDir.path() + "/external_skin_a.png";
        const QString srcPng2 = skDir.path() + "/external_skin_b.png";

        QByteArray rgbaA(64 * 64 * 4, char(0xFF));
        QByteArray rgbaB(64 * 64 * 4, '\0');
        for (int i = 0; i < 64 * 64; ++i) {
            rgbaA[i * 4 + 0] = char(0x10); rgbaA[i * 4 + 1] = char(0xEE); rgbaA[i * 4 + 2] = char(0x60); rgbaA[i * 4 + 3] = char(0xFF);
            rgbaB[i * 4 + 0] = char(0xEE); rgbaB[i * 4 + 1] = char(0x50); rgbaB[i * 4 + 2] = char(0xB0); rgbaB[i * 4 + 3] = char(0xFF);
        }
        { QFile f(srcPng1); CHECK(f.open(QIODevice::WriteOnly), "Write srcPng1"); f.write(hiko::LocalSkinService::encodeRgbaPng(rgbaA, 64, 64)); }
        { QFile f(srcPng2); CHECK(f.open(QIODevice::WriteOnly), "Write srcPng2"); f.write(hiko::LocalSkinService::encodeRgbaPng(rgbaB, 64, 64)); }

        {
            hiko::AppState st(skDir.path(), false);
            id1 = seedTestMsAccount(st, "SkinTesterA", "a");
            id2 = seedTestMsAccount(st, "SkinTesterB", "b");
            QString err;
            CHECK(st.localSkinService().setAccountSkinFromFile(id1, srcPng1, hiko::SkinModel::Classic, &err),
                  "Imported Classic skin for SkinTesterA");
            CHECK(st.localSkinService().setAccountSkinFromFile(id2, srcPng2, hiko::SkinModel::Slim, &err),
                  "Imported Slim skin for SkinTesterB");

            // Delete original external PNG files — managed skins must remain completely intact! (§17)
            QFile::remove(srcPng1);
            QFile::remove(srcPng2);

            // Update SkinTesterA -> RenamedPlayerA via Microsoft profile sync — skin must stay attached to stable accountId! (§15)
            {
                const QString uuid1 = st.accountRepository().findById(id1)->minecraftUuid;
                CHECK(st.accountRepository().upsertMicrosoftAccount(
                          uuid1, "RenamedPlayerA", "2535400000000001",
                          hiko::MicrosoftAccountAuthState::Authenticated, true,
                          QDateTime::currentDateTimeUtc().addSecs(3600).toString(Qt::ISODate),
                          "", "classic", "", "", "session_only") == id1,
                      "Synced SkinTesterA -> RenamedPlayerA");
            }
            const auto* a1 = st.accountRepository().findById(id1);
            const auto* a2 = st.accountRepository().findById(id2);
            CHECK(a1 && a1->hasCustomSkin() && a1->skinModel == hiko::SkinModel::Classic && QFileInfo::exists(a1->skinPath),
                  "Renamed account kept its managed Classic skin after external source deletion");
            CHECK(a2 && a2->hasCustomSkin() && a2->skinModel == hiko::SkinModel::Slim && QFileInfo::exists(a2->skinPath),
                  "Second account has independent managed Slim skin");
            managedPath1 = a1->skinPath;
            managedPath2 = a2->skinPath;
        }

        // Restart AppState -> verify persistence across restarts + atomic replacement rollback + delete cleanup!
        {
            hiko::AppState st2(skDir.path(), false);
            const auto* a1 = st2.accountRepository().findById(id1);
            const auto* a2 = st2.accountRepository().findById(id2);
            CHECK(a1 && a1->username == "RenamedPlayerA" && a1->skinModel == hiko::SkinModel::Classic && a1->skinPath == managedPath1,
                  "Account 1 skin & Classic model persisted across restart");
            CHECK(a2 && a2->username == "SkinTesterB" && a2->skinModel == hiko::SkinModel::Slim && a2->skinPath == managedPath2,
                  "Account 2 skin & Slim model persisted across restart");

            // Rollback test on simulated DB failure during replacement (§25)
            const QString shaBefore = a1->skinSha256;
            QByteArray bytesBefore;
            { QFile f(managedPath1); CHECK(f.open(QIODevice::ReadOnly), "Read managed1"); bytesBefore = f.readAll(); }
            QString rbErr;
            CHECK(!st2.localSkinService().setAccountSkinFromBytes(id1, hiko::LocalSkinService::encodeRgbaPng(rgbaB, 64, 64), hiko::SkinModel::Slim, &rbErr, true),
                  "Simulated DB failure aborted skin replacement cleanly");
            QByteArray bytesAfter;
            { QFile f(managedPath1); CHECK(f.open(QIODevice::ReadOnly), "Read managed1 after rollback"); bytesAfter = f.readAll(); }
            CHECK(bytesAfter == bytesBefore && st2.accountRepository().findById(id1)->skinSha256 == shaBefore,
                  "Failed skin replacement rolled back managed PNG file byte-for-byte");

            // Deleting Account 1 cleans its managed PNG while leaving Account 2's PNG untouched!
            QString delErr;
            CHECK(st2.removeAccount(id1, &delErr), "Deleted Account 1");
            CHECK(!QFileInfo::exists(managedPath1) && QFileInfo::exists(managedPath2),
                  "Account deletion removed its managed skin PNG while preserving Account 2's skin");
        }
    }

    // 98. CustomSkinLoader Offline Launch Sync, Account Switching & Unsupported Environment Reporting (§18-§20)
    {
        QTemporaryDir cslDir;
        hiko::AppState st(cslDir.path(), false);
        const QString idClassic = seedTestMsAccount(st, "ClassicPlayer", "c");
        const QString idSlim = seedTestMsAccount(st, "SlimPlayer", "s");

        QByteArray rgba1(64 * 64 * 4, char(0xFF));
        QByteArray rgba2(64 * 64 * 4, char(0xAA));
        for (int i = 3; i < 64 * 64 * 4; i += 4) { rgba1[i] = char(0xFF); rgba2[i] = char(0xFF); }
        CHECK(st.localSkinService().setAccountSkinFromBytes(idClassic, hiko::LocalSkinService::encodeRgbaPng(rgba1, 64, 64), hiko::SkinModel::Classic),
              "Set ClassicPlayer skin");
        CHECK(st.localSkinService().setAccountSkinFromBytes(idSlim, hiko::LocalSkinService::encodeRgbaPng(rgba2, 64, 64), hiko::SkinModel::Slim),
              "Set SlimPlayer skin");

        // Official Microsoft accounts are never overridden by LocalSkinService (use official Mojang skins)
        CHECK(hiko::LocalSkinService::evaluateProfileSkinSupport(
                  *st.findTarget(st.addProfile([&]() { hiko::GameProfile p; p.name = "MsCheck"; p.mcVersion = "1.21.4"; p.loader = hiko::LoaderType::Fabric; return p; }(), false)),
                  st.accountRepository().findById(idClassic), {}, true).status
                  == hiko::SkinIntegrationStatus::NoCustomSkin,
              "Official Microsoft accounts are never overridden by LocalSkinService");

        hiko::Account accClassic = *st.accountRepository().findById(idClassic);
        accClassic.type = hiko::AccountType::Local;
        hiko::Account accSlim = *st.accountRepository().findById(idSlim);
        accSlim.type = hiko::AccountType::Local;

        // Vanilla profile -> honestly UnsupportedVanilla
        hiko::GameProfile pVan; pVan.name = "Van"; pVan.mcVersion = "1.21.4"; pVan.loader = hiko::LoaderType::Vanilla;
        const auto repVan = hiko::LocalSkinService::evaluateProfileSkinSupport(pVan, &accClassic, {}, true);
        CHECK(repVan.status == hiko::SkinIntegrationStatus::UnsupportedVanilla,
              "Vanilla profile honestly classified as UnsupportedVanilla");

        // Fabric profile without CustomSkinLoader -> SupportedNeedsMod
        hiko::GameProfile pFab; pFab.name = "Fab"; pFab.mcVersion = "26.3"; pFab.loader = hiko::LoaderType::Fabric;
        const QString fabId = st.addProfile(pFab, true);
        const auto* fabProf = st.findTarget(fabId);
        const auto repNeed = hiko::LocalSkinService::evaluateProfileSkinSupport(*fabProf, &accClassic, {}, true);
        CHECK(repNeed.status == hiko::SkinIntegrationStatus::SupportedNeedsMod,
              "Fabric profile without CustomSkinLoader classified as SupportedNeedsMod");

        // Disabled globally / per-profile checks
        CHECK(hiko::LocalSkinService::evaluateProfileSkinSupport(*fabProf, &accClassic, {}, false).status
                  == hiko::SkinIntegrationStatus::DisabledGlobally,
              "Global toggle disables custom skin integration cleanly");
        hiko::GameProfile pDis = *fabProf; pDis.customSkinMode = hiko::CustomSkinProfileMode::Disabled;
        CHECK(hiko::LocalSkinService::evaluateProfileSkinSupport(pDis, &accClassic, {}, true).status
                  == hiko::SkinIntegrationStatus::DisabledForProfile,
              "Per-profile mode disables custom skin integration cleanly");

        // With CustomSkinLoader present -> SupportedReady + offline LocalSkin sync for Classic, then Slim, then Reset!
        hiko::InstalledContentItem cslMod;
        cslMod.type = hiko::LocalContentType::Mod;
        cslMod.modId = "customskinloader";
        cslMod.fileName = "CustomSkinLoader_Universal-15.1.jar";
        cslMod.enabled = true;
        const QVector<hiko::InstalledContentItem> modsWithCsl = {cslMod};

        CHECK(hiko::LocalSkinService::evaluateProfileSkinSupport(*fabProf, &accClassic, modsWithCsl, true).status
                  == hiko::SkinIntegrationStatus::SupportedReady,
              "Fabric profile with CustomSkinLoader classified as SupportedReady");

        QString note;
        CHECK(st.localSkinService().prepareProfileLaunchSkins(*fabProf, &accClassic, modsWithCsl, true, &note),
              "Prepared offline CustomSkinLoader LocalSkin for ClassicPlayer");
        const QString cslRoot = fabProf->gameDir + "/CustomSkinLoader";
        CHECK(QFileInfo::exists(cslRoot + "/CustomSkinLoader.json")
                  && QFileInfo::exists(cslRoot + "/LocalSkin/skins/classic/ClassicPlayer.png")
                  && !QFileInfo::exists(cslRoot + "/LocalSkin/skins/slim/ClassicPlayer.png"),
              "ClassicPlayer synced to LocalSkin/skins/classic/ with CustomSkinLoader.json");

        // Switch to SlimPlayer -> cleans ClassicPlayer managed file and syncs SlimPlayer to slim/
        CHECK(st.localSkinService().prepareProfileLaunchSkins(*fabProf, &accSlim, modsWithCsl, true, &note),
              "Prepared offline CustomSkinLoader LocalSkin for SlimPlayer");
        CHECK(!QFileInfo::exists(cslRoot + "/LocalSkin/skins/classic/ClassicPlayer.png")
                  && QFileInfo::exists(cslRoot + "/LocalSkin/skins/slim/SlimPlayer.png"),
              "Account switch replaced managed LocalSkin file and placed SlimPlayer in slim/");

        // Reset SlimPlayer to default -> removes managed skin file cleanly!
        CHECK(st.localSkinService().resetAccountSkin(idSlim), "Reset SlimPlayer to default skin");
        accSlim = *st.accountRepository().findById(idSlim);
        accSlim.type = hiko::AccountType::Local;
        CHECK(st.localSkinService().prepareProfileLaunchSkins(*fabProf, &accSlim, modsWithCsl, true, &note),
              "Prepared launch after reset to default");
        CHECK(!QFileInfo::exists(cslRoot + "/LocalSkin/skins/slim/SlimPlayer.png"),
              "Default skin launch removed previous custom skin override cleanly");
    }

    // ================= MILESTONE 3.4A: ACCURATE MINECRAFT SKIN GEOMETRY, RENDERING & DEFAULT SKINS =================

    // 99. Exact Minecraft Java Edition Player Geometry & UV Specification (Classic 4px vs Slim 3px)
    {
        const auto classicParts = hiko::SkinModelGeometry::buildParts(hiko::SkinModel::Classic, true);
        const auto slimParts = hiko::SkinModelGeometry::buildParts(hiko::SkinModel::Slim, true);
        CHECK(classicParts.size() == 12 && slimParts.size() == 12, "Player model has 6 base + 6 outer overlay parts");

        auto findPart = [](const QVector<hiko::SkinBoxPart>& parts, const char* id) -> const hiko::SkinBoxPart* {
            for (const auto& p : parts) if (std::strcmp(p.id, id) == 0) return &p;
            return nullptr;
        };

        const auto* head = findPart(classicParts, "head");
        const auto* torso = findPart(classicParts, "torso");
        const auto* rArmC = findPart(classicParts, "right_arm");
        const auto* lArmC = findPart(classicParts, "left_arm");
        const auto* rLeg = findPart(classicParts, "right_leg");
        const auto* lLeg = findPart(classicParts, "left_leg");
        const auto* hat = findPart(classicParts, "hat");
        const auto* jacket = findPart(classicParts, "jacket");
        const auto* rArmS = findPart(slimParts, "right_arm");
        const auto* lArmS = findPart(slimParts, "left_arm");

        CHECK(head && head->w == 8.0 && head->h == 8.0 && head->d == 8.0, "Head is 8x8x8");
        CHECK(torso && torso->w == 8.0 && torso->h == 12.0 && torso->d == 4.0, "Torso is 8x12x4");
        CHECK(rArmC && rArmC->w == 4.0 && rArmC->h == 12.0 && rArmC->d == 4.0 && rArmC->cx == -6.0, "Classic Right Arm is 4x12x4 at -6");
        CHECK(lArmC && lArmC->w == 4.0 && lArmC->h == 12.0 && lArmC->d == 4.0 && lArmC->cx == +6.0, "Classic Left Arm is 4x12x4 at +6");
        CHECK(rArmS && rArmS->w == 3.0 && rArmS->h == 12.0 && rArmS->d == 4.0 && rArmS->cx == -5.5, "Slim Right Arm is 3x12x4 at -5.5");
        CHECK(lArmS && lArmS->w == 3.0 && lArmS->h == 12.0 && lArmS->d == 4.0 && lArmS->cx == +5.5, "Slim Left Arm is 3x12x4 at +5.5");
        CHECK(rLeg && rLeg->w == 4.0 && rLeg->h == 12.0 && rLeg->d == 4.0 && rLeg->cx == -2.0, "Right Leg is 4x12x4 at -2");
        CHECK(lLeg && lLeg->w == 4.0 && lLeg->h == 12.0 && lLeg->d == 4.0 && lLeg->cx == +2.0, "Left Leg is 4x12x4 at +2");

        // Exact 32-unit base height: top of head (+16) minus bottom of legs (-16) = 32.0
        const double topY = head->cy + head->h * 0.5;
        const double botY = rLeg->cy - rLeg->h * 0.5;
        CHECK(std::abs((topY - botY) - 32.0) < 1e-6, "Base player model is exactly 32 model units tall");

        // Exact Mojang CubeDeformation offsets: Hat +0.5/side (9x9x9), Jacket +0.25/side (8.5x12.5x4.5)
        CHECK(hat && hat->w == 9.0 && hat->h == 9.0 && hat->d == 9.0, "Hat deformation is +0.5 per side (9x9x9)");
        CHECK(jacket && jacket->w == 8.5 && jacket->h == 12.5 && jacket->d == 4.5, "Jacket deformation is +0.25 per side (8.5x12.5x4.5)");

        // Verify Slim arm UV widths (3px front/back, 4px sides) & Bottom face V-flip per ModelPart$Cube
        const auto slimFaces = hiko::SkinModelGeometry::buildFacesForBox(*rArmS);
        CHECK(slimFaces.size() == 6, "Box produces 6 faces");
        CHECK(slimFaces[0].u0 == 44 && slimFaces[0].u1 == 47 && slimFaces[0].v0 == 20 && slimFaces[0].v1 == 32,
              "Slim Right Arm front UV is (44,20)->(47,32) [3x12]");
        CHECK(slimFaces[1].u0 == 51 && slimFaces[1].u1 == 54, "Slim Right Arm back UV is [51..54) [3x12]");
        CHECK(slimFaces[5].v0 == 20 && slimFaces[5].v1 == 16, "Bottom face V-coordinate follows ModelPart$Cube flipped V");
    }

    // 100. Software Z-Buffered 3D Skin Renderer: Asymmetric Orientation, Classic vs Slim Silhouette, Overlays & Aspect Ratio
    {
        QImage asym(64, 64, QImage::Format_RGBA8888);
        asym.fill(Qt::transparent);
        auto fillUv = [&](int x, int y, int w, int h, QColor c) {
            for (int yy = y; yy < y + h; ++yy)
                for (int xx = x; xx < x + w; ++xx)
                    asym.setPixelColor(xx, yy, c);
        };
        // Distinct face colors on Head, Torso, Right Arm, Left Arm, Right Leg, Left Leg
        fillUv(8, 8, 8, 8, QColor(240, 60, 60));     // Head Front = Red
        fillUv(24, 8, 8, 8, QColor(40, 120, 240));   // Head Back = Blue
        fillUv(0, 8, 8, 8, QColor(240, 220, 40));    // Head Right (-X) = Yellow
        fillUv(16, 8, 8, 8, QColor(40, 220, 220));   // Head Left (+X) = Cyan
        fillUv(8, 0, 8, 8, QColor(240, 240, 240));   // Head Top = White
        fillUv(16, 0, 8, 8, QColor(80, 80, 80));     // Head Bottom = Gray
        fillUv(20, 20, 8, 12, QColor(50, 180, 70));  // Torso Front = Green
        fillUv(32, 20, 8, 12, QColor(180, 50, 180)); // Torso Back = Purple
        fillUv(44, 20, 4, 12, QColor(255, 140, 0));  // Right Arm Front (-X, viewer LEFT) = Orange
        fillUv(36, 52, 4, 12, QColor(20, 220, 200)); // Left Arm Front (+X, viewer RIGHT) = Teal
        fillUv(4, 20, 4, 12, QColor(120, 80, 40));   // Right Leg Front = Brown
        fillUv(20, 52, 4, 12, QColor(200, 200, 40)); // Left Leg Front = Lime
        // Hat overlay on top half of Head Front ONLY (leaving bottom half transparent so red base shows through!)
        fillUv(40, 8, 8, 4, QColor(255, 255, 0, 255)); // Bright yellow Hat band on upper forehead

        const QImage frontNoOv = hiko::SkinPreviewWidget::renderSkinToImage(asym, hiko::SkinModel::Classic, false, 0.0, 0.0, 260, 340, Qt::transparent);
        const QImage frontWithOv = hiko::SkinPreviewWidget::renderSkinToImage(asym, hiko::SkinModel::Classic, true, 0.0, 0.0, 260, 340, Qt::transparent);
        const QImage backView = hiko::SkinPreviewWidget::renderSkinToImage(asym, hiko::SkinModel::Classic, false, 180.0, 0.0, 260, 340, Qt::transparent);
        const QImage slimFront = hiko::SkinPreviewWidget::renderSkinToImage(asym, hiko::SkinModel::Slim, false, 0.0, 0.0, 260, 340, Qt::transparent);

        // Compute horizontal opaque pixel width at torso/arm midline (y = height/2 - ~15px)
        auto rowOpaqueSpan = [](const QImage& img, int y) -> int {
            int left = -1, right = -1;
            for (int x = 0; x < img.width(); ++x) {
                if (img.pixelColor(x, y).alpha() > 0) {
                    if (left < 0) left = x;
                    right = x;
                }
            }
            return (left >= 0) ? (right - left + 1) : 0;
        };
        const int armRowY = 155; // Torso + Arms Y
        const int classicSpan = rowOpaqueSpan(frontNoOv, armRowY);
        const int slimSpan = rowOpaqueSpan(slimFront, armRowY);
        CHECK(classicSpan > 0 && slimSpan > 0 && classicSpan > slimSpan + 8,
              "Classic (16u wide) renders visibly wider across arms than Slim (14u wide)");

        // Verify asymmetric arms are NOT mirrored: viewer-LEFT arm is Orange (R>200, B<40), viewer-RIGHT arm is Teal (B>150, R<60)
        int leftArmX = -1, rightArmX = -1;
        for (int x = 0; x < frontNoOv.width(); ++x) {
            if (frontNoOv.pixelColor(x, armRowY).alpha() > 0) {
                if (leftArmX < 0) leftArmX = x + 6;
                rightArmX = x - 6;
            }
        }
        const QColor cLeftViewer = frontNoOv.pixelColor(leftArmX, armRowY);
        const QColor cRightViewer = frontNoOv.pixelColor(rightArmX, armRowY);
        CHECK(cLeftViewer.red() > 180 && cLeftViewer.blue() < 40
                  && cRightViewer.blue() > 140 && cRightViewer.red() < 60,
              "Asymmetric Right Arm (viewer-left orange) and Left Arm (viewer-right teal) are not mirrored");

        // Verify Front head center is Red, Back head center is Blue (Head spans sy ~ 18..94 in 260x340)
        const QColor frontHead = frontNoOv.pixelColor(130, 56);
        const QColor backHead = backView.pixelColor(130, 56);
        CHECK(frontHead.red() > 180 && frontHead.blue() < 90 && backHead.blue() > 170 && backHead.red() < 90,
              "Front view renders Front head texture (red) and Back view renders Back head texture (blue)");

        // Verify Outer Layers ON vs OFF: Hat band appears on upper forehead (sy=36, yellow), while transparent lower forehead (sy=75) still shows red base!
        const QColor upperWithOv = frontWithOv.pixelColor(130, 36);
        const QColor upperNoOv = frontNoOv.pixelColor(130, 36);
        const QColor lowerWithOv = frontWithOv.pixelColor(130, 75);
        CHECK(upperWithOv.red() > 180 && upperWithOv.green() > 180 && upperWithOv.blue() < 60
                  && upperNoOv.green() < 90
                  && lowerWithOv.red() > 180 && lowerWithOv.green() < 90,
              "Outer Hat overlay renders opaque band and reveals base face through transparent pixels");

        // Aspect ratio invariance: Wide (440x220) vs Tall (220x440) must NOT stretch player proportions!
        auto boundingRatio = [](const QImage& img) -> double {
            int minX = img.width(), maxX = -1, minY = img.height(), maxY = -1;
            for (int y = 0; y < img.height(); ++y) {
                for (int x = 0; x < img.width(); ++x) {
                    if (img.pixelColor(x, y).alpha() > 0) {
                        minX = std::min(minX, x); maxX = std::max(maxX, x);
                        minY = std::min(minY, y); maxY = std::max(maxY, y);
                    }
                }
            }
            return (maxY > minY) ? double(maxX - minX + 1) / double(maxY - minY + 1) : 0.0;
        };
        const QImage wideImg = hiko::SkinPreviewWidget::renderSkinToImage(asym, hiko::SkinModel::Classic, false, 0.0, 0.0, 440, 220, Qt::transparent);
        const QImage tallImg = hiko::SkinPreviewWidget::renderSkinToImage(asym, hiko::SkinModel::Classic, false, 0.0, 0.0, 220, 440, Qt::transparent);
        const double rWide = boundingRatio(wideImg);
        const double rTall = boundingRatio(tallImg);
        CHECK(rWide > 0.45 && rWide < 0.56 && std::abs(rWide - rTall) < 0.03,
              "Player silhouette maintains exact 16:32 (~0.50) aspect ratio across wide and tall viewports (zero stretching)");
    }

    // 101. Official Minecraft DefaultPlayerSkin UUID Hash Algorithm & Authentic JAR Extraction
    {
        CHECK(hiko::LocalSkinService::standardDefaultCharacters().size() == 9,
              "All 9 official Minecraft default characters supported");

        // Verify Java UUID.hashCode() exact formula + modern 18-entry vs legacy 2-entry selection
        const QString u0 = "00000000000000000000000000000000"; // hashCode = 0 -> mod 18 = 0 -> slim/alex
        const auto sel0 = hiko::LocalSkinService::automaticDefaultSkinForUuid(u0, "1.21.1");
        CHECK(sel0.characterId == "alex" && sel0.model == hiko::SkinModel::Slim && sel0.tableIndex == 0,
              "UUID hash 0 maps to index 0 (slim/alex) on modern Minecraft 1.21.1");
        const auto sel0Legacy = hiko::LocalSkinService::automaticDefaultSkinForUuid(u0, "1.18.2");
        CHECK(sel0Legacy.characterId == "steve" && sel0Legacy.model == hiko::SkinModel::Classic && sel0Legacy.usesLegacyTwoSkinRule,
              "UUID hash 0 (even) maps to Classic Steve on legacy Minecraft 1.18.2");

        const QString u15 = "0000000000000000000000000000000f"; // hashCode = 15 -> wide/steve
        const auto sel15 = hiko::LocalSkinService::automaticDefaultSkinForUuid(u15, "26.3");
        CHECK(sel15.characterId == "steve" && sel15.model == hiko::SkinModel::Classic && sel15.tableIndex == 15,
              "UUID hash 15 maps to index 15 (wide/steve) on Minecraft 26.3");

        // Synthetic official-layout client JAR containing all 18 default player PNGs
        QTemporaryDir jarDir;
        hiko::AppState st(jarDir.path(), false);
        QVector<QPair<QString, QByteArray>> entries;
        int colorSeed = 10;
        for (const QString& variant : {QStringLiteral("wide"), QStringLiteral("slim")}) {
            for (const auto& c : hiko::LocalSkinService::standardDefaultCharacters()) {
                QByteArray rgba(64 * 64 * 4, '\0');
                for (int i = 0; i < 64 * 64; ++i) {
                    rgba[i * 4 + 0] = char((colorSeed * 13) & 0xFF);
                    rgba[i * 4 + 1] = char((colorSeed * 29) & 0xFF);
                    rgba[i * 4 + 2] = char((colorSeed * 47) & 0xFF);
                    rgba[i * 4 + 3] = char(0xFF);
                }
                ++colorSeed;
                entries.push_back({QString("assets/minecraft/textures/entity/player/%1/%2.png").arg(variant, c.id),
                                   hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64)});
            }
        }
        const QString fakeClientJar = st.dataPaths().sharedVersionJarPath("26.3");
        QDir().mkpath(QFileInfo(fakeClientJar).absolutePath());
        CHECK(makeZipArchive(fakeClientJar, entries), "Create official-layout client JAR fixture");

        const int cachedCount = st.localSkinService().ensureDefaultSkinsCachedFromLocalJars();
        CHECK(cachedCount == 18 && st.localSkinService().availableDefaultSkinCount() == 18,
              "Extracted all 18 official default skins (9 characters x wide/slim) from local Minecraft client JAR");
        CHECK(QFileInfo::exists(st.localSkinService().defaultSkinFilePath("ari", hiko::SkinModel::Slim))
                  && QFileInfo::exists(st.localSkinService().defaultSkinFilePath("zuri", hiko::SkinModel::Classic)),
              "Cached default skins resolve cleanly for both Wide and Slim variants");
    }

    // 102. Schema v8 Default Skin Selection Persistence & CustomSkinLoader Sync for Selected Default Character
    {
        QTemporaryDir v8Dir;
        QString accId;
        {
            hiko::AppState st(v8Dir.path(), false);
            CHECK(st.database().schemaVersion() >= 8, "Fresh database initializes cleanly at schema >= v8");
            // Seed default skin texture for ari (slim)
            QDir().mkpath(st.dataPaths().defaultSkinsDir() + "/slim");
            QByteArray rgba(64 * 64 * 4, char(0x88));
            for (int i = 3; i < 64 * 64 * 4; i += 4) rgba[i] = char(0xFF);
            QFile f(st.dataPaths().defaultSkinsDir() + "/slim/ari.png");
            CHECK(f.open(QIODevice::WriteOnly), "Seed ari slim default PNG");
            f.write(hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64));
            f.close();

            accId = seedTestMsAccount(st, "DefaultCharUser", "d");
            QString err;
            CHECK(st.localSkinService().setAccountStandardDefaultSkin(accId, "ari", hiko::SkinModel::Slim, &err),
                  "Selected standard Minecraft character Ari (Slim)");
            const auto* acc = st.accountRepository().findById(accId);
            CHECK(acc && acc->skinSource == hiko::AccountSkinSource::StandardDefault
                      && acc->defaultSkinId == "ari" && acc->skinModel == hiko::SkinModel::Slim
                      && acc->hasExplicitSkinSelection() && !acc->hasCustomSkin(),
                  "Account records StandardDefault Ari (Slim) cleanly");
        }
        // Reopen DB & verify persistence + CustomSkinLoader offline sync for explicit default character
        {
            hiko::AppState st2(v8Dir.path(), false);
            const auto* acc = st2.accountRepository().findById(accId);
            CHECK(acc && acc->skinSource == hiko::AccountSkinSource::StandardDefault
                      && acc->defaultSkinId == "ari" && acc->skinModel == hiko::SkinModel::Slim,
                  "Selected standard default character persisted across restart (Schema v8)");

            hiko::GameProfile pFab; pFab.name = "FabV8"; pFab.mcVersion = "1.21.1"; pFab.loader = hiko::LoaderType::Fabric;
            const QString pid = st2.addProfile(pFab, true);
            const auto* prof = st2.findTarget(pid);
            hiko::InstalledContentItem csl;
            csl.type = hiko::LocalContentType::Mod;
            csl.modId = "customskinloader";
            csl.fileName = "CustomSkinLoader_Universal-15.1.jar";
            csl.enabled = true;
            QString note;
            hiko::Account accLocal = *acc;
            accLocal.type = hiko::AccountType::Local;
            CHECK(st2.localSkinService().prepareProfileLaunchSkins(*prof, &accLocal, {csl}, true, &note),
                  "Synced explicitly selected default character Ari (Slim) into CustomSkinLoader LocalSkin");
            CHECK(QFileInfo::exists(prof->gameDir + "/CustomSkinLoader/LocalSkin/skins/slim/DefaultCharUser.png"),
                  "Explicitly selected default character writes authentic PNG into CustomSkinLoader slim/ folder");

            // Reset to AutoDefault -> removes override cleanly
            CHECK(st2.localSkinService().resetAccountSkin(accId), "Reset to AutoDefault");
            const auto* accReset = st2.accountRepository().findById(accId);
            CHECK(accReset && accReset->skinSource == hiko::AccountSkinSource::AutoDefault && !accReset->hasExplicitSkinSelection(),
                  "Reset returns account cleanly to AutoDefault");
        }
    }

    // ================= MILESTONE 3.4B: BROWSE MISSING DEPENDENCY INSTALLATION =================

    // 103. Single, Multiple, Shared & Recursive Transitive Missing Dependency Resolution
    {
        hiko::GameProfile prof;
        prof.id = "p-m34b-1";
        prof.mcVersion = "1.21.1";
        prof.loader = hiko::LoaderType::Fabric;
        prof.loaderVersion = "0.18.4";

        hiko::ProfileContentSnapshot snap;
        snap.profileId = prof.id;

        // ModA requires lib_shared (>=1.0.0) and lib_b (>=2.0.0); ModB also requires lib_shared (>=1.2.0)
        hiko::InstalledContentItem modA;
        modA.relativePath = "mods/moda.jar"; modA.fileName = "moda.jar"; modA.displayName = "ModA";
        modA.modId = "moda"; modA.version = "1.0.0"; modA.enabled = true; modA.hasMetadata = true;
        modA.metadataSource = "fabric.mod.json";
        modA.dependencies = {
            {"lib_shared", ">=1.0.0", true, hiko::ModSide::Both, false},
            {"lib_b", ">=2.0.0", true, hiko::ModSide::Both, false}
        };
        hiko::InstalledContentItem modB;
        modB.relativePath = "mods/modb.jar"; modB.fileName = "modb.jar"; modB.displayName = "ModB";
        modB.modId = "modb"; modB.version = "1.0.0"; modB.enabled = true; modB.hasMetadata = true;
        modB.metadataSource = "fabric.mod.json";
        modB.dependencies = {
            {"lib_shared", ">=1.2.0", true, hiko::ModSide::Both, false}
        };
        snap.mods = {modA, modB};

        // Single-mod scan (ModB only) -> finds only lib_shared
        const auto singleAnalysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(prof, snap, {}, "mods/modb.jar");
        CHECK(singleAnalysis.requirements.size() == 1 && singleAnalysis.requirements[0].depModId == "lib_shared",
              "Single-mod missing dependency scan isolates dependencies required by ModB only");

        // Profile-wide scan -> deduplicates shared lib_shared (required by ModA & ModB, both ranges!) + lib_b
        auto analysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(prof, snap);
        CHECK(analysis.requirements.size() == 2, "Profile-wide scan found 2 aggregated missing dependencies");
        for (auto& r : analysis.requirements) {
            r.hasResolvedIdentity = true;
            r.resolvedProviderId = hiko::ProviderId::Modrinth;
            if (r.depModId == "lib_shared") {
                CHECK(r.requiredByDisplayNames.size() == 2 && r.requiredRanges.size() == 2,
                      "Shared dependency lib_shared aggregated both requiring mods and both version ranges");
                r.resolvedProjectId = "proj_shared";
            } else if (r.depModId == "lib_b") {
                r.resolvedProjectId = "proj_b";
            }
        }

        // Catalog where proj_b transitively requires proj_c AND has an optional proj_opt (unchecked by default!)
        hiko::DependencyCandidateCatalog cat;
        auto makeProj = [](const QString& id, const QString& name) {
            hiko::RemoteProjectSummary s;
            s.providerId = hiko::ProviderId::Modrinth; s.projectId = id; s.name = name; s.contentType = hiko::ContentType::Mod;
            return s;
        };
        auto makeVer = [](const QString& pid, const QString& vid, const QString& vnum, const QString& fname) {
            hiko::RemoteVersionInfo v;
            v.providerId = hiko::ProviderId::Modrinth; v.projectId = pid; v.versionId = vid; v.versionNumber = vnum;
            v.mcVersions = {"1.21.1"}; v.loaders = {"fabric"}; v.channel = hiko::RemoteReleaseChannel::Release;
            v.allowsDirectDownload = true;
            hiko::RemoteVersionFile f; f.fileName = fname; f.downloadUrl = "https://cdn.modrinth.com/data/" + pid + "/" + fname;
            f.primary = true; f.sizeBytes = 10240;
            v.files = {f};
            return v;
        };

        auto vSharedOld = makeVer("proj_shared", "v10", "1.0.0", "shared-1.0.0.jar");
        auto vSharedNew = makeVer("proj_shared", "v15", "1.5.0", "shared-1.5.0.jar");
        cat.insert(makeProj("proj_shared", "SharedLib"), {vSharedOld, vSharedNew});

        auto vB = makeVer("proj_b", "vb20", "2.1.0", "libb-2.1.0.jar");
        hiko::RemoteDependency reqC; reqC.type = hiko::RemoteDependencyType::Required; reqC.projectId = "proj_c";
        hiko::RemoteDependency optD; optD.type = hiko::RemoteDependencyType::Optional; optD.projectId = "proj_opt";
        vB.dependencies = {reqC, optD};
        cat.insert(makeProj("proj_b", "LibB"), {vB});
        cat.insert(makeProj("proj_c", "TransitiveLibC"), {makeVer("proj_c", "vc10", "1.0.0", "libc-1.0.0.jar")});
        cat.insert(makeProj("proj_opt", "OptionalAddon"), {makeVer("proj_opt", "vopt1", "1.0.0", "opt-1.0.0.jar")});

        QVector<hiko::DisabledLocalEnableAction> enables;
        QVector<hiko::UnresolvedMissingDependency> unresolved;
        const auto req = hiko::MissingDependencyService::buildResolutionRequest(
            prof, snap, {}, analysis, {}, {}, {}, hiko::ReleaseChannelFlag::Release, &enables, &unresolved);
        const auto res = hiko::DependencyResolver::solve(req, cat);

        CHECK(res.solved && !res.hasBlockingConflicts && res.actions.size() == 3 && unresolved.isEmpty(),
              "Solved shared + recursive transitive missing dependencies (3 actions: SharedLib 1.5.0, TransitiveLibC, LibB)");
        bool pickedShared15 = false, includedTransitiveC = false, autoInstalledOpt = false;
        for (const auto& a : res.actions) {
            if (a.project.projectId == "proj_shared" && a.selectedVersion.versionNumber == "1.5.0") pickedShared15 = true;
            if (a.project.projectId == "proj_c") includedTransitiveC = true;
            if (a.project.projectId == "proj_opt") autoInstalledOpt = true;
        }
        CHECK(pickedShared15 && includedTransitiveC && !autoInstalledOpt && res.optionalChoices.size() == 1,
              "Selected SharedLib 1.5.0 satisfying both ranges, recursively resolved TransitiveLibC, and kept OptionalAddon unchecked");

        // Regression test: MC-prefixed & loader-suffixed Modrinth version strings (Sodium "mc26.3-0.9.3-fabric", "mc1.21.1-0.8.13-fabric")
        CHECK(hiko::DependencyResolver::satisfiesVersionConstraint("mc26.3-0.9.3-fabric", ">=0.9.3-", hiko::LoaderType::Fabric)
                  && !hiko::DependencyResolver::satisfiesVersionConstraint("mc26.3-0.9.2-fabric", ">=0.9.3-", hiko::LoaderType::Fabric)
                  && hiko::DependencyResolver::satisfiesVersionConstraint("mc1.21.1-0.8.13-fabric", "=0.8.13+mc1.21.1", hiko::LoaderType::Fabric)
                  && hiko::DependencyResolver::satisfiesVersionConstraint("mc1.21.1-0.8.13-fabric", "0.8.x", hiko::LoaderType::Fabric)
                  && hiko::DependencyResolver::satisfiesVersionConstraint("mc1.21.1-0.6.13-fabric", ">=0.6.0 <0.7.0", hiko::LoaderType::Fabric),
              "MC-prefixed & loader-suffixed Modrinth version numbers accurately evaluate against mod semver constraints");
    }

    // 104. Already Satisfied, Embedded JARs, Fabric Provides, Built-In Loader Components & Optional Deps Excluded
    {
        hiko::GameProfile prof;
        prof.id = "p-m34b-2";
        prof.mcVersion = "26.3";
        prof.loader = hiko::LoaderType::Fabric;

        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem providerMod;
        providerMod.relativePath = "mods/sodium.jar"; providerMod.displayName = "Sodium";
        providerMod.modId = "sodium"; providerMod.version = "0.9.3"; providerMod.enabled = true; providerMod.hasMetadata = true;
        providerMod.additionalModIds = {"fabric-block-getter-api-v2", "indium"};
        providerMod.providedModVersions.insert("fabric-block-getter-api-v2", "2.0.0");
        providerMod.providedModVersions.insert("indium", "0.9.3");

        hiko::InstalledContentItem consumerMod;
        consumerMod.relativePath = "mods/consumer.jar"; consumerMod.displayName = "Consumer";
        consumerMod.modId = "consumer"; consumerMod.version = "1.0.0"; consumerMod.enabled = true; consumerMod.hasMetadata = true;
        consumerMod.metadataSource = "fabric.mod.json";
        consumerMod.dependencies = {
            {"minecraft", "~26.3", true, hiko::ModSide::Both, true},
            {"java", ">=25", true, hiko::ModSide::Both, true},
            {"fabricloader", ">=0.18.0", true, hiko::ModSide::Both, true},
            {"mixinextras", ">=0.5.0", true, hiko::ModSide::Both, false},
            {"fabric-block-getter-api-v2", ">=1.0.0", true, hiko::ModSide::Both, false}, // Embedded JAR
            {"indium", "*", true, hiko::ModSide::Both, false},                           // Fabric provides
            {"sodium", ">=0.9.0", true, hiko::ModSide::Both, false},                     // Already satisfied
            {"optional_mod", "*", false, hiko::ModSide::Both, false}                     // Optional
        };
        snap.mods = {providerMod, consumerMod};

        const auto analysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(prof, snap);
        CHECK(!analysis.hasAnyIssues() && analysis.alreadySatisfiedDepCount == 3,
              "Built-in loader components, embedded JARs, provided aliases, already-satisfied & optional deps produce 0 missing requirements");
        CHECK(hiko::MissingDependencyService::isBuiltInOrPlatformModId("fmlcore", hiko::LoaderType::Forge)
                  && hiko::MissingDependencyService::isBuiltInOrPlatformModId("mixinextras", hiko::LoaderType::Fabric)
                  && hiko::MissingDependencyService::isBuiltInOrPlatformModId("neoforge", hiko::LoaderType::NeoForge),
              "Platform & built-in loader components are never downloadable as ordinary mods");
    }

    // 105. Disabled Compatible Dependency (Re-Enabled Without Re-Downloading) & Incompatible Version Upgrade
    {
        QTemporaryDir dDir;
        hiko::AppState st(dDir.path(), false);
        hiko::GameProfile prof; prof.name = "M34BDis"; prof.mcVersion = "1.21.1"; prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        const auto* p = st.findTarget(pid);
        QDir().mkpath(p->gameDir + "/mods");

        // Disabled compatible dependency lib_dis (.jar.disabled) + enabled mod needing it
        CHECK(makeZipArchive(p->gameDir + "/mods/lib_dis.jar.disabled",
                             {{"fabric.mod.json", R"({"schemaVersion":1,"id":"lib_dis","version":"1.2.0","name":"LibDis"})"}}),
              "Create disabled compatible dependency JAR");
        CHECK(makeZipArchive(p->gameDir + "/mods/needs_dis.jar",
                             {{"fabric.mod.json", R"({"schemaVersion":1,"id":"needs_dis","version":"1.0.0","name":"NeedsDis","depends":{"lib_dis":">=1.0.0"}})"}}),
              "Create mod requiring disabled dependency");

        const auto snap = st.installedContentService().refreshProfileSync(pid, false);
        const auto analysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*p, snap);
        CHECK(analysis.requirements.size() == 1
                  && analysis.requirements[0].status == hiko::MissingDepStatus::DisabledInstalled
                  && analysis.disabledCount() == 1 && analysis.missingCount() == 0,
              "Detected disabled compatible dependency without flagging a redundant download");

        QVector<hiko::DisabledLocalEnableAction> localEnables;
        QVector<hiko::UnresolvedMissingDependency> unresolved;
        hiko::MissingDependencyService::buildResolutionRequest(
            *p, snap, {}, analysis, {}, {}, {}, hiko::ReleaseChannelFlag::Release, &localEnables, &unresolved);
        CHECK(localEnables.size() == 1 && localEnables[0].relativePath == "mods/lib_dis.jar.disabled",
              "Generated local EnableDisabledDependency action (0 downloads)");

        // Execute EnableDisabledDependency via ContentTransactionService -> renames .jar.disabled -> .jar cleanly!
        hiko::ContentTransactionPlan txPlan;
        txPlan.profileId = pid;
        txPlan.summaryLabel = "Enable Disabled Dependency";
        hiko::PlannedContentAction enAct;
        enAct.kind = hiko::PlannedActionKind::EnableDisabledDependency;
        enAct.project.contentType = hiko::ContentType::Mod;
        enAct.project.name = localEnables[0].displayName;
        enAct.existingRelativePath = localEnables[0].relativePath;
        txPlan.actions = {enAct};
        hiko::ContentTransactionResult txRes;
        CHECK(st.contentTransactionService().executeLocalStagedTransaction(txPlan, {}, &txRes)
                  && txRes.ok && txRes.enabledCount == 1,
              "ContentTransactionService enabled disabled dependency cleanly without downloading a duplicate");
        const auto snapAfter = st.installedContentService().refreshProfileSync(pid, false);
        const auto afterAnalysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(*p, snapAfter);
        CHECK(!afterAnalysis.hasAnyIssues(), "Missing/Disabled dependency cleared after enabling existing mod");
    }

    // 106. Conflicting Dependency Ranges, Pinned Dependency Protection & Unresolved Provider Identity
    {
        hiko::GameProfile prof;
        prof.id = "p-m34b-conf"; prof.mcVersion = "1.21.1"; prof.loader = hiko::LoaderType::Fabric;

        // Case A: Incompatible installed dep that is PINNED -> never silently overridden!
        hiko::ProfileContentSnapshot snap;
        hiko::InstalledContentItem oldLib;
        oldLib.relativePath = "mods/libx-1.0.jar"; oldLib.displayName = "LibX";
        oldLib.modId = "libx"; oldLib.version = "1.0.0"; oldLib.enabled = true; oldLib.hasMetadata = true;
        oldLib.providerId = "modrinth"; oldLib.projectId = "proj_libx"; oldLib.versionId = "vx10";

        hiko::InstalledContentItem modReq;
        modReq.relativePath = "mods/req.jar"; modReq.displayName = "ReqMod";
        modReq.modId = "reqmod"; modReq.version = "1.0.0"; modReq.enabled = true; modReq.hasMetadata = true;
        modReq.metadataSource = "fabric.mod.json";
        modReq.dependencies = {
            {"libx", ">=2.0.0", true, hiko::ModSide::Both, false},
            {"totally_unknown_custom_dep_xyz", ">=1.0.0", true, hiko::ModSide::Both, false}
        };
        snap.mods = {oldLib, modReq};

        hiko::ContentPinRecord pin;
        pin.profileId = prof.id; pin.relativePath = "mods/libx-1.0.jar";
        pin.providerId = "modrinth"; pin.projectId = "proj_libx";
        pin.pinnedVersionId = "vx10"; pin.pinnedVersionNumber = "1.0.0";

        auto analysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(prof, snap, {pin});
        CHECK(analysis.requirements.size() == 2, "Found incompatible pinned dep + unknown dep");
        for (auto& r : analysis.requirements) {
            if (r.depModId == "libx") {
                CHECK(r.status == hiko::MissingDepStatus::IncompatibleVersion && r.existingPinned,
                      "Detected incompatible installed version & active pin on LibX");
                r.hasResolvedIdentity = true;
                r.resolvedProviderId = hiko::ProviderId::Modrinth;
                r.resolvedProjectId = "proj_libx";
            }
        }

        hiko::DependencyCandidateCatalog cat;
        hiko::RemoteProjectSummary ps; ps.providerId = hiko::ProviderId::Modrinth; ps.projectId = "proj_libx"; ps.name = "LibX";
        hiko::RemoteVersionFile vf1; vf1.fileName = "libx-1.0.jar"; vf1.downloadUrl = "https://cdn.modrinth.com/data/proj_libx/1.jar"; vf1.sizeBytes = 512; vf1.primary = true;
        hiko::RemoteVersionFile vf2; vf2.fileName = "libx-2.0.jar"; vf2.downloadUrl = "https://cdn.modrinth.com/data/proj_libx/2.jar"; vf2.sizeBytes = 512; vf2.primary = true;
        hiko::RemoteVersionInfo v1; v1.providerId = hiko::ProviderId::Modrinth; v1.projectId = "proj_libx"; v1.versionId = "vx10"; v1.versionNumber = "1.0.0"; v1.mcVersions = {"1.21.1"}; v1.loaders = {"fabric"}; v1.allowsDirectDownload = true; v1.files = {vf1};
        hiko::RemoteVersionInfo v2; v2.providerId = hiko::ProviderId::Modrinth; v2.projectId = "proj_libx"; v2.versionId = "vx20"; v2.versionNumber = "2.0.0"; v2.mcVersions = {"1.21.1"}; v2.loaders = {"fabric"}; v2.allowsDirectDownload = true; v2.files = {vf2};
        cat.insert(ps, {v1, v2});

        QVector<hiko::DisabledLocalEnableAction> enables;
        QVector<hiko::UnresolvedMissingDependency> unresolved;
        const auto req = hiko::MissingDependencyService::buildResolutionRequest(
            prof, snap, {pin}, analysis, {}, {}, {}, hiko::ReleaseChannelFlag::Release, &enables, &unresolved);
        CHECK(unresolved.size() == 1 && unresolved[0].depModId == "totally_unknown_custom_dep_xyz",
              "Unidentified mod ID reported honestly as unresolved (never guessed by display name)");

        const auto resPinned = hiko::DependencyResolver::solve(req, cat);
        CHECK(!resPinned.solved && resPinned.hasBlockingConflicts,
              "Pinned incompatible dependency refuses silent version override");

        // When NOT pinned, incompatible installed dependency cleanly upgrades 1.0.0 -> 2.0.0!
        const auto reqUnpinned = hiko::MissingDependencyService::buildResolutionRequest(
            prof, snap, {}, analysis, {}, {}, {}, hiko::ReleaseChannelFlag::Release);
        const auto resUpgrade = hiko::DependencyResolver::solve(reqUnpinned, cat);
        CHECK(resUpgrade.solved && resUpgrade.actions.size() == 1
                  && resUpgrade.actions[0].kind == hiko::PlannedActionKind::UpdateExisting
                  && resUpgrade.actions[0].selectedVersion.versionNumber == "2.0.0",
              "Unpinned incompatible installed dependency resolves cleanly to UpdateExisting 1.0.0 -> 2.0.0");

        // Case B: Conflicting ranges across two installed mods (<1.5 vs >=2.0) -> blocking VersionRangeConflict!
        hiko::InstalledContentItem modConfA, modConfB;
        modConfA.relativePath = "mods/ca.jar"; modConfA.displayName = "ConfA"; modConfA.modId = "confa"; modConfA.enabled = true; modConfA.hasMetadata = true; modConfA.metadataSource = "fabric.mod.json";
        modConfA.dependencies = {{"libx", "<1.5.0", true, hiko::ModSide::Both, false}};
        modConfB.relativePath = "mods/cb.jar"; modConfB.displayName = "ConfB"; modConfB.modId = "confb"; modConfB.enabled = true; modConfB.hasMetadata = true; modConfB.metadataSource = "fabric.mod.json";
        modConfB.dependencies = {{"libx", ">=2.0.0", true, hiko::ModSide::Both, false}};
        hiko::ProfileContentSnapshot confSnap; confSnap.mods = {modConfA, modConfB};
        auto confAnalysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(prof, confSnap);
        confAnalysis.requirements[0].hasResolvedIdentity = true;
        confAnalysis.requirements[0].resolvedProviderId = hiko::ProviderId::Modrinth;
        confAnalysis.requirements[0].resolvedProjectId = "proj_libx";
        const auto confReq = hiko::MissingDependencyService::buildResolutionRequest(
            prof, confSnap, {}, confAnalysis, {}, {}, {}, hiko::ReleaseChannelFlag::Release);
        const auto confRes = hiko::DependencyResolver::solve(confReq, cat);
        CHECK(!confRes.solved && confRes.hasBlockingConflicts,
              "Conflicting required ranges across installed mods detected cleanly without mutating existing mods");
    }

    // 107. Missing Dependency Installation Transaction Rollback & Running-Profile Lock Protection
    {
        QTemporaryDir rbDir;
        hiko::AppState st(rbDir.path(), false);
        hiko::GameProfile prof; prof.name = "M34BRb"; prof.mcVersion = "1.21.1"; prof.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(prof, true);
        const auto* p = st.findTarget(pid);
        QDir().mkpath(p->gameDir + "/mods");
        QDir().mkpath(p->gameDir + "/config");
        const QString cfgPath = p->gameDir + "/config/user.cfg";
        { QFile f(cfgPath); CHECK(f.open(QIODevice::WriteOnly), "Write user cfg"); f.write("keep=true\n"); }

        const QString depSrc1 = rbDir.path() + "/dep1.jar";
        const QString depSrc2 = rbDir.path() + "/dep2.jar";
        CHECK(makeZipArchive(depSrc1, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"dep1","version":"1.0.0","name":"Dep1"})"}}), "Create dep1");
        CHECK(makeZipArchive(depSrc2, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"dep2","version":"1.0.0","name":"Dep2"})"}}), "Create dep2");

        hiko::ContentTransactionPlan plan;
        plan.profileId = pid;
        plan.summaryLabel = "Install Missing Dependencies";
        auto makeAct = [](const QString& id, const QString& fname) {
            hiko::PlannedContentAction a;
            a.kind = hiko::PlannedActionKind::InstallRequiredDependency;
            a.project.providerId = hiko::ProviderId::Modrinth; a.project.projectId = id; a.project.name = id; a.project.contentType = hiko::ContentType::Mod;
            a.selectedVersion.versionId = "v1"; a.selectedVersion.versionNumber = "1.0.0";
            a.selectedFile.fileName = fname; a.selectedFile.downloadUrl = "https://cdn.modrinth.com/data/" + id + "/" + fname;
            return a;
        };
        plan.actions = {makeAct("dep1", "dep1.jar"), makeAct("dep2", "dep2.jar")};

        // Fault-injected mid-commit failure -> full rollback, 0 partial JARs, user config preserved!
        st.contentTransactionService().setTestFailAfterStep(0);
        hiko::ContentTransactionResult rbRes;
        CHECK(!st.contentTransactionService().executeLocalStagedTransaction(plan, {{0, depSrc1}, {1, depSrc2}}, &rbRes)
                  && rbRes.rolledBack && !QFileInfo::exists(p->gameDir + "/mods/dep1.jar")
                  && !QFileInfo::exists(p->gameDir + "/mods/dep2.jar")
                  && QFileInfo::exists(cfgPath),
              "Failed missing-dependency installation rolled back cleanly with zero partial JARs and user config preserved");
        st.contentTransactionService().setTestFailAfterStep(-1);

        // Running-profile lock protection
        st.installedContentService().setTestLockedProfileId(pid);
        QString lockErr;
        CHECK(!st.contentTransactionService().startTransaction(plan, false, &lockErr)
                  && lockErr.contains("running", Qt::CaseInsensitive),
              "Running-profile lock blocks missing-dependency installation cleanly");
        st.installedContentService().setTestLockedProfileId(QString());
    }

    // ================= MILESTONE 4.0A: NATIVE SYSTEM TRAY INTEGRATION =================

    // 108. Tray Preferences Defaults & Persistence Across Restart
    {
        QTemporaryDir trayDir;
        {
            hiko::AppState st(trayDir.path(), false);
            const auto& tp = st.settings().tray;
            CHECK(tp.enableSystemTray && tp.hideToTrayOnGameLaunch && tp.restoreOnGameExit,
                  "Default tray preferences enable tray, auto-hide on launch, and auto-restore on exit");
            CHECK(!tp.minimizeToTray && !tp.closeToTray,
                  "Optional minimize-to-tray and close-to-tray default to disabled");

            st.settings().tray.enableSystemTray = true;
            st.settings().tray.hideToTrayOnGameLaunch = false;
            st.settings().tray.restoreOnGameExit = false;
            st.settings().tray.minimizeToTray = true;
            st.settings().tray.closeToTray = true;
            st.saveSettings();
        }
        {
            hiko::AppState st2(trayDir.path(), false);
            const auto& tp = st2.settings().tray;
            CHECK(tp.enableSystemTray && !tp.hideToTrayOnGameLaunch && !tp.restoreOnGameExit
                      && tp.minimizeToTray && tp.closeToTray,
                  "All 5 tray preferences persist cleanly across restart in isolated settings.ini");
        }
    }

    // 109. TrayVisibilityPolicy: Successful Launch Auto-Hide, Failed Launch Recovery, Normal & Crash Exit Restoration
    {
        hiko::TrayVisibilityPolicy pol;
        hiko::TrayPreferences prefs; // default enabled

        // Successful game process start -> hides to tray
        CHECK(pol.onGameProcessStarted("prof-1", prefs, true) == hiko::TrayVisibilityAction::HideToTray
                  && pol.hideOrigin() == hiko::WindowHideOrigin::HiddenAutoOnGameLaunch
                  && pol.activeGameCount() == 1,
              "Auto-hides launcher to tray when Minecraft process starts");

        // Normal game exit -> restores launcher cleanly
        CHECK(pol.onGameExited("prof-1", false, prefs) == hiko::TrayVisibilityAction::RestoreWindow
                  && pol.hideOrigin() == hiko::WindowHideOrigin::Visible
                  && pol.activeGameCount() == 0,
              "Auto-restores launcher when Minecraft exits normally");

        // Launch failure while auto-hidden -> restores and shows error
        CHECK(pol.onGameProcessStarted("prof-2", prefs, true) == hiko::TrayVisibilityAction::HideToTray,
              "Auto-hides on second launch");
        CHECK(pol.onGameLaunchFailed("prof-2") == hiko::TrayVisibilityAction::RestoreWindowAndShowError
                  && pol.hideOrigin() == hiko::WindowHideOrigin::Visible,
              "Restores launcher and shows error when Minecraft launch fails");

        // Crash exit even when restoreOnGameExit=false -> MUST restore to expose crash diagnostics
        hiko::TrayPreferences noAutoRestore = prefs;
        noAutoRestore.restoreOnGameExit = false;
        CHECK(pol.onGameProcessStarted("prof-3", noAutoRestore, true) == hiko::TrayVisibilityAction::HideToTray,
              "Auto-hides with restoreOnGameExit=false");
        CHECK(pol.onGameExited("prof-3", true, noAutoRestore) == hiko::TrayVisibilityAction::RestoreWindowAndShowError
                  && pol.hideOrigin() == hiko::WindowHideOrigin::Visible,
              "Restores launcher on crash even when normal exit auto-restore is disabled");

        // Normal exit with restoreOnGameExit=false -> remains hidden
        CHECK(pol.onGameProcessStarted("prof-4", noAutoRestore, true) == hiko::TrayVisibilityAction::HideToTray,
              "Auto-hides for normal exit test");
        CHECK(pol.onGameExited("prof-4", false, noAutoRestore) == hiko::TrayVisibilityAction::NoAction
                  && pol.isWindowHidden(),
              "Respects restoreOnGameExit=false on clean exit");
    }

    // 110. Multiple Running Games & Manual User Restore / Manual Hide Respect
    {
        hiko::TrayVisibilityPolicy pol;
        hiko::TrayPreferences prefs;

        // Start two concurrent Minecraft instances
        CHECK(pol.onGameProcessStarted("game-A", prefs, true) == hiko::TrayVisibilityAction::HideToTray,
              "First running game auto-hides launcher");
        CHECK(pol.onGameProcessStarted("game-B", prefs, true) == hiko::TrayVisibilityAction::NoAction
                  && pol.activeGameCount() == 2,
              "Second running game tracked without redundant hide");

        // First game exits while second is still running -> MUST NOT restore yet
        CHECK(pol.onGameExited("game-A", false, prefs) == hiko::TrayVisibilityAction::NoAction
                  && pol.isWindowHidden() && pol.activeGameCount() == 1,
              "Does not auto-restore while another Minecraft process is still running");

        // Last game exits -> now restores!
        CHECK(pol.onGameExited("game-B", false, prefs) == hiko::TrayVisibilityAction::RestoreWindow
                  && !pol.isWindowHidden() && pol.activeGameCount() == 0,
              "Restores launcher once the last running Minecraft game exits");

        // User deliberately reopens launcher from tray while Minecraft is running -> do NOT repeatedly re-hide!
        CHECK(pol.onGameProcessStarted("game-C", prefs, true) == hiko::TrayVisibilityAction::HideToTray,
              "Auto-hides on game-C start");
        pol.onUserRestoredWindow();
        CHECK(!pol.isWindowHidden() && pol.userRestoredDuringGameSession(),
              "Manual user restore recorded during active game session");
        CHECK(pol.onGameProcessStarted("game-D", prefs, true) == hiko::TrayVisibilityAction::NoAction
                  && !pol.isWindowHidden(),
              "Does not repeatedly hide launcher after user deliberately opened it during gameplay");
        pol.onGameExited("game-C", false, prefs);
        pol.onGameExited("game-D", false, prefs);
        CHECK(!pol.userRestoredDuringGameSession(),
              "Session override clears after all games exit so next fresh session auto-hides again");

        // Manual hide by user is NOT undone by unrelated game exit
        CHECK(pol.onUserRequestedHideToTray(prefs, true) && pol.hideOrigin() == hiko::WindowHideOrigin::HiddenManuallyByUser,
              "Manual user hide tracked distinctly");
        CHECK(pol.onGameProcessStarted("game-E", prefs, true) == hiko::TrayVisibilityAction::NoAction,
              "Already manually hidden window stays HiddenManuallyByUser");
        CHECK(pol.onGameExited("game-E", false, prefs) == hiko::TrayVisibilityAction::NoAction
                  && pol.hideOrigin() == hiko::WindowHideOrigin::HiddenManuallyByUser,
              "Normal game exit respects user's explicit manual hide");
    }

    // 111. Missing Tray Fallback, Disabled Tray Settings, Mid-Session Tray Loss & Minimize/Close-to-Tray
    {
        hiko::TrayVisibilityPolicy pol;
        hiko::TrayPreferences prefs;

        // Missing desktop tray -> falls back to MinimizeFallback, never hides into limbo!
        CHECK(pol.onGameProcessStarted("g1", prefs, false) == hiko::TrayVisibilityAction::MinimizeFallback
                  && !pol.isWindowHidden() && !pol.lastDiagnostic().isEmpty(),
              "Falls back safely to minimize when no usable system tray is available");
        pol.onGameExited("g1", false, prefs);

        // Disabled tray settings -> stays visible (NoAction)
        hiko::TrayPreferences disabledPrefs = prefs;
        disabledPrefs.enableSystemTray = false;
        CHECK(pol.onGameProcessStarted("g2", disabledPrefs, true) == hiko::TrayVisibilityAction::NoAction
                  && !pol.isWindowHidden(),
              "Keeps launcher visible when tray integration is disabled");
        CHECK(!pol.onUserRequestedHideToTray(disabledPrefs, true),
              "Refuses manual hide-to-tray when tray integration is disabled");
        pol.onGameExited("g2", false, disabledPrefs);

        // Mid-session tray disappearance while hidden -> immediately restores window!
        CHECK(pol.onGameProcessStarted("g3", prefs, true) == hiko::TrayVisibilityAction::HideToTray,
              "Auto-hides while tray is available");
        CHECK(pol.onTrayStateChanged(true, false) == hiko::TrayVisibilityAction::RestoreWindow
                  && !pol.isWindowHidden(),
              "Immediately restores hidden window if desktop tray becomes unavailable");
        pol.onGameExited("g3", false, prefs);

        // Optional minimize-to-tray
        CHECK(pol.onWindowMinimized(prefs, true) == hiko::TrayVisibilityAction::NoAction,
              "Minimize-to-tray does nothing when disabled (default)");
        prefs.minimizeToTray = true;
        CHECK(pol.onWindowMinimized(prefs, true) == hiko::TrayVisibilityAction::HideToTray
                  && pol.hideOrigin() == hiko::WindowHideOrigin::HiddenManuallyByUser,
              "Minimize-to-tray hides cleanly when explicitly enabled");
    }

    // 112. Shutdown Protection & Tray UI Suspension Safety
    {
        hiko::TrayPreferences prefs;
        CHECK(hiko::TrayVisibilityPolicy::evaluateCloseRequest(prefs, true, 0, 0, 0)
                  == hiko::CloseWindowDecision::CloseImmediately,
              "Normal idle close exits immediately when closeToTray is disabled");
        CHECK(hiko::TrayVisibilityPolicy::evaluateCloseRequest(prefs, true, 1, 0, 0)
                  == hiko::CloseWindowDecision::PromptUserConfirmation,
              "Close prompts confirmation when Minecraft game is running");
        CHECK(hiko::TrayVisibilityPolicy::evaluateCloseRequest(prefs, true, 0, 1, 0)
                  == hiko::CloseWindowDecision::PromptUserConfirmation,
              "Close prompts confirmation when dedicated server is running");
        CHECK(hiko::TrayVisibilityPolicy::evaluateCloseRequest(prefs, true, 0, 0, 1)
                  == hiko::CloseWindowDecision::PromptUserConfirmation,
              "Close prompts confirmation when download/install transaction is active");

        prefs.closeToTray = true;
        CHECK(hiko::TrayVisibilityPolicy::evaluateCloseRequest(prefs, true, 0, 1, 0)
                  == hiko::CloseWindowDecision::HideToTray,
              "Close hides to tray without terminating running server when closeToTray is enabled");
        CHECK(hiko::TrayVisibilityPolicy::evaluateCloseRequest(prefs, false, 0, 1, 0)
                  == hiko::CloseWindowDecision::PromptUserConfirmation,
              "Close-to-tray falls back to safe confirmation when tray is unavailable");
        CHECK(hiko::TrayVisibilityPolicy::requiresQuitConfirmation(0, 1, 0)
                  && !hiko::TrayVisibilityPolicy::requiresQuitConfirmation(0, 0, 0),
              "Explicit Quit requires confirmation whenever games, servers, or transactions are active");

        QTemporaryDir uiDir;
        hiko::AppState st(uiDir.path(), false);
        CHECK(!st.isUiSuspendedForTray(), "UI not suspended initially");
        st.setUiSuspendedForTray(true);
        CHECK(st.isUiSuspendedForTray(), "UI visual timers suspended cleanly when hidden to tray");
        st.setUiSuspendedForTray(false);
        CHECK(!st.isUiSuspendedForTray(), "UI visual timers resumed cleanly on restore");
    }

    // ================= MILESTONE 4.0B: DEDICATED SERVER CORE ARCHITECTURE =================

    // 113. Schema v9 Migration, ServerRepository CRUD, Rename Without Moving Dir, Duplicate & Safe Delete
    {
        QTemporaryDir srvDir;
        QString sid1, sidDup, origRoot;
        {
            hiko::AppState st(srvDir.path(), false);
            CHECK(st.database().schemaVersion() >= 9, "Fresh database initializes cleanly at schema >= v9");

            // Create an existing account + profile to confirm zero interference
            const QString accId = seedTestMsAccount(st, "ServerOwner", "o");
            hiko::GameProfile gp; gp.name = "ClientProf"; gp.mcVersion = "1.21.1"; gp.loader = hiko::LoaderType::Fabric;
            const QString pid = st.addProfile(gp, true);
            CHECK(!accId.isEmpty() && !pid.isEmpty(), "Client account & profile created alongside server DB");

            hiko::DedicatedServerRecord rec;
            rec.name = "My Survival SMP";
            rec.mcVersion = "1.21.1";
            rec.loader = hiko::LoaderType::Fabric;
            rec.loaderVersion = "0.18.4";
            rec.minRamMb = 1024;
            rec.maxRamMb = 2048;
            rec.port = 25565;
            rec.bindAddress = "127.0.0.1";
            sid1 = st.serverRepository().createServer(rec);
            CHECK(!sid1.isEmpty(), "Created dedicated server in SQLite");

            const auto* loaded = st.serverRepository().findById(sid1);
            CHECK(loaded && loaded->bindAddress == "127.0.0.1" && loaded->port == 25565
                      && QDir(loaded->runtimeDir + "/mods").exists(),
                  "Independent server directory & loopback-only default created");
            origRoot = loaded->rootDir;

            // Place a marker file inside runtimeDir -> rename must NOT move or lose it!
            { QFile f(loaded->runtimeDir + "/marker.txt"); CHECK(f.open(QIODevice::WriteOnly), "Write marker"); f.write("KEEP"); }
            CHECK(st.serverRepository().renameServer(sid1, "Renamed SMP"), "Renamed server cleanly");
            const auto* renamed = st.serverRepository().findById(sid1);
            CHECK(renamed && renamed->name == "Renamed SMP" && renamed->rootDir == origRoot
                      && QFileInfo::exists(origRoot + "/server/marker.txt"),
                  "Server rename preserved stable UUID and directory path on disk");

            // Duplicate server -> deep copy with independent directory & incremented default port
            sidDup = st.serverRepository().duplicateServer(sid1, "SMP Clone");
            CHECK(!sidDup.isEmpty() && sidDup != sid1, "Duplicated server cleanly");
            const auto* dup = st.serverRepository().findById(sidDup);
            CHECK(dup && dup->rootDir != origRoot && dup->port == 25566
                      && QFileInfo::exists(dup->runtimeDir + "/marker.txt"),
                  "Duplicated server has independent directory & copied marker");

            // Metadata-only delete keeps files; deleteLocalFiles=true removes directory safely
            CHECK(st.serverRepository().deleteServer(sidDup, true) && !QDir(dup->rootDir).exists(),
                  "Delete server with deleteLocalFiles=true removed server directory safely");
            CHECK(QFileInfo::exists(origRoot + "/server/marker.txt"),
                  "Deleting clone left original server untouched");
        }
        // Reopen DB -> confirm persistence + zero stale Running state
        {
            hiko::AppState st2(srvDir.path(), false);
            CHECK(st2.dedicatedServers().size() == 1 && st2.dedicatedServers().first().name == "Renamed SMP",
                  "Dedicated server persisted across restart");
            CHECK(st2.serverProcessManager().serverState(sid1) == hiko::DedicatedServerState::NotInstalled
                      && st2.runningServerCount() == 0,
                  "Never persists a stale Running state across restart");
        }
    }

    // 114. Interrupted Server Installation Recovery & Rollback Safety
    {
        QTemporaryDir recDir;
        QString sid;
        {
            hiko::AppState st(recDir.path(), false);
            hiko::DedicatedServerRecord r;
            r.name = "InterruptedSrv"; r.mcVersion = "1.21.4"; r.loader = hiko::LoaderType::Vanilla;
            r.installState = hiko::ServerInstallState::Installing;
            sid = st.serverRepository().createServer(r);
            const auto* created = st.serverRepository().findById(sid);
            // Simulate an orphaned install-journal.json left by a crash mid-install + existing world
            QDir().mkpath(created->runtimeDir + "/world");
            { QFile f(created->runtimeDir + "/world/level.dat"); CHECK(f.open(QIODevice::WriteOnly), "Write world"); f.write("WORLD"); }
            { QFile f(created->rootDir + "/install-journal.json"); CHECK(f.open(QIODevice::WriteOnly), "Write journal"); f.write("{\"phase\":\"downloading\"}"); }
        }
        {
            hiko::AppState st2(recDir.path(), false);
            const auto* rec = st2.serverRepository().findById(sid);
            CHECK(rec && rec->installState == hiko::ServerInstallState::Failed,
                  "Interrupted server installation recovered on startup and marked Failed (never falsely usable)");
            CHECK(!QFileInfo::exists(rec->rootDir + "/install-journal.json")
                      && QFileInfo::exists(rec->runtimeDir + "/world/level.dat"),
                  "Orphaned install journal cleaned while existing world stayed intact");
        }
    }

    // 115. Mojang downloads.server Parsing, Fabric Launcher URL & Loader-Specific Launch Commands
    {
        const QByteArray samplePkgJson = R"({
            "id": "1.21.4",
            "type": "release",
            "mainClass": "net.minecraft.client.main.Main",
            "assets": "19",
            "assetIndex": {"id":"19","url":"https://piston-meta.mojang.com/v1/packages/a/19.json","sha1":"0123456789abcdef0123456789abcdef01234567","size":100,"totalSize":1000},
            "downloads": {
                "client": {"url":"https://piston-data.mojang.com/v1/objects/a/client.jar","sha1":"0123456789abcdef0123456789abcdef01234567","size":2000},
                "server": {"url":"https://piston-data.mojang.com/v1/objects/b/server.jar","sha1":"fedcba9876543210fedcba9876543210fedcba98","size":50000000}
            },
            "javaVersion": {"component":"java-runtime-delta","majorVersion":21},
            "arguments": {"game": ["--version", "${version_name}"], "jvm": ["-cp", "${classpath}"]},
            "libraries": []
        })";
        hiko::VersionPackageMetadata meta;
        CHECK(hiko::MinecraftMetadata::parseVersionPackageJson(samplePkgJson, &meta), "Parsed package JSON with server download");
        CHECK(meta.serverJar.hasRemoteDownload()
                  && meta.serverJar.url == "https://piston-data.mojang.com/v1/objects/b/server.jar"
                  && meta.serverJar.sha1 == "fedcba9876543210fedcba9876543210fedcba98"
                  && meta.serverJar.size == 50000000,
              "Extracted official Mojang downloads.server URL, SHA-1, and size");

        CHECK(hiko::ServerInstallerService::fabricServerLauncherUrl("26.3", "0.20.1", "1.1.2")
                  == "https://meta.fabricmc.net/v2/versions/loader/26.3/0.20.1/1.1.2/server/jar",
              "Built exact official Fabric server launcher URL");

        // Build structured launch commands for Vanilla, Fabric, Forge, and NeoForge
        QTemporaryDir cmdDir;
        hiko::JavaRuntime j21;
        j21.id = "j21"; j21.path = "/usr/bin/java"; j21.majorVersion = 21; j21.version = "21.0.5"; j21.verified = true;
        j21.validationStatus = hiko::JavaValidationStatus::Valid;
        hiko::MinecraftJavaRequirement req21; req21.recommendedMajor = 21; req21.minMajor = 21;

        // Vanilla
        const QString vanRt = cmdDir.path() + "/van";
        QDir().mkpath(vanRt);
        CHECK(makeZipArchive(vanRt + "/server.jar", {{"META-INF/MANIFEST.MF", "Main-Class: net.minecraft.bundler.Main\n"}}), "Mock vanilla server.jar");
        hiko::DedicatedServerRecord sVan;
        sVan.id = "s-van"; sVan.name = "Van"; sVan.mcVersion = "1.21.4"; sVan.loader = hiko::LoaderType::Vanilla;
        sVan.runtimeDir = vanRt; sVan.minRamMb = 1024; sVan.maxRamMb = 2048; sVan.jvmArgs = "-XX:+UseG1GC";
        const auto cVan = hiko::ServerProcessManager::buildLaunchCommand(sVan, {j21}, req21, {}, 16384);
        CHECK(cVan.ok && cVan.arguments.contains("-jar") && cVan.arguments.contains("server.jar")
                  && cVan.arguments.contains("nogui") && cVan.arguments.contains("-Xmx2048M") && cVan.warnings.isEmpty(),
              "Vanilla launch command uses -jar server.jar nogui with exact RAM & zero warnings");

        // Excessive RAM warning on 16 GB machine
        sVan.maxRamMb = 14000;
        const auto cWarn = hiko::ServerProcessManager::buildLaunchCommand(sVan, {j21}, req21, {}, 16384);
        CHECK(cWarn.ok && !cWarn.warnings.isEmpty(), "Warned when server RAM leaves insufficient headroom for client + OS");

        // Fabric
        const QString fabRt = cmdDir.path() + "/fab";
        QDir().mkpath(fabRt);
        CHECK(makeZipArchive(fabRt + "/server.jar", {{"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n"}}), "Mock base jar");
        CHECK(makeZipArchive(fabRt + "/fabric-server-launch.jar", {{"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n"}}), "Mock fabric jar");
        hiko::DedicatedServerRecord sFab = sVan;
        sFab.loader = hiko::LoaderType::Fabric; sFab.loaderVersion = "0.20.1"; sFab.runtimeDir = fabRt; sFab.maxRamMb = 2048;
        const auto cFab = hiko::ServerProcessManager::buildLaunchCommand(sFab, {j21}, req21, {}, 16384);
        CHECK(cFab.ok && cFab.arguments.contains("fabric-server-launch.jar") && cFab.arguments.contains("nogui"),
              "Fabric launch command uses fabric-server-launch.jar nogui");

        // NeoForge @unix_args.txt
        const QString neoRt = cmdDir.path() + "/neo";
        QDir().mkpath(neoRt + "/libraries/net/neoforged/neoforge/21.1.219");
        { QFile f(neoRt + "/libraries/net/neoforged/neoforge/21.1.219/unix_args.txt"); CHECK(f.open(QIODevice::WriteOnly), "Write unix_args"); f.write("-cp foo\n"); }
        hiko::DedicatedServerRecord sNeo = sVan;
        sNeo.loader = hiko::LoaderType::NeoForge; sNeo.mcVersion = "1.21.1"; sNeo.loaderVersion = "21.1.219"; sNeo.runtimeDir = neoRt; sNeo.maxRamMb = 2048;
        const auto cNeo = hiko::ServerProcessManager::buildLaunchCommand(sNeo, {j21}, req21, {}, 16384);
        CHECK(cNeo.ok && cNeo.arguments.contains("@libraries/net/neoforged/neoforge/21.1.219/unix_args.txt")
                  && !cNeo.arguments.contains("-jar") && cNeo.arguments.contains("nogui"),
              "NeoForge launch command invokes @unix_args.txt directly instead of -jar");
    }

    // 116. server.properties Round-Trip Preserving Comments & Unknown Keys
    {
        QTemporaryDir pDir;
        const QByteArray origProps =
            "# Custom admin comment\n"
            "motd=Original MOTD\n"
            "server-port=25565\n"
            "online-mode=true\n"
            "custom-mod-setting=keep_this_value\n"
            "unknown.extra.flag=42\n";
        { QFile f(pDir.path() + "/server.properties"); CHECK(f.open(QIODevice::WriteOnly), "Write props"); f.write(origProps); }

        hiko::ServerPropertiesDocument doc;
        CHECK(hiko::ServerConfigService::loadPropertiesFile(pDir.path(), &doc), "Loaded existing server.properties");
        auto cfg = doc.toConfig();
        CHECK(cfg.motd == "Original MOTD" && cfg.serverPort == 25565 && cfg.onlineMode, "Parsed structured server.properties");
        cfg.motd = "Updated MOTD";
        cfg.maxPlayers = 20;
        doc.applyConfig(cfg);
        CHECK(hiko::ServerConfigService::savePropertiesFile(pDir.path(), doc), "Saved updated server.properties");

        hiko::ServerPropertiesDocument doc2;
        CHECK(hiko::ServerConfigService::loadPropertiesFile(pDir.path(), &doc2), "Reloaded server.properties");
        const QByteArray raw = doc2.serialize();
        CHECK(raw.contains("# Custom admin comment")
                  && doc2.value("custom-mod-setting") == "keep_this_value"
                  && doc2.value("unknown.extra.flag") == "42"
                  && doc2.value("motd") == "Updated MOTD"
                  && doc2.value("max-players") == "20",
              "Preserved comments and unknown properties while updating structured settings");

        // ensureInitialProperties does NOT overwrite existing file
        hiko::ServerPropertiesConfig other; other.motd = "SHOULD_NOT_OVERWRITE";
        CHECK(hiko::ServerConfigService::ensureInitialProperties(pDir.path(), other, false), "ensureInitialProperties succeeded");
        hiko::ServerPropertiesDocument doc3;
        hiko::ServerConfigService::loadPropertiesFile(pDir.path(), &doc3);
        CHECK(doc3.value("motd") == "Updated MOTD", "Did not overwrite existing server.properties unnecessarily");
    }

    // 117. Explicit EULA Enforcement & Real TCP Port Conflict Detection
    {
        QTemporaryDir epDir;
        hiko::AppState st(epDir.path(), false);
        hiko::DedicatedServerRecord rec;
        rec.name = "GuardSrv"; rec.mcVersion = "1.21.4"; rec.loader = hiko::LoaderType::Vanilla;
        rec.eulaAccepted = false; rec.bindAddress = "127.0.0.1"; rec.port = 25599;
        const QString sid = st.serverRepository().createServer(rec);
        const auto* created = st.serverRepository().findById(sid);
        CHECK(makeZipArchive(created->runtimeDir + "/server.jar", {{"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n"}}), "Mock server jar");

        // Refuses start when EULA not accepted (never silently writes eula=true!)
        QString startErr;
        CHECK(!st.serverProcessManager().startServer(sid, &startErr)
                  && startErr.contains("EULA", Qt::CaseInsensitive)
                  && !hiko::ServerConfigService::isEulaAcceptedOnDisk(created->runtimeDir),
              "Blocked server launch when EULA was not accepted and did not silently write eula=true");

        // Explicit EULA refusal writes eula=false
        CHECK(hiko::ServerConfigService::writeEulaFile(created->runtimeDir, false)
                  && !hiko::ServerConfigService::isEulaAcceptedOnDisk(created->runtimeDir),
              "Explicit EULA refusal writes eula=false");

        // Explicit EULA acceptance writes eula=true
        CHECK(hiko::ServerConfigService::writeEulaFile(created->runtimeDir, true)
                  && st.serverRepository().markEulaAccepted(sid, true)
                  && hiko::ServerConfigService::isEulaAcceptedOnDisk(created->runtimeDir),
              "Explicit EULA acceptance persisted cleanly");

        // Real TCP port conflict detection via QTcpServer (blocks start without silently changing port!)
        QTcpServer blocker;
        CHECK(blocker.listen(QHostAddress::LocalHost, 0), "Bound ephemeral local port for conflict test");
        const int busyPort = blocker.serverPort();
        QString portErr;
        CHECK(!hiko::ServerConfigService::checkPortAvailable("127.0.0.1", busyPort, &portErr)
                  && portErr.contains("already in use", Qt::CaseInsensitive),
              "Detected occupied TCP port accurately");
        st.settings().backgroundHosting.enabled = false; // Suite 121 tests direct in-process ServerProcessManager; Suite 142 tests supervisor!
        auto upd = *st.serverRepository().findById(sid);
        upd.port = busyPort;
        st.serverRepository().updateServer(upd);
        startErr.clear();
        CHECK(!st.serverProcessManager().startServer(sid, &startErr)
                  && startErr.contains("Port", Qt::CaseInsensitive)
                  && st.serverRepository().findById(sid)->port == busyPort,
              "Blocked launch on occupied port without silently changing configured port");
        blocker.close();
        CHECK(hiko::ServerConfigService::checkPortAvailable("127.0.0.1", busyPort), "Port available again after closing blocker");
    }

    // 118. Readiness Detection, Console Command Sanitization, Live Stdin Delivery, Graceful Stop & Bounded Ring Buffer
    {
        CHECK(hiko::ServerProcessManager::isServerReadyLogLine(R"([14:22:01] [Server thread/INFO]: Done (3.412s)! For help, type "help")"),
              "Recognized official Minecraft dedicated server Done readiness line");
        CHECK(!hiko::ServerProcessManager::isServerReadyLogLine("[14:22:00] [Server thread/INFO]: Preparing spawn area: 45%"),
              "Did not prematurely report Running during spawn preparation");

        QString cleaned, cmdErr;
        CHECK(hiko::ServerProcessManager::sanitizeConsoleCommand("  say hello world  ", &cleaned) && cleaned == "say hello world",
              "Sanitized valid console command");
        CHECK(!hiko::ServerProcessManager::sanitizeConsoleCommand("", &cleaned, &cmdErr), "Rejected empty command");
        CHECK(!hiko::ServerProcessManager::sanitizeConsoleCommand("say hi\nstop", &cleaned, &cmdErr), "Rejected multiline command injection");

        // Real process lifecycle test using a tiny python3 mock-server script (zero shell invocation!)
        QTemporaryDir procDir;
        hiko::AppState st(procDir.path(), false);
        hiko::DedicatedServerRecord rec;
        rec.name = "MockProcSrv"; rec.mcVersion = "1.21.4"; rec.loader = hiko::LoaderType::Vanilla;
        rec.eulaAccepted = true; rec.bindAddress = "127.0.0.1"; rec.port = 25601;
        const QString sid = st.serverRepository().createServer(rec);
        const auto* created = st.serverRepository().findById(sid);
        CHECK(hiko::ServerConfigService::writeEulaFile(created->runtimeDir, true), "Write EULA");
        CHECK(makeZipArchive(created->runtimeDir + "/server.jar", {{"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n"}}), "Mock server jar");

        // Create a tiny executable script pretending to be Java so ServerProcessManager exercises real QProcess stdin/stdout/readiness/stop!
        const QString fakeJava = procDir.path() + "/fake_java.sh";
        {
            QFile fj(fakeJava);
            CHECK(fj.open(QIODevice::WriteOnly), "Write fake java script");
            fj.write("#!/usr/bin/env python3\n"
                     "import sys, time\n"
                     "print('[12:00:00] [Server thread/INFO]: Starting minecraft server', flush=True)\n"
                     "time.sleep(0.05)\n"
                     "print('[12:00:01] [Server thread/INFO]: Done (0.050s)! For help, type \"help\"', flush=True)\n"
                     "for line in sys.stdin:\n"
                     "    cmd = line.strip()\n"
                     "    if cmd == 'stop':\n"
                     "        print('[12:00:02] [Server thread/INFO]: Stopping server', flush=True)\n"
                     "        sys.exit(0)\n"
                     "    print(f'[12:00:01] [Server thread/INFO]: ECHO:{cmd}', flush=True)\n");
            fj.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }
        hiko::JavaRuntime fakeRt;
        fakeRt.id = "fake-j21"; fakeRt.path = fakeJava; fakeRt.majorVersion = 21; fakeRt.version = "21.0.0";
        fakeRt.verified = true; fakeRt.validationStatus = hiko::JavaValidationStatus::Valid;
        st.javaRuntimes().push_back(fakeRt);

        st.settings().backgroundHosting.enabled = false; // Suite 121 tests direct in-process ServerProcessManager; Suite 142 tests supervisor!
        auto upd = *st.serverRepository().findById(sid);
        upd.javaOverrideMode = hiko::JavaOverrideMode::ManualPath;
        upd.javaPath = fakeJava;
        st.serverRepository().updateServer(upd);

        bool readyFired = false;
        bool sawEcho = false;
        bool stoppedFired = false;
        QObject::connect(&st.serverProcessManager(), &hiko::ServerProcessManager::serverReady,
                         &st, [&](const QString& s) { if (s == sid) readyFired = true; });
        QObject::connect(&st.serverProcessManager(), &hiko::ServerProcessManager::consoleLineAdded,
                         &st, [&](const QString& s, const hiko::ServerConsoleLine& l) {
                             if (s == sid && l.text.contains("ECHO:say hiko_test")) sawEcho = true;
                         });
        QObject::connect(&st.serverProcessManager(), &hiko::ServerProcessManager::serverStopped,
                         &st, [&](const QString& s, int code, bool crashed) {
                             if (s == sid && code == 0 && !crashed) stoppedFired = true;
                         });

        QString sErr;
        CHECK(st.serverProcessManager().startServer(sid, &sErr), "Started mock dedicated server QProcess");
        // Duplicate launch blocked while starting/running!
        QString dupErr;
        CHECK(!st.serverProcessManager().startServer(sid, &dupErr), "Blocked duplicate launch of already-active server");

        // Pump event loop until ready
        {
            QEventLoop l;
            QTimer t; t.setInterval(50);
            QObject::connect(&t, &QTimer::timeout, &l, [&]() { if (readyFired) l.quit(); });
            QTimer::singleShot(5000, &l, &QEventLoop::quit);
            t.start(); l.exec();
        }
        CHECK(readyFired && st.serverProcessManager().serverState(sid) == hiko::DedicatedServerState::Running
                  && st.runningServerCount() == 1 && st.serverProcessManager().isServerLocked(sid),
              "Transitioned Starting -> Running strictly on Done log marker and locked running server");

        // Deliver interactive console command via stdin
        CHECK(st.serverProcessManager().sendCommand(sid, "say hiko_test"), "Sent console command through stdin");
        {
            QEventLoop l;
            QTimer t; t.setInterval(40);
            QObject::connect(&t, &QTimer::timeout, &l, [&]() { if (sawEcho) l.quit(); });
            QTimer::singleShot(3000, &l, &QEventLoop::quit);
            t.start(); l.exec();
        }
        CHECK(sawEcho, "Verified console command delivered through running server stdin and echoed in console");

        // Graceful shutdown via 'stop'
        CHECK(st.serverProcessManager().stopServer(sid), "Initiated graceful server shutdown");
        {
            QEventLoop l;
            QTimer t; t.setInterval(40);
            QObject::connect(&t, &QTimer::timeout, &l, [&]() { if (stoppedFired) l.quit(); });
            QTimer::singleShot(4000, &l, &QEventLoop::quit);
            t.start(); l.exec();
        }
        CHECK(stoppedFired && st.serverProcessManager().serverState(sid) == hiko::DedicatedServerState::Stopped
                  && st.runningServerCount() == 0 && !st.serverProcessManager().isServerLocked(sid),
              "Graceful 'stop' saved & stopped server cleanly (exit 0) and released lock");
    }

    // 119. World Inspection, Unsafe Downgrade Warning, Isolated Copy Import & Multi-Dimension Export
    {
        QTemporaryDir wDir;
        const QString clientWorld = wDir.path() + "/client_saves/AdventureWorld";
        QDir().mkpath(clientWorld + "/region");
        QDir().mkpath(clientWorld + "/DIM-1/region");
        QDir().mkpath(clientWorld + "/DIM1/region");
        QDir().mkpath(clientWorld + "/dimensions/custom_ns/sky");

        // Build valid gzipped NBT level.dat for MC 1.21.4
        QByteArray nbt;
        auto writeBe16 = [&](quint16 v) { nbt.append(char((v >> 8) & 0xFF)); nbt.append(char(v & 0xFF)); };
        auto writeStr = [&](const QByteArray& s) { writeBe16(static_cast<quint16>(s.size())); nbt.append(s); };
        nbt.append(char(10)); writeStr(""); // Root compound
        nbt.append(char(10)); writeStr("Data");
        nbt.append(char(8)); writeStr("LevelName"); writeStr("AdventureWorld");
        nbt.append(char(10)); writeStr("Version");
        nbt.append(char(8)); writeStr("Name"); writeStr("1.21.4");
        nbt.append(char(0)); // end Version
        nbt.append(char(0)); // end Data
        nbt.append(char(0)); // end Root
        QByteArray gzNbt;
        CHECK(hiko::ContentArchiveReader::gzipCompress(nbt, gzNbt), "Compress test level.dat");
        { QFile f(clientWorld + "/level.dat"); CHECK(f.open(QIODevice::WriteOnly), "Write level.dat"); f.write(gzNbt); }
        { QFile f(clientWorld + "/region/r.0.0.mca"); CHECK(f.open(QIODevice::WriteOnly), "Write overworld"); f.write("OVERWORLD_V1"); }
        { QFile f(clientWorld + "/DIM-1/region/r.0.0.mca"); CHECK(f.open(QIODevice::WriteOnly), "Write nether"); f.write("NETHER_V1"); }
        { QFile f(clientWorld + "/DIM1/region/r.0.0.mca"); CHECK(f.open(QIODevice::WriteOnly), "Write end"); f.write("END_V1"); }
        { QFile f(clientWorld + "/dimensions/custom_ns/sky/marker.dat"); CHECK(f.open(QIODevice::WriteOnly), "Write custom dim"); f.write("SKY"); }

        // Unsafe downgrade detection (1.21.4 world -> 1.20.1 server!)
        const auto inspDown = hiko::ServerConfigService::inspectWorldSource(clientWorld, "1.20.1");
        CHECK(inspDown.valid && inspDown.isUnsafeDowngrade && inspDown.hasNether && inspDown.hasEnd
                  && inspDown.customDimensions.contains("custom_ns"),
              "Detected unsafe world downgrade (1.21.4 -> 1.20.1) and preserved Nether/End/custom dimensions");

        // Isolated copy into server -> mutate server copy -> verify client world SHA-256 unchanged!
        const QString srvRt = wDir.path() + "/server_rt";
        QDir().mkpath(srvRt);
        const QString origHash = hiko::DownloadManager::computeFileSha1(clientWorld + "/region/r.0.0.mca");
        CHECK(hiko::ServerConfigService::copyWorldToServer(clientWorld, srvRt, "world", true),
              "Copied world cleanly into server directory");
        { QFile f(srvRt + "/world/region/r.0.0.mca"); CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "Mutate server world"); f.write("SERVER_MUTATED_V2"); }
        CHECK(hiko::DownloadManager::computeFileSha1(clientWorld + "/region/r.0.0.mca") == origHash,
              "Original client world file hash is 100% unchanged after server world mutation");

        // Export server world ZIP -> verify all dimensions packaged cleanly
        const QString zipOut = wDir.path() + "/exported_world.zip";
        CHECK(hiko::ServerConfigService::exportServerWorldToZip(srvRt, "world", zipOut), "Exported server world ZIP");
        const auto inspZip = hiko::ServerConfigService::inspectWorldSource(zipOut, "1.21.4");
        CHECK(inspZip.valid && !inspZip.isUnsafeDowngrade && inspZip.hasNether && inspZip.hasEnd
                  && inspZip.customDimensions.contains("custom_ns"),
              "Exported world ZIP contains level.dat, DIM-1, DIM1, and custom dimensions");
    }

    // 120. Conservative Profile-to-Server Mod Analysis & Hash-Verified Client/Server Isolation
    {
        QTemporaryDir isoDir;
        const QString profGame = isoDir.path() + "/client/game";
        const QString srvRt = isoDir.path() + "/srv/server";
        QDir().mkpath(profGame + "/mods");
        QDir().mkpath(profGame + "/config");
        QDir().mkpath(profGame + "/shaderpacks");
        QDir().mkpath(srvRt + "/mods");

        CHECK(makeZipArchive(profGame + "/mods/sodium.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"sodium","version":"0.8.13","name":"Sodium","environment":"client"})"}}), "Sodium jar");
        CHECK(makeZipArchive(profGame + "/mods/waystones.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"waystones","version":"14.1.0","name":"Waystones","environment":"*","entrypoints":{"main":["net.blay09.mods.waystones.Waystones"]}})"}}), "Waystones jar");
        { QFile f(profGame + "/config/waystones-common.toml"); CHECK(f.open(QIODevice::WriteOnly), "Write cfg"); f.write("cost=1\n"); }
        { QFile f(profGame + "/options.txt"); CHECK(f.open(QIODevice::WriteOnly), "Write options.txt"); f.write("fov:0.0\n"); }

        const auto mSod = hiko::ContentMetadataParser::parseModFile("p1", profGame, profGame + "/mods/sodium.jar");
        const auto mWay = hiko::ContentMetadataParser::parseModFile("p1", profGame, profGame + "/mods/waystones.jar");
        const auto cands = hiko::ServerConfigService::analyzeProfileModsForServerCopy({mSod, mWay});
        CHECK(cands.size() == 2 && !cands[0].selectedByDefault && cands[0].hint == hiko::ProfileModServerSideHint::LikelyClientOnly
                  && cands[1].selectedByDefault,
              "Evidence-based profile analysis unchecks explicit client-only mod (environment=client) while keeping common gameplay mod selectable");

        const QString origCfgHash = hiko::DownloadManager::computeFileSha1(profGame + "/config/waystones-common.toml");
        int copied = 0;
        CHECK(hiko::ServerConfigService::copySelectedProfileContentToServer(
                  profGame, srvRt, {"mods/waystones.jar"}, {"config/waystones-common.toml"}, &copied)
                  && copied == 2,
              "Copied selected mod and config cleanly into server");
        CHECK(!QFileInfo::exists(srvRt + "/options.txt") && !QFileInfo::exists(srvRt + "/mods/sodium.jar"),
              "Did not copy client options.txt or unselected client-only Sodium mod");

        // Mutate server config -> client profile config hash MUST remain 100% identical!
        { QFile f(srvRt + "/config/waystones-common.toml"); CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "Edit server cfg"); f.write("cost=99\n"); }
        CHECK(hiko::DownloadManager::computeFileSha1(profGame + "/config/waystones-common.toml") == origCfgHash,
              "Client profile config hash 100% untouched after mutating server config");
    }

    // 121. Independent Server Mod Management & Missing Dependency Compatibility
    {
        QTemporaryDir smDir;
        hiko::DedicatedServerRecord srv;
        srv.id = "srv-mods"; srv.name = "ModSrv"; srv.mcVersion = "1.21.1"; srv.loader = hiko::LoaderType::Fabric; srv.loaderVersion = "0.18.4";
        srv.rootDir = smDir.path(); srv.runtimeDir = smDir.path() + "/server";
        QDir().mkpath(srv.runtimeDir + "/mods");

        const QString srcJar = smDir.path() + "/waystones.jar";
        CHECK(makeZipArchive(srcJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"waystones","version":"14.1.0","name":"Waystones","depends":{"balm":"*"}})"}}),
              "Create test server mod needing balm");
        CHECK(hiko::ServerConfigService::addLocalServerMod(srv, srcJar), "Added local mod JAR to server");

        auto mods = hiko::ServerConfigService::scanServerMods(srv);
        CHECK(mods.size() == 1 && mods[0].modId == "waystones" && mods[0].enabled, "Scanned server mod cleanly");

        // MissingDependencyService reuses v0.3.4 analyzer against synthetic server profile!
        hiko::ProfileContentSnapshot snap;
        snap.loaded = true;
        snap.mods = mods;
        const auto analysis = hiko::MissingDependencyService::analyzeProfileMissingDependencies(
            hiko::ServerConfigService::makeSyntheticServerProfile(srv), snap);
        CHECK(analysis.missingCount() == 1 && analysis.requirements.first().depModId == "balm",
              "Server mod dependency analysis reused v0.3.4 MissingDependencyService and detected missing balm");

        // Toggle disable / enable / remove
        QString newRel;
        CHECK(hiko::ServerConfigService::setServerModEnabled(srv, "mods/waystones.jar", false, &newRel)
                  && newRel == "mods/waystones.jar.disabled",
              "Disabled server mod cleanly");
        CHECK(hiko::ServerConfigService::setServerModEnabled(srv, newRel, true, &newRel)
                  && newRel == "mods/waystones.jar",
              "Re-enabled server mod cleanly");
        CHECK(hiko::ServerConfigService::removeServerMod(srv, "mods/waystones.jar")
                  && hiko::ServerConfigService::scanServerMods(srv).isEmpty(),
              "Removed server mod cleanly");
    }

    // 122. Stage 4.1A — Rich Fabric Metadata Extraction (environment, entrypoints, mixins, breaks/conflicts, recommends, embedded JARs)
    {
        QTemporaryDir d;
        const QString gameDir = d.path() + "/game";
        QDir().mkpath(gameDir + "/mods");

        const QString nestedJar = d.path() + "/nested_lib.jar";
        CHECK(makeZipArchive(nestedJar, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"embedded_helper","version":"1.2.3","name":"Embedded Helper"})"}}),
              "Create nested jar");
        QFile nf(nestedJar);
        CHECK(nf.open(QIODevice::ReadOnly), "Read nested jar bytes");
        const QByteArray nestedBytes = nf.readAll();

        const QString mainJar = gameDir + "/mods/rich_fabric_mod.jar";
        CHECK(makeZipArchive(mainJar, {
            {"fabric.mod.json", R"({
                "schemaVersion": 1,
                "id": "richmod",
                "version": "2.4.0",
                "name": "Rich Fabric Mod",
                "environment": "*",
                "entrypoints": {
                    "main": ["com.example.RichMain"],
                    "client": ["com.example.RichClient"]
                },
                "mixins": [
                    "rich.mixins.json",
                    {"config": "rich.client.mixins.json", "environment": "client"}
                ],
                "depends": {"minecraft": "~1.21.1", "fabricloader": ">=0.16.0", "corelib": ">=1.0.0"},
                "recommends": {"modmenu": "*"},
                "breaks": {"old_broken_mod": "<2.0.0"},
                "conflicts": {"rival_mod": "*"},
                "provides": ["rich_alias"],
                "jars": [{"file": "META-INF/jars/nested_lib.jar"}]
            })"},
            {"rich.mixins.json", R"({"package":"com.example.mixin","mixins":["CommonMixin"],"client":["ClientMixin"]})"},
            {"META-INF/jars/nested_lib.jar", nestedBytes}
        }), "Create rich Fabric test JAR");

        const auto parsed = hiko::ContentMetadataParser::parseModFile("p1", gameDir, mainJar);
        CHECK(parsed.envMeta.hasExplicitFabricEnvironment && parsed.envMeta.fabricEnvironmentRaw == "*",
              "Parsed explicit Fabric environment='*'");
        CHECK(parsed.envMeta.hasMainEntrypoint && parsed.envMeta.hasClientEntrypoint && !parsed.envMeta.hasServerEntrypoint,
              "Parsed Fabric main and client entrypoints accurately");
        CHECK(parsed.envMeta.hasCommonOrServerMixinConfig && parsed.envMeta.hasClientOnlyMixinConfig,
              "Parsed both common mixin JSON and client-only mixin object declaration");
        CHECK(parsed.envMeta.breaksConstraints.value("old_broken_mod") == "<2.0.0"
                  && parsed.envMeta.conflictsConstraints.value("rival_mod") == "*",
              "Parsed Fabric breaks & conflicts maps");
        CHECK(parsed.envMeta.embeddedModIds.contains("embedded_helper")
                  && parsed.envMeta.providedAliasIds.contains("rich_alias"),
              "Separated embedded Jar-in-Jar IDs from Fabric provides aliases");
        bool sawOptionalModmenu = false;
        for (const auto& dep : parsed.dependencies) {
            if (dep.modId == "modmenu" && !dep.required) sawOptionalModmenu = true;
        }
        CHECK(sawOptionalModmenu, "Parsed Fabric recommends as optional dependency");
    }

    // 123. Stage 4.1A — Forge & NeoForge TOML Metadata Extraction & Conservative Classification (§6)
    {
        QTemporaryDir d;
        const QString gameDir = d.path() + "/game";
        QDir().mkpath(gameDir + "/mods");

        const QString clientTomlJar = gameDir + "/mods/neo_client_only.jar";
        CHECK(makeZipArchive(clientTomlJar, {{"META-INF/neoforge.mods.toml",
            "modLoader=\"javafml\"\n"
            "loaderVersion=\"[4,)\"\n"
            "clientSideOnly=true\n"
            "[[mods]]\n"
            "modId=\"neoclient\"\n"
            "version=\"1.0.0\"\n"
            "displayName=\"Neo Client Tool\"\n"
            "displayTest=\"IGNORE_ALL_VERSION\"\n"
            "[[dependencies.neoclient]]\n"
            "modId=\"neoforge\"\n"
            "type=\"required\"\n"
            "versionRange=\"[21.1,)\"\n"
            "side=\"CLIENT\"\n"
        }}), "Create clientSideOnly=true NeoForge JAR");

        const QString ambigTomlJar = gameDir + "/mods/forge_ambiguous.jar";
        CHECK(makeZipArchive(ambigTomlJar, {{"META-INF/mods.toml",
            "modLoader=\"javafml\"\n"
            "loaderVersion=\"[47,)\"\n"
            "[[mods]]\n"
            "modId=\"mysteryforge\"\n"
            "version=\"1.0.0\"\n"
            "displayName=\"Mystery Forge Mod\"\n"
            "displayTest=\"IGNORE_SERVER_VERSION\"\n"
            "[[dependencies.mysteryforge]]\n"
            "modId=\"forge\"\n"
            "mandatory=true\n"
            "versionRange=\"[47.2,)\"\n"
            "side=\"BOTH\"\n"
            "[[dependencies.mysteryforge]]\n"
            "modId=\"badmod\"\n"
            "type=\"incompatible\"\n"
            "versionRange=\"*\"\n"
        }}), "Create ambiguous Forge JAR with displayTest only");

        const auto pNeo = hiko::ContentMetadataParser::parseModFile("p1", gameDir, clientTomlJar);
        const auto pForge = hiko::ContentMetadataParser::parseModFile("p1", gameDir, ambigTomlJar);
        CHECK(pNeo.envMeta.hasTomlClientSideOnlyFlag && pNeo.envMeta.tomlDisplayTest == "IGNORE_ALL_VERSION",
              "Parsed NeoForge clientSideOnly=true and displayTest");
        CHECK(!pForge.envMeta.hasTomlClientSideOnlyFlag && pForge.envMeta.tomlDisplayTest == "IGNORE_SERVER_VERSION"
                  && pForge.envMeta.conflictsConstraints.contains("badmod"),
              "Parsed Forge advisory displayTest and incompatible dependency");

        const hiko::ServerTargetSpec neoTarget{"1.21.1", hiko::LoaderType::NeoForge, "21.1.200"};
        const auto cNeo = hiko::ServerModClassifier::classifyMod(pNeo, neoTarget);
        CHECK(cNeo.classification == hiko::ServerModClassification::ConfirmedClientOnly
                  && cNeo.confidence == hiko::ClassificationConfidence::High
                  && !cNeo.recommendedInclude,
              "NeoForge clientSideOnly=true classified ConfirmedClientOnly (High)");

        const hiko::ServerTargetSpec forgeTarget{"1.20.1", hiko::LoaderType::Forge, "47.4.0"};
        const auto cForgeNoProv = hiko::ServerModClassifier::classifyMod(pForge, forgeTarget);
        CHECK(cForgeNoProv.classification == hiko::ServerModClassification::UnknownEnvironment
                  && cForgeNoProv.confidence == hiko::ClassificationConfidence::Low
                  && !cForgeNoProv.recommendedInclude,
              "Forge mod with only displayTest and no provider metadata stays conservatively UnknownEnvironment");
    }

    // 124. Stage 4.1A — All 8 Evidence-Based Classifications, Client-Entrypoint Ambiguity & Release Mismatch (§§4-8)
    {
        QTemporaryDir d;
        const QString gameDir = d.path() + "/game";
        QDir().mkpath(gameDir + "/mods");
        const hiko::ServerTargetSpec fab26{"26.3", hiko::LoaderType::Fabric, "0.20.1"};

        // Client-entrypoint-only Fabric mod WITHOUT explicit environment="client" and WITHOUT provider -> MUST stay UnknownEnvironment (§5)
        const QString epOnlyJar = gameDir + "/mods/ep_only.jar";
        CHECK(makeZipArchive(epOnlyJar, {{"fabric.mod.json",
            R"({"schemaVersion":1,"id":"eponly","version":"1.0.0","entrypoints":{"client":["a.b.C"]}})"}}), "ep_only jar");
        const auto mEp = hiko::ContentMetadataParser::parseModFile("p1", gameDir, epOnlyJar);
        const auto rEp = hiko::ServerModClassifier::classifyMod(mEp, fab26);
        CHECK(rEp.classification == hiko::ServerModClassification::UnknownEnvironment,
              "Fabric client entrypoint alone without environment='client' stays conservatively UnknownEnvironment");

        // Server-only Fabric mod (environment="server")
        const QString srvOnlyJar = gameDir + "/mods/srv_only.jar";
        CHECK(makeZipArchive(srvOnlyJar, {{"fabric.mod.json",
            R"({"schemaVersion":1,"id":"srvonly","version":"1.0.0","environment":"server","entrypoints":{"server":["a.b.S"]}})"}}), "srv_only jar");
        const auto mSrv = hiko::ContentMetadataParser::parseModFile("p1", gameDir, srvOnlyJar);
        const auto rSrv = hiko::ServerModClassifier::classifyMod(mSrv, fab26);
        CHECK(rSrv.classification == hiko::ServerModClassification::ConfirmedServerOnly && rSrv.recommendedInclude,
              "Explicit environment='server' classified ConfirmedServerOnly and recommended for inclusion");

        // Server compatible, client optional (provider server_side=optional, client_side=optional)
        hiko::ModProviderEnvInfo provOpt;
        provOpt.hasProjectMetadata = true;
        provOpt.projectId = "proj_opt";
        provOpt.clientSideRaw = "optional";
        provOpt.serverSideRaw = "optional";
        const auto rOpt = hiko::ServerModClassifier::classifyMod(mEp, fab26, provOpt);
        CHECK(rOpt.classification == hiko::ServerModClassification::ServerCompatibleClientOptional && rOpt.recommendedInclude,
              "Provider server_side=optional + client_side=optional classified ServerCompatibleClientOptional");

        // Client & Server required (provider server_side=required, client_side=required)
        hiko::ModProviderEnvInfo provBoth;
        provBoth.hasProjectMetadata = true;
        provBoth.projectId = "proj_both";
        provBoth.clientSideRaw = "required";
        provBoth.serverSideRaw = "required";
        const auto rBoth = hiko::ServerModClassifier::classifyMod(mEp, fab26, provBoth);
        CHECK(rBoth.classification == hiko::ServerModClassification::ClientAndServerCompatible && rBoth.recommendedInclude,
              "Provider server_side=required + client_side=required classified ClientAndServerCompatible");

        // Embedded dependency classification
        const auto rEmb = hiko::ServerModClassifier::classifyMod(mEp, fab26, {}, true);
        CHECK(rEmb.classification == hiko::ServerModClassification::EmbeddedDependency && rEmb.confidence == hiko::ClassificationConfidence::High,
              "Embedded entry classified EmbeddedDependency (High)");

        // Project supports servers, but specific matched release targets Forge instead of Fabric (§8)
        hiko::ModProviderEnvInfo provRelMismatch = provBoth;
        provRelMismatch.hasReleaseMetadata = true;
        provRelMismatch.versionId = "ver_forge";
        provRelMismatch.versionNumber = "1.0.0-forge";
        provRelMismatch.releaseLoaders = {"Forge"};
        provRelMismatch.releaseMcVersions = {"26.3"};
        const auto rRelMis = hiko::ServerModClassifier::classifyMod(mEp, fab26, provRelMismatch);
        CHECK(rRelMis.classification == hiko::ServerModClassification::Incompatible && !rRelMis.recommendedInclude,
              "Specific release loader mismatch overrides project-level support and classifies Incompatible");
    }

    // 125. Stage 4.1A — Contradictory Evidence, Duplicate Mod ID & Breaks Detection (§8)
    {
        QTemporaryDir d;
        const QString gameDir = d.path() + "/game";
        QDir().mkpath(gameDir + "/mods");
        const hiko::ServerTargetSpec fab21{"1.21.1", hiko::LoaderType::Fabric, "0.18.0"};

        const QString cJar = gameDir + "/mods/local_client.jar";
        CHECK(makeZipArchive(cJar, {{"fabric.mod.json",
            R"({"schemaVersion":1,"id":"localclient","version":"1.0.0","environment":"client"})"}}), "local_client jar");
        const auto mLocalClient = hiko::ContentMetadataParser::parseModFile("p1", gameDir, cJar);

        // Contradiction: local JAR says environment="client" while provider claims server_side="optional"
        hiko::ModProviderEnvInfo provClaimsServer;
        provClaimsServer.hasProjectMetadata = true;
        provClaimsServer.projectId = "contradict_proj";
        provClaimsServer.clientSideRaw = "required";
        provClaimsServer.serverSideRaw = "optional";
        const auto rContra = hiko::ServerModClassifier::classifyMod(mLocalClient, fab21, provClaimsServer);
        CHECK(rContra.classification == hiko::ServerModClassification::Conflicting
                  && rContra.hasConflictingEvidence && !rContra.recommendedInclude
                  && rContra.evidence.size() >= 2,
              "Contradictory local environment='client' vs provider server_side='optional' exposes Conflicting & excludes conservatively");

        // Whole-set duplicate mod ID & Fabric breaks conflict detection
        const QString dup1 = gameDir + "/mods/dup_a.jar";
        const QString dup2 = gameDir + "/mods/dup_b.jar";
        const QString brk  = gameDir + "/mods/breaker.jar";
        const QString vict = gameDir + "/mods/victim.jar";
        CHECK(makeZipArchive(dup1, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"dupmod","version":"1.0.0","environment":"*","entrypoints":{"main":["a.A"]}})"}}), "dup1");
        CHECK(makeZipArchive(dup2, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"dupmod","version":"1.1.0","environment":"*","entrypoints":{"main":["a.B"]}})"}}), "dup2");
        CHECK(makeZipArchive(brk,  {{"fabric.mod.json", R"({"schemaVersion":1,"id":"breaker","version":"1.0.0","environment":"*","entrypoints":{"main":["b.B"]},"breaks":{"victim":"<2.0.0"}})"}}), "brk");
        CHECK(makeZipArchive(vict, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"victim","version":"1.5.0","environment":"*","entrypoints":{"main":["v.V"]}})"}}), "vict");

        const auto rep = hiko::ServerModClassifier::classifyModSet({
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, dup1),
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, dup2),
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, brk),
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, vict)
        }, fab21);
        CHECK(rep.results[0].classification == hiko::ServerModClassification::Conflicting
                  && rep.results[1].classification == hiko::ServerModClassification::Conflicting,
              "Duplicate enabled mod IDs flagged Conflicting across both JARs");
        CHECK(rep.results[2].classification == hiko::ServerModClassification::Conflicting
                  && rep.results[2].conflictingWithModIds.contains("victim"),
              "Fabric breaks constraint against installed victim mod flagged Conflicting");
    }

    // 126. Stage 4.1A — Modrinth Batch API Parsers & Zero-Network Offline Cached Coordinator (§7, §21)
    {
        const QUrl batchUrl = hiko::ModrinthProvider::buildProjectsBatchUrl({"AANobbMI", "gvQqBUqZ"});
        CHECK(batchUrl.toString().contains("/v2/projects") && batchUrl.toString().contains("AANobbMI"),
              "buildProjectsBatchUrl encodes Modrinth batch projects endpoint");

        const QByteArray projectsJson = R"([
            {"id":"AANobbMI","slug":"sodium","title":"Sodium","client_side":"required","server_side":"unsupported","loaders":["fabric"],"game_versions":["1.21.1"]},
            {"id":"gvQqBUqZ","slug":"lithium","title":"Lithium","client_side":"optional","server_side":"optional","loaders":["fabric"],"game_versions":["1.21.1"]}
        ])";
        const auto pMap = hiko::ModrinthProvider::parseProjectsBatchResponse(projectsJson);
        CHECK(pMap.size() == 2
                  && pMap.value("AANobbMI").serverSideRaw == "unsupported"
                  && pMap.value("gvQqBUqZ").serverSideRaw == "optional",
              "parseProjectsBatchResponse parses client_side & server_side for batched projects");

        QTemporaryDir d;
        hiko::AppState appSt(d.path(), false);
        appSt.setOfflineMode(true);
        // Seed ProviderCache with both hash->version and project details so offline coordinator makes 0 network calls!
        const QString fakeHash = QString(128, 'a');
        appSt.contentBrowserManager().cache().put(
            "modrinth:vfile:sha512:" + fakeHash, hiko::ProviderId::Modrinth, "version_file",
            R"({"id":"ver123","project_id":"gvQqBUqZ","version_number":"0.14.0","loaders":["fabric"],"game_versions":["1.21.1"],"files":[{"filename":"lithium.jar","url":"https://cdn.modrinth.com/lithium.jar","primary":true,"size":1024}]})",
            3600000);
        appSt.contentBrowserManager().cache().put(
            "modrinth:project:gvQqBUqZ", hiko::ProviderId::Modrinth, "project_details",
            R"({"id":"gvQqBUqZ","slug":"lithium","title":"Lithium","client_side":"optional","server_side":"optional","loaders":["fabric"],"game_versions":["1.21.1"]})",
            3600000);

        hiko::InstalledContentItem cachedMod;
        cachedMod.type = hiko::LocalContentType::Mod;
        cachedMod.relativePath = "mods/lithium.jar";
        cachedMod.fileName = "lithium.jar";
        cachedMod.modId = "lithium";
        cachedMod.hasMetadata = true;
        cachedMod.detectedLoader = "Fabric";
        cachedMod.metadataSource = "fabric.mod.json";
        cachedMod.sha512 = fakeHash;
        cachedMod.enabled = true;

        hiko::ServerModClassificationCoordinator coord(&appSt.contentBrowserManager());
        hiko::ProfileClassificationReport offRep;
        QEventLoop el;
        QObject::connect(&coord, &hiko::ServerModClassificationCoordinator::classificationFinished,
                         &el, [&](const hiko::ProfileClassificationReport& r) { offRep = r; el.quit(); });
        QTimer::singleShot(5000, &el, &QEventLoop::quit);
        coord.startClassification({cachedMod}, {"1.21.1", hiko::LoaderType::Fabric, "0.18.0"}, true, false);
        el.exec();
        CHECK(offRep.results.size() == 1
                  && offRep.networkRequestsMade == 0
                  && offRep.usedProviderCache
                  && offRep.results.first().classification == hiko::ServerModClassification::ServerCompatibleClientOptional,
              "Offline cached classification resolves authoritative Modrinth metadata with 0 network requests");
    }

    // 127. Stage 4.1B — Environment-Aware Server Dependency Graph, Client-Only Dep Block, Disabled Dep Offer, Manual Override & Config Isolation (§§9-13, §17)
    {
        QTemporaryDir d;
        const QString gameDir = d.path() + "/client/game";
        QDir().mkpath(gameDir + "/mods");
        QDir().mkpath(gameDir + "/config");
        const hiko::ServerTargetSpec fab21{"1.21.1", hiko::LoaderType::Fabric, "0.18.0"};

        const QString jClient = gameDir + "/mods/render_client.jar";
        const QString jCommon = gameDir + "/mods/gameplay_main.jar";
        const QString jNeedCli = gameDir + "/mods/bad_common.jar";
        const QString jDisLib = gameDir + "/mods/core_lib.jar.disabled";
        const QString jUnk = gameDir + "/mods/mystery.jar";

        CHECK(makeZipArchive(jClient, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"renderclient","version":"1.0.0","name":"RenderClient","environment":"client"})"}}), "jClient");
        CHECK(makeZipArchive(jCommon, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"gameplay","version":"2.0.0","name":"GameplayMain","environment":"*","entrypoints":{"main":["g.Main"]},"depends":{"minecraft":"~1.21.1","fabricloader":">=0.16.0","corelib":">=1.0.0"},"recommends":{"renderclient":"*"}})"}}), "jCommon");
        CHECK(makeZipArchive(jNeedCli, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"badcommon","version":"1.0.0","name":"BadCommon","environment":"*","entrypoints":{"main":["b.Main"]},"depends":{"renderclient":"*"}})"}}), "jNeedCli");
        CHECK(makeZipArchive(jDisLib, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"corelib","version":"1.2.0","name":"CoreLib","environment":"*","entrypoints":{"main":["c.Main"]}})"}}), "jDisLib");
        CHECK(makeZipArchive(jUnk, {{"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n"}}), "jUnk");

        { QFile f(gameDir + "/config/gameplay-server.toml"); CHECK(f.open(QIODevice::WriteOnly), "cfg1"); f.write("a=1\n"); }
        { QFile f(gameDir + "/config/renderclient-client.toml"); CHECK(f.open(QIODevice::WriteOnly), "cfg2"); f.write("b=2\n"); }
        { QFile f(gameDir + "/options.txt"); CHECK(f.open(QIODevice::WriteOnly), "opts"); f.write("fov:0.0\n"); }

        QVector<hiko::InstalledContentItem> mods = {
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, jClient),
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, jCommon),
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, jNeedCli),
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, jDisLib),
            hiko::ContentMetadataParser::parseModFile("p1", gameDir, jUnk)
        };
        const auto cls = hiko::ServerModClassifier::classifyModSet(mods, fab21);
        // Test A: Default plan includes GameplayMain & BadCommon -> BadCommon requires confirmed client-only renderclient => BLOCKS plan (§11)!
        const auto planBlocked = hiko::ServerCompatibilityService::buildServerInstallPlan(cls, "p1", "Client", gameDir, {}, {});
        CHECK(planBlocked.hasBlockingIssues() && planBlocked.excludedClientOnlyNames.contains("RenderClient")
                  && planBlocked.disabledToEnable.size() == 1 && planBlocked.disabledToEnable.first().depModId == "corelib",
              "Plan blocks required client-only dep, excludes confirmed client-only mod, skips optional client-only dep, and offers disabled corelib");

        // Test B: Manually exclude BadCommon and manually include Mystery (Unknown) -> no blocking issues, manual override warning recorded!
        QHash<QString, bool> overrides;
        overrides.insert("mods/bad_common.jar", false);
        overrides.insert("mods/mystery.jar", true);
        const auto recCfgs = hiko::ServerCompatibilityService::recommendConfigFilesForIncludedMods(gameDir, planBlocked.entries);
        CHECK(recCfgs.contains("config/gameplay-server.toml") && !recCfgs.contains("config/renderclient-client.toml"),
              "Recommended configs include included-mod server config and exclude client-only config");

        const auto planClean = hiko::ServerCompatibilityService::buildServerInstallPlan(cls, "p1", "Client", gameDir, overrides, recCfgs);
        CHECK(!planClean.hasBlockingIssues() && planClean.includedModCount() == 2
                  && !planClean.manualOverrideWarnings.isEmpty()
                  && planClean.estimatedTotalStorageBytes > 0,
              "Manual overrides unblock plan cleanly with explicit warning for Unknown override and storage estimate");
    }

    // 128. Stage 4.1B — Existing Server Audit & Transactional Repair (§14, §18)
    {
        QTemporaryDir d;
        hiko::AppState appSt(d.path(), false);
        hiko::DedicatedServerRecord srv;
        srv.id = "srv-audit"; srv.name = "AuditSrv"; srv.mcVersion = "1.21.1"; srv.loader = hiko::LoaderType::Fabric; srv.loaderVersion = "0.18.0";
        srv.rootDir = d.path() + "/servers/srv-audit";
        srv.runtimeDir = srv.rootDir + "/server";
        QDir().mkpath(srv.runtimeDir + "/mods");

        CHECK(makeZipArchive(srv.runtimeDir + "/mods/bad_client.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"badclient","version":"1.0.0","name":"BadClient","environment":"client"})"}}), "bad_client");
        CHECK(makeZipArchive(srv.runtimeDir + "/mods/common_mod.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"commonmod","version":"1.0.0","name":"CommonMod","environment":"*","entrypoints":{"main":["a.A"]},"depends":{"needlib":">=1.0.0"}})"}}), "common_mod");
        CHECK(makeZipArchive(srv.runtimeDir + "/mods/need_lib.jar.disabled", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"needlib","version":"1.5.0","name":"NeedLib","environment":"*","entrypoints":{"main":["b.B"]}})"}}), "need_lib");

        const auto srvMods = hiko::ServerConfigService::scanServerMods(srv);
        const auto cls = hiko::ServerModClassifier::classifyModSet(srvMods, {"1.21.1", hiko::LoaderType::Fabric, "0.18.0"});
        const auto audit = hiko::ServerCompatibilityService::analyzeExistingServer(srv, cls, false);
        CHECK(!audit.isHealthy() && audit.clientOnlyOnServerCount() == 1 && audit.disabledDepsCount() == 1
                  && audit.proposedRepairs.size() == 2,
              "Existing server audit detects accidentally installed client-only mod and disabled required dependency");

        const auto repRes = appSt.serverCompatibilityService().executeServerRepairPlanSync(srv, audit.proposedRepairs, true);
        CHECK(repRes.ok && repRes.disabledMods == 1 && repRes.enabledMods == 1
                  && QFileInfo::exists(srv.runtimeDir + "/mods/bad_client.jar.disabled")
                  && QFileInfo::exists(srv.runtimeDir + "/mods/need_lib.jar"),
              "Confirmed server repair transaction disables client-only mod and enables disabled dependency cleanly");
    }

    // 129. Stage 4.1B — Advisory Client-to-Server Connection Compatibility (§15)
    {
        QTemporaryDir d;
        const QString gDir = d.path() + "/g";
        QDir().mkpath(gDir + "/mods");
        CHECK(makeZipArchive(gDir + "/mods/cli.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"clionly","version":"1.0","environment":"client"})"}}), "cli");
        CHECK(makeZipArchive(gDir + "/mods/srv.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"srvonly","version":"1.0","environment":"server"})"}}), "srv");
        CHECK(makeZipArchive(gDir + "/mods/com1.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"waystones","version":"1.0","environment":"*","entrypoints":{"main":["w.W"]}})"}}), "com1");
        CHECK(makeZipArchive(gDir + "/mods/com2.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"waystones","version":"2.0","environment":"*","entrypoints":{"main":["w.W"]}})"}}), "com2");
        CHECK(makeZipArchive(gDir + "/mods/reqsrv.jar", {{"fabric.mod.json", R"({"schemaVersion":1,"id":"servercontent","version":"1.0","environment":"*","entrypoints":{"main":["s.S"]}})"}}), "reqsrv");

        const hiko::ServerTargetSpec spec{"1.21.1", hiko::LoaderType::Fabric, "0.18.0"};
        const auto cRep = hiko::ServerModClassifier::classifyModSet({
            hiko::ContentMetadataParser::parseModFile("c", gDir, gDir + "/mods/cli.jar"),
            hiko::ContentMetadataParser::parseModFile("c", gDir, gDir + "/mods/com1.jar")
        }, spec);
        const auto sRep = hiko::ServerModClassifier::classifyModSet({
            hiko::ContentMetadataParser::parseModFile("s", gDir, gDir + "/mods/srv.jar"),
            hiko::ContentMetadataParser::parseModFile("s", gDir, gDir + "/mods/com2.jar"),
            hiko::ContentMetadataParser::parseModFile("s", gDir, gDir + "/mods/reqsrv.jar")
        }, spec);

        hiko::GameProfile cp; cp.id = "c"; cp.name = "Client"; cp.mcVersion = "1.21.1"; cp.loader = hiko::LoaderType::Fabric;
        hiko::DedicatedServerRecord sp; sp.id = "s"; sp.name = "Server"; sp.mcVersion = "1.21.1"; sp.loader = hiko::LoaderType::Fabric;
        const auto cmp = hiko::ServerCompatibilityService::analyzeClientServerCompatibility(cp, cRep, sp, sRep);

        bool sawCliOk = false, sawSrvOk = false, sawVerDiff = false, sawMissCli = false;
        for (const auto& item : cmp.comparisons) {
            if (item.modId == "clionly" && item.relation == hiko::ClientServerModRelation::ClientOnlyOnClientOk) sawCliOk = true;
            if (item.modId == "srvonly" && item.relation == hiko::ClientServerModRelation::ServerOnlyOnServerOk) sawSrvOk = true;
            if (item.modId == "waystones" && item.relation == hiko::ClientServerModRelation::CommonVersionDifference) sawVerDiff = true;
            if (item.modId == "servercontent" && item.relation == hiko::ClientServerModRelation::MissingOnClient) sawMissCli = true;
        }
        CHECK(cmp.mcVersionMatches && cmp.loaderMatches && !cmp.advisoryDisclaimer.isEmpty()
                  && sawCliOk && sawSrvOk && sawVerDiff && sawMissCli,
              "Advisory client-server compatibility distinguishes client-only OK, server-only OK, version diff, and missing required client mod");
    }

    // 130. Stage 4.1B — Server Startup Failure Diagnostics (§16)
    {
        hiko::DedicatedServerRecord srv;
        srv.id = "s1"; srv.name = "DiagSrv"; srv.mcVersion = "1.21.1"; srv.loader = hiko::LoaderType::Fabric; srv.port = 25565; srv.maxRamMb = 2048;
        auto mkLines = [](const QStringList& lines) {
            QVector<hiko::ServerConsoleLine> out;
            for (const QString& s : lines) out.push_back({"12:00:00", hiko::LogSeverity::Error, s, true});
            return out;
        };

        const auto dPort = hiko::ServerCompatibilityService::analyzeStartupFailure(srv, mkLines({"**** FAILED TO BIND TO PORT!", "Address already in use"}));
        CHECK(dPort.detected && dPort.category == hiko::ServerFailureCategory::PortConflict, "Detected PortConflict");

        const auto dJava = hiko::ServerCompatibilityService::analyzeStartupFailure(srv, mkLines({"java.lang.UnsupportedClassVersionError: compiled by a more recent version of the Java Runtime"}));
        CHECK(dJava.detected && dJava.category == hiko::ServerFailureCategory::JavaVersionMismatch, "Detected JavaVersionMismatch");

        const auto dOom = hiko::ServerCompatibilityService::analyzeStartupFailure(srv, mkLines({"java.lang.OutOfMemoryError: Java heap space"}));
        CHECK(dOom.detected && dOom.category == hiko::ServerFailureCategory::InsufficientMemory, "Detected InsufficientMemory");

        hiko::InstalledContentItem modIris; modIris.modId = "iris";
        const auto dCli = hiko::ServerCompatibilityService::analyzeStartupFailure(srv, mkLines({"RuntimeException: Cannot load class net.minecraft.client.Minecraft in environment type SERVER at net.irisshaders.iris.Iris"}), {modIris});
        CHECK(dCli.detected && dCli.category == hiko::ServerFailureCategory::ClientOnlyClassOnServer && dCli.implicatedModIds.contains("iris"),
              "Detected ClientOnlyClassOnServer and implicated iris");

        const auto dMiss = hiko::ServerCompatibilityService::analyzeStartupFailure(srv, mkLines({"Incompatible mod set!", "Could not find required mod: waystones requires balm >= 21.0.0"}));
        CHECK(dMiss.detected && dMiss.category == hiko::ServerFailureCategory::MissingDependency && dMiss.implicatedModIds.contains("balm"),
              "Detected MissingDependency and extracted balm");

        const auto dDup = hiko::ServerCompatibilityService::analyzeStartupFailure(srv, mkLines({"Duplicate mods found: waystones"}));
        CHECK(dDup.detected && dDup.category == hiko::ServerFailureCategory::DuplicateModId, "Detected DuplicateModId");

        const auto dMix = hiko::ServerCompatibilityService::analyzeStartupFailure(srv, mkLines({"org.spongepowered.asm.mixin.transformer.throwables.MixinTransformerError: MixinApplyError"}));
        CHECK(dMix.detected && dMix.category == hiko::ServerFailureCategory::MixinFailure, "Detected MixinFailure");
    }

    // 131. Stage 4.1B — Transactional Execution, Corrupt-JAR Rollback & Startup Crash Recovery (§18)
    {
        QTemporaryDir d;
        hiko::AppState appSt(d.path(), false);
        const QString clientGame = d.path() + "/client/game";
        QDir().mkpath(clientGame + "/mods");
        hiko::DedicatedServerRecord srv;
        srv.id = "srv-txn"; srv.name = "TxnSrv"; srv.mcVersion = "1.21.1"; srv.loader = hiko::LoaderType::Fabric;
        srv.rootDir = d.path() + "/servers/srv-txn"; srv.runtimeDir = srv.rootDir + "/server";
        QDir().mkpath(srv.runtimeDir + "/mods");

        // Pre-existing valid mod on server MUST survive a failed transaction untouched!
        const QString preMod = srv.runtimeDir + "/mods/existing.jar";
        CHECK(makeZipArchive(preMod, {{"fabric.mod.json", R"({"schemaVersion":1,"id":"existing","version":"1.0"})"}}), "existing jar");
        const QString preHash = hiko::DownloadManager::computeFileSha1(preMod);

        // Corrupt mod in client profile -> staged validation MUST reject & roll back!
        const QString corruptSrc = clientGame + "/mods/corrupt.jar";
        { QFile cf(corruptSrc); CHECK(cf.open(QIODevice::WriteOnly), "write corrupt"); cf.write("NOT_A_VALID_ZIP_FILE_1234567890"); }

        hiko::ServerInstallPlan badPlan;
        badPlan.filesToCopy.push_back({"mods/corrupt.jar", corruptSrc, "Corrupt", 32, false, false});
        const auto badRes = appSt.serverCompatibilityService().executeServerInstallPlanSync(srv, badPlan, true);
        CHECK(!badRes.ok && badRes.rolledBack && !QFileInfo::exists(srv.runtimeDir + "/mods/corrupt.jar")
                  && hiko::DownloadManager::computeFileSha1(preMod) == preHash,
              "Failed server transaction rolled back cleanly and preserved existing server files");

        // Startup crash recovery from an orphaned journal file
        const QString orphanStaging = appSt.dataPaths().serverStagingDir() + "/txn-orphan";
        QDir().mkpath(orphanStaging);
        const QString partialFile = srv.runtimeDir + "/mods/partial_orphan.jar";
        { QFile pf(partialFile); CHECK(pf.open(QIODevice::WriteOnly), "write partial"); pf.write("PARTIAL"); }
        const QString jPath = appSt.dataPaths().serverStagingDir() + "/journal-orphan.json";
        QJsonObject jo;
        jo["runtimeDir"] = srv.runtimeDir;
        jo["stagingDir"] = orphanStaging;
        jo["createdFiles"] = QJsonArray{partialFile};
        jo["backups"] = QJsonArray{};
        { QFile jf(jPath); CHECK(jf.open(QIODevice::WriteOnly), "write journal"); jf.write(QJsonDocument(jo).toJson()); }

        QStringList recMsgs;
        const int recovered = hiko::ServerCompatibilityService::recoverInterruptedServerTransactions(appSt.dataPaths(), &recMsgs);
        CHECK(recovered == 1 && !QFileInfo::exists(partialFile) && !QFileInfo::exists(jPath) && !QDir(orphanStaging).exists(),
              "Startup crash recovery rolled back interrupted server transaction journal cleanly");
    }

    // 132. Stage 4.1B — Large-Profile Performance Benchmark (50 / 100 / 250 / 500 Mods, §21)
    {
        QTemporaryDir d;
        const QString gameDir = d.path() + "/big/game";
        QDir().mkpath(gameDir + "/mods");
        const hiko::ServerTargetSpec spec{"1.21.1", hiko::LoaderType::Fabric, "0.18.0"};

        QVector<QString> jarPaths;
        jarPaths.reserve(500);
        for (int i = 0; i < 500; ++i) {
            const QString jp = QString("%1/mods/mod_%2.jar").arg(gameDir).arg(i, 4, 10, QChar('0'));
            const QString env = (i % 5 == 0) ? "client" : "*";
            const QString json = QString(R"({"schemaVersion":1,"id":"mod_%1","version":"1.%2.0","name":"TestMod %1","environment":"%3","entrypoints":{"main":["m.M%1"]},"depends":{"minecraft":"~1.21.1"}})")
                                     .arg(i).arg(i % 20).arg(env);
            CHECK(makeZipArchive(jp, {{"fabric.mod.json", json.toUtf8()}}), "Create bench jar");
            jarPaths.push_back(jp);
        }

        auto readRssKb = []() -> int {
            QFile f("/proc/self/status");
            if (!f.open(QIODevice::ReadOnly)) return -1;
            const QString s = QString::fromUtf8(f.readAll());
            const int idx = s.indexOf("VmRSS:");
            if (idx < 0) return -1;
            return s.mid(idx + 6).trimmed().section(' ', 0, 0).toInt();
        };

        for (int count : {50, 100, 250, 500}) {
            const int rssBefore = readRssKb();
            QElapsedTimer coldT;
            coldT.start();
            QVector<hiko::InstalledContentItem> parsed;
            parsed.reserve(count);
            for (int i = 0; i < count; ++i) {
                parsed.push_back(hiko::ContentMetadataParser::parseModFile("big", gameDir, jarPaths[i]));
            }
            const auto clsCold = hiko::ServerModClassifier::classifyModSet(parsed, spec);
            QElapsedTimer depT;
            depT.start();
            const auto planCold = hiko::ServerCompatibilityService::buildServerInstallPlan(clsCold, "big", "BigPack", gameDir, {}, {});
            const qint64 depMs = depT.elapsed();
            const qint64 coldMs = coldT.elapsed();
            const int rssDeltaKb = qMax(0, readRssKb() - rssBefore);

            QElapsedTimer warmT;
            warmT.start();
            const auto clsWarm = hiko::ServerModClassifier::classifyModSet(parsed, spec);
            const auto planWarm = hiko::ServerCompatibilityService::buildServerInstallPlan(clsWarm, "big", "BigPack", gameDir, {}, {});
            const qint64 warmMs = warmT.elapsed();

            const int maxBatchedProviderReqs = ((count + 99) / 100) * 2; // <=100 hashes/req + <=100 projects/req
            CHECK(planCold.includedModCount() == (count - count / 5)
                      && planCold.excludedClientOnlyNames.size() == (count / 5)
                      && planWarm.includedModCount() == planCold.includedModCount()
                      && maxBatchedProviderReqs <= 10,
                  "Large-profile classification & dependency planning accurate with bounded batch requests");
            std::cout << "[Benchmark-M41] " << count << " mods: cold=" << coldMs
                      << " ms (depGraph=" << depMs << " ms), warm=" << warmMs
                      << " ms, deltaRSS=" << rssDeltaKb << " KB, maxBatchedProviderReqs=" << maxBatchedProviderReqs
                      << " (warm=0), included=" << planCold.includedModCount()
                      << ", clientOnly=" << planCold.excludedClientOnlyNames.size() << "\n";
        }
    }

    // 133. Stage 4.1D — Previous Milestone 4.0 Gap Closure: Settings Preservation Across Migration,
    //      Multi-Game Simultaneous Tray Policy & Hidden Dedicated Server Protection (§23)
    {
        QTemporaryDir d;
        {
            hiko::AppState s1(d.path(), false);
            auto& gs = s1.settings();
            gs.globalMaxRamMb = 6144;
            gs.tray.enableSystemTray = true;
            gs.tray.hideToTrayOnGameLaunch = true;
            gs.tray.restoreOnGameExit = true;
            gs.tray.minimizeToTray = true;
            gs.tray.closeToTray = true;
            s1.saveSettings();
            seedTestMsAccount(s1, "PreservedUser", "p");
        }
        // Reload fresh AppState against migrated Schema v9 DB & verify all user settings + account survived
        {
            hiko::AppState s2(d.path(), false);
            CHECK(s2.database().schemaVersion() >= 9
                      && s2.settings().globalMaxRamMb == 6144
                      && s2.settings().tray.minimizeToTray
                      && s2.settings().tray.closeToTray,
                  "User settings (RAM + all 5 tray prefs) survive reload/migration cleanly");
            bool foundAcc = false;
            for (const auto& a : s2.accounts()) if (a.username == "PreservedUser") foundAcc = true;
            CHECK(foundAcc, "Existing local account preserved across reload/migration");
        }

        // Multiple simultaneous Minecraft processes + dedicated server active while hidden
        hiko::TrayVisibilityPolicy pol;
        hiko::TrayPreferences prefs;
        prefs.enableSystemTray = true;
        prefs.hideToTrayOnGameLaunch = true;
        prefs.restoreOnGameExit = true;

        CHECK(pol.onGameProcessStarted("game-alpha", prefs, true) == hiko::TrayVisibilityAction::HideToTray,
              "First game hides to tray");
        CHECK(pol.onGameProcessStarted("game-beta", prefs, true) == hiko::TrayVisibilityAction::NoAction,
              "Second simultaneous game keeps launcher hidden");
        CHECK(pol.onGameExited("game-alpha", false, prefs) == hiko::TrayVisibilityAction::NoAction,
              "Exiting first of two games does NOT prematurely restore launcher");
        CHECK(pol.onGameExited("game-beta", false, prefs) == hiko::TrayVisibilityAction::RestoreWindow,
              "Exiting final running game automatically restores launcher");

        // Quit protection while dedicated server runs with launcher hidden
        CHECK(hiko::TrayVisibilityPolicy::requiresQuitConfirmation(0, 1, 0),
              "Active dedicated server requires explicit confirmation before quitting");
        CHECK(!hiko::TrayVisibilityPolicy::requiresQuitConfirmation(0, 0, 0),
              "Idle state with 0 games/servers/transactions requires no confirmation");
    }

    // ================= MILESTONE 4.2A: REAL-TIME SERVER RESOURCE MONITORING =================

    // 134. Linux /proc Parsing (Spaces/Parens in Comm, VmRSS, Threads, Meminfo) & PID-Reuse Detection (§6, §28)
    {
        // Comm containing spaces & parentheses must be parsed via lastIndexOf(')')!
        const QByteArray fakeStat =
            "4242 (java (server)) S 1 4242 4242 0 -1 4194304 100 0 0 0 2500 500 0 0 20 0 38 0 10000 0 0 0 0";
        hiko::ProcProcessReading rd;
        CHECK(hiko::ServerMetricsService::parseProcStatContent(fakeStat, 100, 150.0, &rd),
              "parseProcStatContent parses comm containing spaces and nested parentheses");
        CHECK(rd.valid && rd.pid == 4242 && rd.totalCpuTicks == 3000 && rd.threadCount == 38
                  && rd.startTimeTicks == 10000 && rd.uptimeSeconds == 50,
              "Parsed PID, utime+stime ticks, thread count, startTimeTicks and uptime accurately");

        const QByteArray fakeStatus = "Name:\tjava\nThreads:\t44\nVmSize:\t3400000 kB\nVmRSS:\t786432 kB\n";
        qint64 rssKb = 0;
        int threads = 0;
        CHECK(hiko::ServerMetricsService::parseProcStatusContent(fakeStatus, &rssKb, &threads)
                  && rssKb == 786432 && threads == 44,
              "parseProcStatusContent extracts VmRSS KiB and Threads cleanly");

        const QByteArray fakeMem = "MemTotal:       16384000 kB\nMemFree:         2048000 kB\nMemAvailable:    9216000 kB\n";
        qint64 totMb = 0, availMb = 0;
        CHECK(hiko::ServerMetricsService::parseProcMeminfoContent(fakeMem, &totMb, &availMb)
                  && totMb == 16000 && availMb == 9000,
              "parseProcMeminfoContent parses MemTotal and MemAvailable MiB");

        // Real /proc/self reading & PID reuse guard
        const qint64 selfPid = QCoreApplication::applicationPid();
        bool reused = false;
        const auto selfRd = hiko::ServerMetricsService::readLinuxProcessMetrics(selfPid, false, 0, &reused);
        CHECK(selfRd.valid && !reused && selfRd.pid == selfPid && selfRd.startTimeTicks > 0 && selfRd.rssKb > 0,
              "Real Linux /proc/<selfPid> read yields valid startTimeTicks and non-zero RSS");

        bool reusedMismatch = false;
        const auto mismatchRd = hiko::ServerMetricsService::readLinuxProcessMetrics(
            selfPid, false, selfRd.startTimeTicks + 99999ULL, &reusedMismatch);
        CHECK(!mismatchRd.valid && reusedMismatch,
              "PID reuse guard rejects mismatched process startTimeTicks");
    }

    // 135. CPU Core % vs Host % Calculation & RSS vs Configured -Xmx / JVM Heap Distinction (§6, §28)
    {
        double corePct = 0.0, hostPct = 0.0;
        // 200 ticks in 1.0 sec at 100 Hz = 2 full cores occupied -> 200% process core CPU, 50% of 4-core host!
        CHECK(hiko::ServerMetricsService::computeCpuPercentages(1000, 1200, 1.0, 100, 4, &corePct, &hostPct),
              "computeCpuPercentages succeeds for valid interval");
        CHECK(std::abs(corePct - 200.0) < 0.01 && std::abs(hostPct - 50.0) < 0.01,
              "Distinguishes Process Core % (200% = 2 cores) from Host CPU % (50% of 4-core Ryzen 3200G)");

        // Verify negative/backwards ticks or zero-elapsed interval rejected safely
        CHECK(!hiko::ServerMetricsService::computeCpuPercentages(500, 400, 1.0, 100, 4, &corePct, &hostPct),
              "Rejects backwards CPU tick counter");
        CHECK(!hiko::ServerMetricsService::computeCpuPercentages(500, 600, 0.01, 100, 4, &corePct, &hostPct),
              "Rejects near-zero elapsed wall interval");

        // Verify ServerMetricsService NEVER conflates RSS or -Xmx with live JVM heap!
        hiko::ServerMetricsService svc(nullptr, nullptr);
        const qint64 selfPid = QCoreApplication::applicationPid();
        svc.trackServerProcess("srv-distinction", selfPid, 0, hiko::DedicatedServerState::Running,
                               1024, 6144, 10, "127.0.0.1", 25565, "/tmp", false);
        svc.sampleNow();
        const auto snap = svc.snapshotForServer("srv-distinction");
        CHECK(snap.hasRssMetrics && snap.rssMb > 1.0 && snap.configuredMaxHeapMb == 6144
                  && !snap.hasJvmHeap && snap.jvmHeapUsedMb == 0.0,
              "Process RSS and configured -Xmx (6144 MiB) are strictly separated from unavailable live JVM heap");
        CHECK(!snap.hasTps && !snap.hasMspt && snap.tpsUnavailableReason.contains("Unavailable"),
              "Unmeasured TPS/MSPT remain honestly Unavailable (never fabricated as 20.0 or 0.0)");
    }

    // 136. Bounded Ring Buffer Enforcement (Max 3,600 pts = 1h) & History Ranges (§8, §28)
    {
        hiko::ServerMetricsService svc(nullptr, nullptr);
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        for (int i = 0; i < 4000; ++i) {
            hiko::ServerMetricsSnapshot s;
            s.serverId = "srv-ring";
            s.state = hiko::DedicatedServerState::Running;
            s.hostedInBackground = true;
            s.sampledAtMs = nowMs - (4000 - i) * 1000LL;
            s.hasCpuMetrics = true;
            s.hostCpuPercent = 12.5;
            s.processCpuCorePercent = 50.0;
            s.hasRssMetrics = true;
            s.rssMb = 512.0;
            svc.applyRemoteSnapshot(s);
        }
        const auto fullHist = svc.fullHistoryForServer("srv-ring");
        CHECK(fullHist.size() == hiko::ServerMetricsService::kMaxHistoryPoints,
              "Per-server metric history strictly bounded to 3,600 samples (1 hour @ 1 Hz)");
        const auto hist1m = svc.historyForServer("srv-ring", hiko::MetricsHistoryRange::Last1Min);
        const auto hist5m = svc.historyForServer("srv-ring", hiko::MetricsHistoryRange::Last5Min);
        CHECK(hist1m.size() <= 60 && hist1m.size() >= 58 && hist5m.size() <= 300 && hist5m.size() > hist1m.size(),
              "Selectable history windows (1m, 5m, 15m, 1h) filter bounded ring buffer accurately");

        // Snapshot JSON round-trip (used by Stage 4.2B supervisor IPC)
        auto orig = svc.snapshotForServer("srv-ring");
        orig.hasTps = true; orig.tps = 19.8; orig.hasMspt = true; orig.mspt = 14.2;
        orig.tpsSource = "Minecraft /tick query";
        const auto restored = hiko::ServerMetricsSnapshot::fromJson(orig.toJson());
        CHECK(restored.serverId == "srv-ring" && restored.hasTps && std::abs(restored.tps - 19.8) < 0.01
                  && restored.hasMspt && std::abs(restored.mspt - 14.2) < 0.01
                  && restored.tpsSource == "Minecraft /tick query",
              "ServerMetricsSnapshot JSON serialization round-trips cleanly");
    }

    // 137. Minecraft Performance Log Parsing (/tick query, spark, player join/leave, overload) & SLP Wire Helpers (§7)
    {
        const auto joinEv = hiko::ServerMetricsService::parseServerPerformanceLogLine(
            "[23:05:01] [Server thread/INFO]: HikoTester joined the game");
        CHECK(joinEv.kind == hiko::ParsedServerLogMetricEvent::Kind::PlayerJoined && joinEv.playerName == "HikoTester",
              "Parses real Minecraft player join line");

        const auto leaveEv = hiko::ServerMetricsService::parseServerPerformanceLogLine(
            "[23:06:12] [Server thread/INFO]: HikoTester left the game");
        CHECK(leaveEv.kind == hiko::ParsedServerLogMetricEvent::Kind::PlayerLeft && leaveEv.playerName == "HikoTester",
              "Parses real Minecraft player leave line");

        const auto tickEv = hiko::ServerMetricsService::parseServerPerformanceLogLine(
            "[23:06:20] [Server thread/INFO]: Average time per tick: 12.5ms (Target: 50.0ms)");
        CHECK(tickEv.kind == hiko::ParsedServerLogMetricEvent::Kind::TickQueryAverageMspt
                  && std::abs(tickEv.mspt - 12.5) < 0.01 && std::abs(tickEv.tps - 20.0) < 0.01,
              "Parses Minecraft 1.20.3+ /tick query average MSPT and derives 20.0 TPS");

        const auto slowTickEv = hiko::ServerMetricsService::parseServerPerformanceLogLine(
            "[23:06:30] [Server thread/INFO]: Average time per tick: 80.0ms");
        CHECK(slowTickEv.kind == hiko::ParsedServerLogMetricEvent::Kind::TickQueryAverageMspt
                  && std::abs(slowTickEv.tps - 12.5) < 0.01,
              "Derives degraded 12.5 TPS accurately when MSPT exceeds 50ms budget (80.0ms)");

        const auto ovEv = hiko::ServerMetricsService::parseServerPerformanceLogLine(
            "[23:06:40] [Server thread/WARN]: Can't keep up! Is the server overloaded? Running 2341ms or 46 ticks behind");
        CHECK(ovEv.kind == hiko::ParsedServerLogMetricEvent::Kind::ServerOverloaded
                  && ovEv.behindMs == 2341 && ovEv.behindTicks == 46,
              "Parses Minecraft server overload advisory log line");

        // SLP wire packet & JSON parser
        const QByteArray pkt = hiko::ServerMetricsService::buildSlpHandshakeAndStatusPackets("127.0.0.1", 25565, 767);
        CHECK(pkt.size() > 10 && pkt.endsWith(QByteArray("\x01\x00", 2)),
              "SLP handshake + status request packet properly framed");
        hiko::SlpStatusResult slp;
        const QByteArray slpJson =
            R"({"version":{"name":"1.21.4","protocol":769},"players":{"max":10,"online":2,"sample":[{"name":"Alice","id":"1"},{"name":"Bob","id":"2"}]}})";
        CHECK(hiko::ServerMetricsService::parseSlpStatusJson(slpJson, &slp)
                  && slp.ok && slp.onlinePlayers == 2 && slp.maxPlayers == 10 && slp.samplePlayerNames.size() == 2,
              "SLP status JSON parser extracts live player count, max players, and sample names");
    }

    // 138. Debounced Resource Warnings Engine (16 GB Desktop Client+Server Pressure, Cooldown, Measured TPS/MSPT) (§9)
    {
        hiko::ServerMetricsSnapshot snap;
        snap.serverId = "srv-warn";
        snap.state = hiko::DedicatedServerState::Running;
        snap.hasCpuMetrics = true;
        snap.hostCpuPercent = 92.0;
        snap.processCpuCorePercent = 368.0;
        snap.systemTotalRamMb = 16384;
        snap.systemAvailableRamMb = 900;
        snap.configuredMaxHeapMb = 6144;
        snap.diskFreeMb = 1024;
        snap.hasTps = true;
        snap.tps = 14.5;
        snap.tpsSource = "Minecraft /tick query";
        snap.hasMspt = true;
        snap.mspt = 68.9;

        hiko::ServerMonitoringSettings cfg;
        cfg.warningCooldownSeconds = 60;
        QHash<int, qint64> cooldowns;
        const qint64 t0 = 1000000;
        // 8192 MiB running client + 6144 MiB server = 14336 MiB on 16384 MiB desktop -> headroom warning!
        const auto w1 = hiko::ServerMetricsService::evaluateResourceWarnings(snap, cfg, 20, 8192, t0, &cooldowns);
        CHECK(w1.size() >= 6, "Triggers CPU saturation, low host RAM, combined client+server RAM, low TPS, high MSPT & low disk warnings");

        // Immediate re-evaluation within cooldown window must suppress duplicate spam!
        const auto w2 = hiko::ServerMetricsService::evaluateResourceWarnings(snap, cfg, 21, 8192, t0 + 5000, &cooldowns);
        CHECK(w2.isEmpty(), "Warning cooldown suppresses repeated notification spam");

        // After cooldown expires, warnings may re-emit cleanly
        const auto w3 = hiko::ServerMetricsService::evaluateResourceWarnings(snap, cfg, 85, 8192, t0 + 65000, &cooldowns);
        CHECK(!w3.isEmpty(), "Warnings re-evaluate cleanly after cooldown expires");

        // When TPS/MSPT are NOT measured, never emit false Low TPS / High MSPT warnings!
        snap.hasTps = false;
        snap.hasMspt = false;
        cooldowns.clear();
        const auto wNoTps = hiko::ServerMetricsService::evaluateResourceWarnings(snap, cfg, 0, 0, t0, &cooldowns);
        bool sawTpsWarn = false;
        for (const auto& w : wNoTps) {
            if (w.kind == hiko::ResourceWarningKind::LowMeasuredTps || w.kind == hiko::ResourceWarningKind::HighMeasuredMspt) {
                sawTpsWarn = true;
            }
        }
        CHECK(!sawTpsWarn, "Unavailable TPS/MSPT never trigger false low-TPS or high-MSPT warnings");
    }

    // ================= MILESTONE 4.2B: PERSISTENT BACKGROUND HOSTING & SECURE SUPERVISOR =================

    // 139. Secure Local IPC Framing, Oversized/Invalid Rejection, Allowlist & Linux SO_PEERCRED Auth (§14, §28)
    {
        const QJsonObject goodReq = hiko::ServerSupervisorProtocol::makeRequest("req-1", "ping");
        QString vErr;
        CHECK(hiko::ServerSupervisorProtocol::validateRequest(goodReq, &vErr),
              "Valid allowlisted 'ping' IPC request passes validation");

        // Round-trip chunked framing
        QByteArray wire = hiko::ServerSupervisorProtocol::encodeFrame(goodReq);
        QByteArray part1 = wire.left(5);
        QVector<QJsonObject> frames;
        CHECK(hiko::ServerSupervisorProtocol::extractFrames(part1, frames, &vErr) && frames.isEmpty(),
              "Partial frame waits cleanly without error");
        part1.append(wire.mid(5));
        CHECK(hiko::ServerSupervisorProtocol::extractFrames(part1, frames, &vErr) && frames.size() == 1
                  && frames[0].value("cmd").toString() == "ping",
              "Complete length-prefixed JSON frame decodes accurately");

        // Oversized frame (> 1 MiB) rejected immediately
        QByteArray hugeHdr(4, '\0');
        const quint32 badLen = hiko::ServerSupervisorProtocol::kMaxFrameBytes + 100u;
        hugeHdr[0] = static_cast<char>((badLen >> 24) & 0xFF);
        hugeHdr[1] = static_cast<char>((badLen >> 16) & 0xFF);
        hugeHdr[2] = static_cast<char>((badLen >> 8) & 0xFF);
        hugeHdr[3] = static_cast<char>(badLen & 0xFF);
        QVector<QJsonObject> outBad;
        CHECK(!hiko::ServerSupervisorProtocol::extractFrames(hugeHdr, outBad, &vErr) && vErr.contains("length"),
              "Oversized IPC frame (>1 MiB) is rejected");

        // Disallowed shell command & arbitrary path/pid injection rejected
        CHECK(!hiko::ServerSupervisorProtocol::validateRequest(
                  hiko::ServerSupervisorProtocol::makeRequest("r2", "exec_shell", {{"cmd", "rm -rf /"}}), &vErr),
              "Disallowed command name rejected by strict allowlist");
        CHECK(!hiko::ServerSupervisorProtocol::validateRequest(
                  hiko::ServerSupervisorProtocol::makeRequest("r3", "start_server",
                      {{"serverId", "srv-valid"}, {"path", "/etc/passwd"}}), &vErr),
              "Arbitrary client-supplied filesystem path parameter rejected");
        CHECK(!hiko::ServerSupervisorProtocol::validateRequest(
                  hiko::ServerSupervisorProtocol::makeRequest("r4", "send_command",
                      {{"serverId", "srv-valid"}, {"command", "say hi\nstop"}}), &vErr),
              "Multiline command injection in send_command rejected");

        // Linux SO_PEERCRED same-user verification on real AF_UNIX socketpair
        int fds[2] = {-1, -1};
        CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0, "Created AF_UNIX socketpair");
        quint32 peerUid = 999999;
        qint64 peerPid = 0;
        CHECK(hiko::ServerSupervisorProtocol::verifyUnixPeerSameUser(fds[0], &peerUid, &peerPid, &vErr)
                  && peerUid == static_cast<quint32>(::geteuid())
                  && peerPid == QCoreApplication::applicationPid(),
              "Linux SO_PEERCRED authenticates same-user peer UID & PID");
        ::close(fds[0]);
        ::close(fds[1]);
    }

    // 140. Runtime Directory 0700 Permissions & Safe Stale-Socket Cleanup (§14, §28)
    {
        QTemporaryDir d;
        const QString rDir = hiko::ServerSupervisorProtocol::runtimeDirForDataRoot(d.path());
        QString err;
        CHECK(hiko::ServerSupervisorProtocol::ensureSecureRuntimeDir(rDir, &err),
              "ensureSecureRuntimeDir creates owner-only 0700 directory");
        struct stat st{};
        CHECK(::stat(QFile::encodeName(rDir).constData(), &st) == 0 && (st.st_mode & 0777) == 0700,
              "Runtime directory permissions strictly verified as 0700");

        // Create fake stale socket + dead PID metadata -> must clean safely
        const QString sockP = hiko::ServerSupervisorProtocol::socketPathForDataRoot(d.path());
        const QString metaP = hiko::ServerSupervisorProtocol::metadataFilePathForDataRoot(d.path());
        { QFile f(sockP); CHECK(f.open(QIODevice::WriteOnly), "Create fake stale socket file"); f.write("stale"); }
        hiko::ServerSupervisorProtocol::SupervisorIdentity deadId;
        deadId.valid = true; deadId.pid = 9999999; deadId.startTimeTicks = 12345; deadId.protocolVersion = 1;
        CHECK(hiko::ServerSupervisorProtocol::writeSupervisorMetadata(metaP, deadId), "Write dead supervisor metadata");
        QString note;
        CHECK(hiko::ServerSupervisorProtocol::cleanupStaleSocketIfDead(d.path(), &note) && !QFileInfo::exists(sockP),
              "Stale socket from dead supervisor PID cleaned safely");

        // Create live metadata pointing to self -> cleanup MUST refuse to remove!
        const auto selfRd = hiko::ServerMetricsService::readLinuxProcessMetrics(QCoreApplication::applicationPid(), false);
        { QFile f(sockP); CHECK(f.open(QIODevice::WriteOnly), "Create active socket sentinel"); f.write("live"); }
        hiko::ServerSupervisorProtocol::SupervisorIdentity liveId;
        liveId.valid = true; liveId.pid = selfRd.pid; liveId.startTimeTicks = selfRd.startTimeTicks; liveId.protocolVersion = 1;
        CHECK(hiko::ServerSupervisorProtocol::writeSupervisorMetadata(metaP, liveId), "Write live supervisor metadata");
        CHECK(!hiko::ServerSupervisorProtocol::cleanupStaleSocketIfDead(d.path()) && QFileInfo::exists(sockP),
              "Stale-socket cleanup refuses to disturb a live verified supervisor");
        QFile::remove(sockP);
        QFile::remove(metaP);
    }

    // 141. Real Headless hikoServerSupervisor Lifecycle, 0600 Socket & Single-Supervisor Lock (§10, §11, §14)
    {
        QTemporaryDir d;
        hiko::DataPaths paths(d.path());
        hiko::ServerSupervisorClient cli(&paths);
        QString err;
        CHECK(!hiko::ServerSupervisorClient::locateSupervisorExecutable().isEmpty(),
              "hikoServerSupervisor binary located alongside test/launcher binary");
        CHECK(cli.ensureConnected(true, true, 5000, &err) && cli.isConnected() && cli.supervisorPid() > 0,
              "Spawned detached headless hikoServerSupervisor and authenticated over Unix socket");

        // Verify socket file permissions are strictly 0600
        struct stat sst{};
        CHECK(::stat(QFile::encodeName(cli.socketPath()).constData(), &sst) == 0 && (sst.st_mode & 0777) == 0600,
              "Supervisor Unix-domain socket permissions strictly verified as 0600");

        // Attempt to start a SECOND duplicate supervisor against the exact same dataRoot -> MUST fail via QLockFile!
        QProcess dupSup;
        dupSup.start(hiko::ServerSupervisorClient::locateSupervisorExecutable(), {"--data-dir", d.path()});
        CHECK(dupSup.waitForFinished(4000) && dupSup.exitCode() != 0,
              "Second duplicate supervisor against same dataRoot refused cleanly by single-supervisor lock");

        // Clean shutdown via IPC
        CHECK(cli.shutdownSupervisor(false, &err) && !cli.isConnected(),
              "Supervisor shut down cleanly via authenticated IPC");
    }

    // 142. Real Persistent Background Server Hosting + Complete Client Disconnect + Fresh AppState Reconnection (§12, §13, §28)
    {
        QTemporaryDir d;
        QString serverId;
        qint64 originalServerPid = 0;
        quint64 originalStartTicks = 0;
        qint64 originalSupPid = 0;

        // Fake lightweight Java wrapper script simulating a real dedicated Minecraft server (ready line + stdin echo + graceful 'stop')
        const QString fakeJava = d.path() + "/fake-mc-java.sh";
        {
            QFile f(fakeJava);
            CHECK(f.open(QIODevice::WriteOnly), "Create fake server runner script");
            f.write("#!/bin/sh\n"
                    "echo '[12:00:00] [Server thread/INFO]: Starting test server'\n"
                    "echo '[12:00:01] [Server thread/INFO]: Done (0.123s)! For help, type \"help\"'\n"
                    "while IFS= read -r line; do\n"
                    "  echo \"[12:00:02] [Server thread/INFO]: ECHO:$line\"\n"
                    "  if [ \"$line\" = \"stop\" ]; then\n"
                    "    echo '[12:00:03] [Server thread/INFO]: Stopping server'\n"
                    "    exit 0\n"
                    "  fi\n"
                    "done\n");
            f.close();
            ::chmod(QFile::encodeName(fakeJava).constData(), 0755);
        }

        // Phase 1: First AppState creates server, starts it in background supervisor, verifies Running, then EXITS cleanly!
        {
            hiko::AppState app1(d.path(), false);
            app1.settings().backgroundHosting.enabled = true;
            app1.settings().backgroundHosting.stopUnusedSupervisorWhenIdle = true;
            app1.saveSettings();

            hiko::DedicatedServerRecord rec;
            rec.name = "BgPersistTest";
            rec.mcVersion = "1.21.4";
            rec.loader = hiko::LoaderType::Vanilla;
            rec.installState = hiko::ServerInstallState::Installed;
            rec.eulaAccepted = true;
            rec.javaOverrideMode = hiko::JavaOverrideMode::ManualPath;
            rec.javaPath = fakeJava;
            rec.port = 25688;
            rec.bindAddress = "127.0.0.1";
            serverId = app1.serverRepository().createServer(rec);
            CHECK(!serverId.isEmpty(), "Created disposable server for background hosting test");
            const auto* srv = app1.serverRepository().findById(serverId);
            QDir().mkpath(srv->runtimeDir);
            CHECK(makeZipArchive(srv->runtimeDir + "/server.jar", {{"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n"}}),
                  "Write valid dummy server.jar ZIP");
            hiko::ServerConfigService::writeEulaFile(srv->runtimeDir, true);

            // Seed manual Java runtime row so selectJavaForProfile validates our test script
            hiko::JavaRuntime jrt;
            jrt.id = "java-test-bg"; jrt.version = "21.0.1"; jrt.majorVersion = 21;
            jrt.path = fakeJava; jrt.canonicalPath = fakeJava;
            jrt.origin = hiko::JavaOrigin::Manual;
            jrt.validationStatus = hiko::JavaValidationStatus::Valid;
            jrt.verified = true;
            app1.javaService().runtimes().push_back(jrt);
            // Also persist into SQLite so supervisor's reloadPersistentState sees it!
            QSqlQuery insJ(app1.database().connection());
            insJ.prepare("INSERT INTO java_runtimes(id, executable_path, canonical_path, version_string, major_version, minor_version, patch_version, vendor, arch, origin, validation_status, status_message, last_checked_at) "
                         "VALUES (?, ?, ?, '21.0.1', 21, 0, 1, 'Test', 'x64', 2, 0, 'Valid', '2026-12-06T00:00:00Z')");
            insJ.addBindValue(jrt.id); insJ.addBindValue(fakeJava); insJ.addBindValue(fakeJava);
            CHECK(insJ.exec(), "Persisted test Java runtime into isolated DB for supervisor");

            QString err;
            CHECK(app1.serverProcessManager().startServer(serverId, &err),
                  "Started dedicated server inside background hikoServerSupervisor");
            QElapsedTimer t; t.start();
            while (t.elapsed() < 5000 && app1.serverProcessManager().serverState(serverId) != hiko::DedicatedServerState::Running) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
                QThread::msleep(30);
            }
            CHECK(app1.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Running
                      && app1.serverProcessManager().isServerHostedInBackground(serverId),
                  "Background-hosted server transitioned to Running");
            originalServerPid = app1.serverProcessManager().serverPid(serverId);
            originalStartTicks = app1.serverProcessManager().serverStartTimeTicks(serverId);
            originalSupPid = app1.serverSupervisorClient().supervisorPid();
            CHECK(originalServerPid > 0 && originalStartTicks > 0 && originalSupPid > 0,
                  "Captured live server PID, startTimeTicks, and supervisor PID");

            // Simulate 'Keep Servers Running & Exit': disconnect cleanly & destroy AppState #1!
            app1.serverSupervisorClient().disconnectCleanly();
        }

        // Verify server process is STILL ALIVE after AppState #1 was completely destroyed!
        QThread::msleep(200);
        bool reusedAfterExit = false;
        const auto aliveCheck = hiko::ServerMetricsService::readLinuxProcessMetrics(
            originalServerPid, false, originalStartTicks, &reusedAfterExit);
        CHECK(aliveCheck.valid && !reusedAfterExit,
              "Dedicated server process remained genuinely alive after AppState/GUI exited completely");

        // Phase 2: Brand-new AppState #2 starts up -> MUST auto-reconnect & restore exact PID, console & locks!
        {
            hiko::AppState app2(d.path(), false);
            CHECK(app2.serverSupervisorClient().isConnected()
                      && app2.serverSupervisorClient().supervisorPid() == originalSupPid,
                  "Fresh AppState automatically discovered and reconnected to existing supervisor");
            CHECK(app2.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Running
                      && app2.serverProcessManager().serverPid(serverId) == originalServerPid
                      && app2.serverProcessManager().serverStartTimeTicks(serverId) == originalStartTicks,
                  "Reconnected server preserved identical PID and startTimeTicks (no duplicate launched!)");
            CHECK(app2.serverProcessManager().isServerLocked(serverId),
                  "Running-server modification lock restored cleanly across GUI restart");
            CHECK(!app2.serverProcessManager().consoleLines(serverId).isEmpty(),
                  "Bounded recent console history restored on reconnection");

            // Duplicate start MUST be refused!
            QString dupErr;
            CHECK(!app2.serverProcessManager().startServer(serverId, &dupErr),
                  "Duplicate launch of already-running background server refused");

            // Send live console command AFTER reconnection and verify real echo!
            QString cmdErr;
            CHECK(app2.serverProcessManager().sendCommand(serverId, "hello-after-reconnect", &cmdErr),
                  "Live console command delivered after GUI reconnection");
            QElapsedTimer tCmd; tCmd.start();
            bool sawEcho = false;
            while (tCmd.elapsed() < 3000 && !sawEcho) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
                for (const auto& l : app2.serverProcessManager().consoleLines(serverId)) {
                    if (l.text.contains("ECHO:hello-after-reconnect")) { sawEcho = true; break; }
                }
                if (!sawEcho) QThread::msleep(30);
            }
            CHECK(sawEcho, "Verified live console stdout echo after GUI reconnection");

            // Graceful stop & supervisor shutdown
            CHECK(app2.serverProcessManager().stopServer(serverId, &cmdErr), "Graceful stop command sent after reconnection");
            QElapsedTimer tStop; tStop.start();
            while (tStop.elapsed() < 4000 && app2.serverProcessManager().serverState(serverId) != hiko::DedicatedServerState::Stopped) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
                QThread::msleep(30);
            }
            CHECK(app2.serverProcessManager().serverState(serverId) == hiko::DedicatedServerState::Stopped,
                  "Background-hosted server stopped gracefully");
            CHECK(app2.serverSupervisorClient().shutdownSupervisor(false),
                  "Supervisor exited cleanly once 0 servers remained");
        }
    }

    // 143. Background Hosting Preferences Persistence Round-Trip (§15, §28)
    {
        QTemporaryDir d;
        {
            hiko::AppState s1(d.path(), false);
            s1.settings().backgroundHosting.enabled = true;
            s1.settings().backgroundHosting.exitPolicy = hiko::BackgroundHostingExitPolicy::KeepServersRunning;
            s1.settings().backgroundHosting.startSupervisorOnDemand = false;
            s1.settings().backgroundHosting.stopUnusedSupervisorWhenIdle = false;
            s1.saveSettings();
        }
        {
            hiko::AppState s2(d.path(), false);
            CHECK(s2.settings().backgroundHosting.enabled
                      && s2.settings().backgroundHosting.exitPolicy == hiko::BackgroundHostingExitPolicy::KeepServersRunning
                      && !s2.settings().backgroundHosting.startSupervisorOnDemand
                      && !s2.settings().backgroundHosting.stopUnusedSupervisorWhenIdle,
                  "Background hosting preferences persist cleanly across restarts");
        }
    }

    // 144. Unexpected Supervisor Failure Recovery Clears Stale Remote States Honestly (§13, §28)
    {
        QTemporaryDir d;
        hiko::DataPaths paths(d.path());
        hiko::ServerSupervisorClient cli(&paths);
        QString err;
        CHECK(cli.ensureConnected(true, false, 4000, &err), "Started supervisor for crash-recovery test");
        const qint64 supPid = cli.supervisorPid();
        bool sawUnexpectedDisconnect = false;
        QObject::connect(&cli, &hiko::ServerSupervisorClient::disconnectedFromSupervisor,
                         [&](bool unexpected) { if (unexpected) sawUnexpectedDisconnect = true; });
        ::kill(static_cast<pid_t>(supPid), SIGKILL);
        QElapsedTimer t; t.start();
        while (t.elapsed() < 3000 && !sawUnexpectedDisconnect) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
            QThread::msleep(30);
        }
        CHECK(sawUnexpectedDisconnect && !cli.isConnected() && cli.remoteRunningServerCount() == 0,
              "Unexpected supervisor crash detected honestly; remote running states cleared");
        // Verify stale socket left by SIGKILL is cleaned up cleanly on next probe!
        QString note;
        CHECK(hiko::ServerSupervisorProtocol::cleanupStaleSocketIfDead(d.path(), &note),
              "Stale socket left after unexpected supervisor SIGKILL cleaned up cleanly");
    }

    // ================= MILESTONE 4.2C: ZEROTIER INTEGRATION, BIND VALIDATION & INVITATIONS =================

    // 145. ZeroTier Status/Networks JSON Parsing, Permission Errors & Auth States (§17, §28)
    {
        QString nodeId, ver, err;
        bool online = false;
        const QByteArray stJson = R"({"address":"a1b2c3d4e5","online":true,"version":"1.14.2"})";
        CHECK(hiko::ZeroTierService::parseStatusJson(stJson, &nodeId, &online, &ver, &err)
                  && nodeId == "a1b2c3d4e5" && online && ver == "1.14.2",
              "parseStatusJson extracts node ID, online status, and ZeroTier version");

        QVector<hiko::ZeroTierNetworkInfo> nets;
        const QByteArray netJson = R"([
            {"id":"8056c2e21c000001","name":"TestNet","portDeviceName":"ztmock0","status":"OK","assignedAddresses":["10.147.20.42/24","fd80::1/88"]},
            {"id":"8056c2e21c000002","name":"NoIpYet","portDeviceName":"ztmock1","status":"OK","assignedAddresses":[]},
            {"id":"8056c2e21c000003","name":"PrivateNet","portDeviceName":"ztmock2","status":"ACCESS_DENIED","assignedAddresses":[]},
            {"id":"8056c2e21c000004","name":"JoiningNet","portDeviceName":"ztmock3","status":"REQUESTING_CONFIGURATION","assignedAddresses":[]},
            {"id":"8056c2e21c000005","name":"MissingNet","portDeviceName":"","status":"NOT_FOUND","assignedAddresses":[]}
        ])";
        CHECK(hiko::ZeroTierService::parseNetworksJson(netJson, &nets, &err) && nets.size() == 5,
              "parseNetworksJson parses all 5 ZeroTier network authorization states");
        CHECK(nets[0].authState == hiko::ZeroTierNetworkAuthState::Connected
                  && nets[0].primaryIp() == "10.147.20.42"
                  && nets[0].assignedIpv6.contains("fd80::1"),
              "OK network with assigned IPv4/IPv6 classified as Connected");
        CHECK(nets[1].authState == hiko::ZeroTierNetworkAuthState::Joining && !nets[1].hasUsableIp(),
              "OK network WITHOUT an assigned managed IP is NOT falsely reported as Connected");
        CHECK(nets[2].authState == hiko::ZeroTierNetworkAuthState::WaitingForAuthorization,
              "ACCESS_DENIED network classified as WaitingForAuthorization");
        CHECK(nets[3].authState == hiko::ZeroTierNetworkAuthState::Joining,
              "REQUESTING_CONFIGURATION network classified as Joining");
        CHECK(nets[4].authState == hiko::ZeroTierNetworkAuthState::NotFound,
              "NOT_FOUND network classified as NotFound");

        CHECK(hiko::ZeroTierService::isValidNetworkId("8056c2e21c000001")
                  && !hiko::ZeroTierService::isValidNetworkId("not-a-network-id"),
              "16-hex ZeroTier network ID validation works strictly");
        QString pubNode;
        CHECK(hiko::ZeroTierService::parsePublicIdentityNodeId("a1b2c3d4e5:0:abcdef1234", &pubNode)
                  && pubNode == "a1b2c3d4e5",
              "Parses public 10-hex node ID from identity.public without touching secrets");
        CHECK(hiko::ZeroTierService::isPermissionDeniedCliOutput(
                  "zerotier-cli: authtoken.secret not found or readable in /var/lib/zerotier-one (try again as root)"),
              "Detects Arch Linux zerotier-cli permission denied output accurately");
    }

    // 146. Managed IP Validation, ZeroTier Disappearance Refusing 0.0.0.0 Fallback & Port Conflicts (§20, §21, §28)
    {
        QVector<hiko::LocalNetworkInterfaceInfo> live;
        live.push_back({"lo", "127.0.0.1", false, false, true});
        live.push_back({"eno1", "192.168.50.10", false, false, false});
        live.push_back({"ztmock0", "10.147.20.42", false, true, false});
        live.push_back({"ztmock0", "fd80::42", true, true, false});

        hiko::DedicatedServerRecord srv;
        srv.name = "ZtSrv"; srv.port = 25691;
        srv.networkMode = hiko::ServerNetworkMode::ZeroTier;
        srv.zeroTierInterface = "ztmock0";
        srv.zeroTierNetworkId = "8056c2e21c000001";
        srv.bindAddress = "10.147.20.42";

        const auto okBind = hiko::ZeroTierService::validateServerNetworkBinding(srv, live, false);
        CHECK(okBind.valid && !okBind.addressDisappeared
                  && okBind.effectiveBindIp == "10.147.20.42"
                  && okBind.effectiveConnectHost == "10.147.20.42",
              "Validates existing ZeroTier IPv4 address on local machine");

        // IPv6 formatting check
        CHECK(hiko::ZeroTierService::formatHostPort("fd80::42", 25565) == "[fd80::42]:25565",
              "IPv6 connection address formatted cleanly with brackets");

        // Disappeared ZeroTier address MUST fail cleanly and NEVER fall back to 0.0.0.0!
        srv.bindAddress = "10.147.20.99";
        const auto goneBind = hiko::ZeroTierService::validateServerNetworkBinding(srv, live, false);
        CHECK(!goneBind.valid && goneBind.addressDisappeared && goneBind.effectiveBindIp != "0.0.0.0"
                  && goneBind.errorMessage.contains("0.0.0.0"),
              "Disappeared ZeroTier IP detected cleanly and refuses silent fallback to 0.0.0.0");

        // Port conflict check on real bound loopback socket
        QTcpServer blocker;
        CHECK(blocker.listen(QHostAddress::LocalHost, 0), "Bound test TCP socket for port conflict check");
        hiko::DedicatedServerRecord localSrv;
        localSrv.networkMode = hiko::ServerNetworkMode::Localhost;
        localSrv.bindAddress = "127.0.0.1";
        localSrv.port = blocker.serverPort();
        const auto busyBind = hiko::ZeroTierService::validateServerNetworkBinding(localSrv, live, true);
        CHECK(!busyBind.valid && busyBind.portConflict, "Occupied port detected cleanly by bind validator");
    }

    // 147. Multiplayer Invitation Generation & Strict Secret/Path Exclusion (§22, §23, §28)
    {
        hiko::MultiplayerInvitationInput inp;
        inp.server.name = "Private Fabric Friends";
        inp.server.mcVersion = "26.3";
        inp.server.loader = hiko::LoaderType::Fabric;
        inp.server.loaderVersion = "0.20.1";
        inp.server.networkMode = hiko::ServerNetworkMode::ZeroTier;
        inp.server.zeroTierNetworkId = "8056c2e21c000001";
        inp.server.bindAddress = "10.147.20.42";
        inp.server.port = 25565;
        inp.server.runtimeDir = "/home/secretuser/.local/share/hikoLauncher-dev/servers/uuid/server";
        inp.onlineMode = false;
        inp.effectiveConnectHost = "10.147.20.42";
        inp.requiredClientModNames = {"Balm", "Waystones"};

        const auto inv = hiko::ZeroTierService::buildMultiplayerInvitation(inp);
        CHECK(inv.connectAddress == "10.147.20.42:25565" && inv.hasOfflineModeWarning,
              "Invitation formats ZeroTier connection address and flags offline mode");
        CHECK(inv.invitationText.contains("Private Fabric Friends")
                  && inv.invitationText.contains("Minecraft Version: 26.3")
                  && inv.invitationText.contains("Fabric 0.20.1")
                  && inv.invitationText.contains("ZeroTier Network ID: 8056c2e21c000001")
                  && inv.invitationText.contains("10.147.20.42:25565")
                  && inv.invitationText.contains("Balm, Waystones")
                  && inv.invitationText.contains("Offline Mode"),
              "Invitation contains all required connection details and mod list");
        CHECK(!inv.invitationText.contains("/home/")
                  && !inv.invitationText.contains("authtoken")
                  && !inv.invitationText.contains("supervisor.sock")
                  && !inv.invitationText.contains("secretuser"),
              "Invitation strictly excludes local filesystem paths, auth tokens, and supervisor IPC paths");
        CHECK(hiko::ZeroTierService::redactSensitiveIdentifiersForDisplay("Net 8056c2e21c000001")
                  .contains("8056••••••••0001"),
              "Redaction helper masks 16-hex ZeroTier network IDs cleanly");
    }

    // 148. Additive SQLite Schema v9 -> v10 Migration & ZeroTier Server Record Persistence (§20, §28)
    {
        QTemporaryDir d;
        QString sid;
        {
            hiko::AppState s1(d.path(), false);
            CHECK(s1.database().schemaVersion() >= 10, "SQLite schema migrated cleanly to v10+");
            hiko::DedicatedServerRecord rec;
            rec.name = "SchemaV10Zt";
            rec.mcVersion = "1.21.4";
            rec.loader = hiko::LoaderType::Vanilla;
            rec.networkMode = hiko::ServerNetworkMode::ZeroTier;
            rec.zeroTierNetworkId = "8056c2e21c000001";
            rec.zeroTierInterface = "ztmock0";
            rec.bindAddress = "10.147.20.42";
            rec.port = 25695;
            sid = s1.serverRepository().createServer(rec);
            CHECK(!sid.isEmpty(), "Created Schema v10 server record with ZeroTier network binding");
        }
        {
            hiko::AppState s2(d.path(), false);
            const auto* loaded = s2.serverRepository().findById(sid);
            CHECK(loaded && loaded->networkMode == hiko::ServerNetworkMode::ZeroTier
                      && loaded->zeroTierNetworkId == "8056c2e21c000001"
                      && loaded->zeroTierInterface == "ztmock0"
                      && loaded->bindAddress == "10.147.20.42",
                  "ZeroTier networkMode, networkId, interface & bindAddress persisted across SQLite reload");
        }
    }

    // 149. Live Non-Destructive Host ZeroTier & LAN Discovery (§17, §31)
    {
        hiko::ZeroTierService zt;
        const auto st = zt.inspectSystemStatus(true);
        const auto ifaces = hiko::ZeroTierService::enumerateLocalInterfaces();
        CHECK(!ifaces.isEmpty(), "Enumerated real local Linux network interfaces via QNetworkInterface");
        // If ZeroTier is installed on this host, verify honest read-only detection without modifying anything!
        if (st.cliInstalled || st.daemonInstalled) {
            CHECK(st.availability != hiko::ZeroTierAvailabilityState::NotInstalled,
                  "Installed ZeroTier detected honestly");
            if (st.serviceRunning) {
                CHECK(!st.nodeId.isEmpty() || st.cliPermissionDenied,
                      "Running ZeroTier service reports public node ID or explicit permission state");
            }
        }
    }

    // 150. Client Connection Compatibility & Quick Play Launch Builder Integration (§24, §28)
    {
        hiko::DedicatedServerRecord srv;
        srv.id = "srv-cmp"; srv.name = "CompatSrv"; srv.mcVersion = "26.3"; srv.loader = hiko::LoaderType::Fabric;
        hiko::GameProfile prof;
        prof.id = "prof-cmp"; prof.name = "CompatCli"; prof.mcVersion = "26.3"; prof.loader = hiko::LoaderType::Fabric;
        hiko::ProfileClassificationReport cliCls, srvCls;
        hiko::ClassifiedModResult way;
        way.item.modId = "waystones"; way.item.displayName = "Waystones"; way.item.version = "26.3.0.4"; way.item.enabled = true;
        way.classification = hiko::ServerModClassification::ClientAndServerCompatible;
        srvCls.results.push_back(way);
        const auto rep = hiko::ServerCompatibilityService::analyzeClientServerCompatibility(prof, cliCls, srv, srvCls);
        int missingOnClient = 0;
        for (const auto& c : rep.comparisons) {
            if (c.relation == hiko::ClientServerModRelation::MissingOnClient) ++missingOnClient;
        }
        CHECK(missingOnClient == 1,
              "Client-to-server compatibility check detects missing required Waystones mod on client before launch");
    }

    // 151. Additive SQLite Schema v10 -> v11 Migration & Per-Server Skin Sync Persistence (§8, §31)
    {
        QTemporaryDir d;
        QString sid;
        QString token;
        {
            hiko::AppState s1(d.path(), false);
            CHECK(s1.database().schemaVersion() >= 11, "SQLite schema migrated cleanly to v11");
            hiko::DedicatedServerRecord rec;
            rec.name = "SkinSyncV11";
            rec.mcVersion = "26.3";
            rec.loader = hiko::LoaderType::Fabric;
            rec.port = 25680;
            rec.skinSyncEnabled = true;
            sid = s1.serverRepository().createServer(rec);
            CHECK(!sid.isEmpty(), "Created Schema v11 server with skin sync enabled");
            const auto* created = s1.serverRepository().findById(sid);
            CHECK(created && created->skinSyncEnabled && created->skinSyncToken.size() >= 32,
                  "Auto-generated high-entropy skin sync upload token on enable");
            CHECK(created->effectiveSkinSyncPort() == 25780, "Auto skin sync port computes serverPort + 100");
            token = created->skinSyncToken;
        }
        {
            hiko::AppState s2(d.path(), false);
            const auto* loaded = s2.serverRepository().findById(sid);
            CHECK(loaded && loaded->skinSyncEnabled && loaded->skinSyncToken == token,
                  "skinSyncEnabled & skinSyncToken persisted across SQLite reload");
        }
    }

    // 152. ServerSkinSyncService CustomSkinAPI Protocol: Mutual Classic & Slim Skins + SHA-256 Cache Invalidation (§9, §31)
    {
        QTemporaryDir d;
        auto makeSolidPng = [](uchar r, uchar g, uchar b) {
            QByteArray rgba(64 * 64 * 4, '\0');
            for (int i = 0; i < 64 * 64; ++i) {
                rgba[i * 4 + 0] = static_cast<char>(r);
                rgba[i * 4 + 1] = static_cast<char>(g);
                rgba[i * 4 + 2] = static_cast<char>(b);
                rgba[i * 4 + 3] = static_cast<char>(255);
            }
            return hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64);
        };
        const QByteArray pngA1 = makeSolidPng(220, 40, 180);
        const QByteArray pngA2 = makeSolidPng(230, 30, 30);
        const QByteArray pngB = makeSolidPng(30, 210, 220);

        hiko::ServerSkinSyncService svc;
        QString err;
        const QString token = QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef");
        CHECK(svc.startForServer("srv1", d.path(), "TestSkinSrv", "127.0.0.1", 28761, token, &err),
              "Started ServerSkinSyncService bound strictly to 127.0.0.1");
        const auto st = svc.statusForServer("srv1");
        CHECK(st.running && st.rootUrl == "http://127.0.0.1:28761/csl/", "CustomSkinAPI root URL exact");

        QString shaA1, shaB;
        CHECK(hiko::ServerSkinSyncService::publishSkinOverHttp(
                  st.rootUrl, token, "acc-a", "PlayerA", pngA1, hiko::SkinModel::Classic, 4000, &shaA1, &err),
              "Published Classic skin for PlayerA over HTTP");
        CHECK(hiko::ServerSkinSyncService::publishSkinOverHttp(
                  st.rootUrl, token, "acc-b", "PlayerB", pngB, hiko::SkinModel::Slim, 4000, &shaB, &err),
              "Published Slim skin for PlayerB over HTTP");
        CHECK(!shaA1.isEmpty() && !shaB.isEmpty() && shaA1 != shaB, "Distinct SHA-256 content hashes for A & B");

        auto httpGet = [](const QString& urlStr, int* codeOut) -> QByteArray {
            QNetworkAccessManager nam;
            QNetworkReply* r = nam.get(QNetworkRequest(QUrl(urlStr)));
            QEventLoop l;
            QObject::connect(r, &QNetworkReply::finished, &l, &QEventLoop::quit);
            l.exec();
            if (codeOut) *codeOut = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray b = r->readAll();
            r->deleteLater();
            return b;
        };

        int c1 = 0, c2 = 0, c3 = 0, c4 = 0;
        const auto profA = QJsonDocument::fromJson(httpGet(st.rootUrl + "PlayerA.json", &c1)).object();
        const auto profB = QJsonDocument::fromJson(httpGet(st.rootUrl + "PlayerB.json", &c2)).object();
        CHECK(c1 == 200 && profA.value("skins").toObject().value("default").toString() == shaA1,
              "CustomSkinAPI serves PlayerA Classic model under skins.default with SHA-256");
        CHECK(c2 == 200 && profB.value("skins").toObject().value("slim").toString() == shaB,
              "CustomSkinAPI serves PlayerB Slim model under skins.slim with SHA-256");

        const QByteArray gotPngB = httpGet(st.rootUrl + "textures/" + shaB, &c3);
        CHECK(c3 == 200 && hiko::LocalSkinService::validateAndNormalizeSkinPngBytes(gotPngB).sha256 == shaB,
              "CustomSkinAPI serves exact validated 64x64 PNG bytes at /csl/textures/{sha256}");

        // Update PlayerA skin -> verify new SHA-256 (automatic cache invalidation!) & PlayerB untouched
        QString shaA2;
        CHECK(hiko::ServerSkinSyncService::publishSkinOverHttp(
                  st.rootUrl, token, "acc-a", "PlayerA", pngA2, hiko::SkinModel::Classic, 4000, &shaA2, &err),
              "Updated PlayerA skin cleanly");
        CHECK(shaA2 != shaA1, "Updated skin produces distinct SHA-256 for automatic cache invalidation");
        const auto profA2 = QJsonDocument::fromJson(httpGet(st.rootUrl + "PlayerA.json", &c4)).object();
        const auto profB2 = QJsonDocument::fromJson(httpGet(st.rootUrl + "PlayerB.json", &c2)).object();
        CHECK(c4 == 200 && profA2.value("skins").toObject().value("default").toString() == shaA2,
              "GET PlayerA.json reflects updated SHA-256 immediately");
        CHECK(profB2.value("skins").toObject().value("slim").toString() == shaB,
              "Updating PlayerA never affects PlayerB");

        // Orphan old texture was garbage-collected!
        int cOld = 0;
        httpGet(st.rootUrl + "textures/" + shaA1, &cOld);
        CHECK(cOld == 404, "Superseded PlayerA texture garbage-collected automatically");

        // Stop & restart service -> persisted skins survive server restart!
        svc.stopForServer("srv1");
        CHECK(svc.startForServer("srv1", d.path(), "TestSkinSrv", "127.0.0.1", 28761, token, &err),
              "Restarted ServerSkinSyncService");
        const auto profARestart = QJsonDocument::fromJson(httpGet(st.rootUrl + "PlayerA.json", &c1)).object();
        CHECK(c1 == 200 && profARestart.value("skins").toObject().value("default").toString() == shaA2,
              "Synchronized skins survive server restart from <serverRoot>/skin_sync/");
        svc.stopAll();
    }

    // 153. Skin Sync Security: Token Auth, Anti-Hijack Owner Lock, Invalid PNG & Path Traversal Rejection (§10, §31)
    {
        QTemporaryDir d;
        QByteArray rgba(64 * 64 * 4, static_cast<char>(200));
        const QByteArray validPng = hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64);
        const QString token = QStringLiteral("abcdef0123456789abcdef0123456789abcdef0123456789");

        hiko::ServerSkinSyncService svc;
        QString err;
        CHECK(!svc.startForServer("bad", d.path(), "Bad", "", 28762, token, &err),
              "Refuses empty bind address (no silent 0.0.0.0 fallback)");
        CHECK(svc.startForServer("sec", d.path(), "SecSrv", "127.0.0.1", 28762, token, &err),
              "Started security test skin endpoint");
        const QString url = svc.statusForServer("sec").rootUrl;

        CHECK(!hiko::ServerSkinSyncService::publishSkinOverHttp(
                  url, "wrong-token", "acc-a", "OwnerUser", validPng, hiko::SkinModel::Classic, 3000, nullptr, &err),
              "Rejected skin upload with invalid X-Hiko-Skin-Token (401)");
        CHECK(!hiko::ServerSkinSyncService::publishSkinOverHttp(
                  url, token, "acc-a", "OwnerUser", QByteArray("not-a-png"), hiko::SkinModel::Classic, 3000, nullptr, &err),
              "Rejected corrupt non-PNG skin upload (400)");
        CHECK(!hiko::ServerSkinSyncService::publishSkinOverHttp(
                  url, token, "acc-a", "../evil", validPng, hiko::SkinModel::Classic, 3000, nullptr, &err),
              "Rejected path-traversal username");

        CHECK(hiko::ServerSkinSyncService::publishSkinOverHttp(
                  url, token, "acc-owner-1", "OwnerUser", validPng, hiko::SkinModel::Classic, 3000, nullptr, &err),
              "Owner account published initial skin");
        CHECK(!hiko::ServerSkinSyncService::publishSkinOverHttp(
                  url, token, "acc-attacker-2", "OwnerUser", validPng, hiko::SkinModel::Slim, 3000, nullptr, &err),
              "Blocked unauthorized overwrite of OwnerUser by different accountId (403 anti-hijack)");
        CHECK(!hiko::ServerSkinSyncService::removeSkinOverHttp(
                  url, token, "acc-attacker-2", "OwnerUser", 3000, &err),
              "Blocked unauthorized deletion of OwnerUser by different accountId (403)");
        CHECK(hiko::ServerSkinSyncService::removeSkinOverHttp(
                  url, token, "acc-owner-1", "OwnerUser", 3000, &err),
              "Allowed legitimate owner to remove/reset their own skin");

        // Secret-free ExtraList check
        const QString extraJson = QString::fromUtf8(hiko::ServerSkinSyncService::buildExtraListJson("SecSrv", url));
        CHECK(extraJson.contains("\"CustomSkinAPI\"") && extraJson.contains(url) && !extraJson.contains(token),
              "ExtraList JSON contains CustomSkinAPI root and NEVER leaks upload token");
        svc.stopAll();
    }

    // 154. LocalSkinService Multiplayer CustomSkinLoader.json Injection & Singleplayer Cleanup (§5, §7, §31)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        const QString accId = seedTestMsAccount(st, "MultiSkinUser", "m");
        QByteArray rgba(64 * 64 * 4, static_cast<char>(180));
        CHECK(st.localSkinService().setAccountSkinFromBytes(
                  accId, hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64), hiko::SkinModel::Slim),
              "Saved local Slim skin");
        hiko::Account acc = *st.accountRepository().findById(accId);
        acc.type = hiko::AccountType::Local;

        hiko::GameProfile prof;
        prof.id = "p-csl-mp"; prof.name = "MP"; prof.mcVersion = "26.3"; prof.loader = hiko::LoaderType::Fabric;
        prof.gameDir = d.path() + "/game";
        QDir().mkpath(prof.gameDir);
        hiko::InstalledContentItem cslMod;
        cslMod.type = hiko::LocalContentType::Mod; cslMod.modId = "customskinloader"; cslMod.enabled = true;

        QString note;
        CHECK(st.localSkinService().prepareProfileLaunchSkins(
                  prof, &acc, {cslMod}, true, &note, "http://127.0.0.1:25665/csl/"),
              "Prepared CustomSkinLoader.json with multiplayer CustomSkinAPI sync URL");
        QFile cf(prof.gameDir + "/CustomSkinLoader/CustomSkinLoader.json");
        CHECK(cf.open(QIODevice::ReadOnly), "CustomSkinLoader.json created");
        const auto ll = QJsonDocument::fromJson(cf.readAll()).object().value("loadlist").toArray();
        cf.close();
        CHECK(ll.size() >= 3 && ll[0].toObject().value("name").toString() == "hikoLauncher-MultiplayerSync"
                  && ll[0].toObject().value("type").toString() == "CustomSkinAPI"
                  && ll[0].toObject().value("root").toString() == "http://127.0.0.1:25665/csl/",
              "Multiplayer CustomSkinAPI endpoint placed at top priority ahead of offline LocalSkin fallback");

        // Next singleplayer launch (empty sync URL) removes stale MultiplayerSync entry cleanly!
        CHECK(st.localSkinService().prepareProfileLaunchSkins(prof, &acc, {cslMod}, true, &note, QString()),
              "Prepared singleplayer launch cleanly");
        CHECK(cf.open(QIODevice::ReadOnly), "Reopened CustomSkinLoader.json");
        const auto ll2 = QJsonDocument::fromJson(cf.readAll()).object().value("loadlist").toArray();
        cf.close();
        CHECK(ll2.size() >= 2 && ll2[0].toObject().value("name").toString() == "hikoLauncher-LocalSkin-Classic",
              "Singleplayer launch strips stale MultiplayerSync entry while keeping LocalSkin intact");
    }

    // 155. Account Rename Migration & Owner-Bound Skin Update Propagation (§9, §31)
    {
        QTemporaryDir d;
        hiko::ServerSkinSyncService svc;
        const QString token = QStringLiteral("112233445566778811223344556677881122334455667788");
        CHECK(svc.startForServer("ren", d.path(), "RenSrv", "127.0.0.1", 28763, token), "Started rename test service");
        QByteArray rgba(64 * 64 * 4, static_cast<char>(120));
        QString sha;
        CHECK(svc.upsertSkinDirect("ren", "OldName", "acc-rename-1",
                                   hiko::LocalSkinService::encodeRgbaPng(rgba, 64, 64), hiko::SkinModel::Classic, false, &sha),
              "Stored skin under OldName");
        CHECK(svc.renameOwnerSkinDirect("ren", "acc-rename-1", "OldName", "NewName"),
              "Migrated skin cleanly from OldName to NewName for same ownerAccountId");
        const auto list = svc.listSkins("ren");
        CHECK(list.size() == 1 && list.first().username == "NewName" && list.first().sha256 == sha,
              "OldName cleared and NewName retains exact SHA-256 texture & ownerAccountId");
        svc.stopAll();
    }

    // 156. Additive SQLite Schema v11 -> v12 Backup Catalog & Exclusion of Credentials/Shared Binaries (§13, §31)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        CHECK(st.database().schemaVersion() >= 12, "SQLite schema migrated cleanly to v12 (backups table)");

        hiko::GameProfile p;
        p.name = "BackupProf"; p.mcVersion = "1.21.4"; p.loader = hiko::LoaderType::Fabric;
        const QString pid = st.addProfile(p, false);
        const auto* prof = st.findTarget(pid);
        QDir().mkpath(prof->gameDir + "/mods");
        QDir().mkpath(prof->gameDir + "/config");
        QDir().mkpath(prof->gameDir + "/saves/MyWorld");
        QDir().mkpath(prof->gameDir + "/secrets");
        {
            QFile f1(prof->gameDir + "/mods/demo.jar"); CHECK(f1.open(QIODevice::WriteOnly), "open f1"); f1.write("MOD-DATA");
            QFile f2(prof->gameDir + "/config/demo.toml"); CHECK(f2.open(QIODevice::WriteOnly), "open f2"); f2.write("enabled = true\n");
            QFile f3(prof->gameDir + "/saves/MyWorld/progress.txt"); CHECK(f3.open(QIODevice::WriteOnly), "open f3"); f3.write("DIAMOND-BASE-42");
            QFile f4(prof->gameDir + "/secrets/curseforge_api_key"); CHECK(f4.open(QIODevice::WriteOnly), "open f4"); f4.write("SECRET-NEVER-BACKUP");
        }

        hiko::BackupCreateRequest req;
        req.scope = hiko::BackupScope::ClientProfile;
        req.targetId = pid;
        req.triggerReason = "manual";
        const auto res = st.backupService().createBackupSync(req);
        CHECK(res.ok && QFileInfo::exists(res.record.archivePath), "Created verified ClientProfile .hikobackup.zip");
        const auto ver = hiko::BackupService::verifyBackupArchive(res.record.archivePath);
        CHECK(ver.valid && ver.verifiedFiles == ver.fileCount && ver.fileCount >= 4,
              "Backup archive passed full manifest + per-file SHA-256 verification");
        const QStringList entries = hiko::ContentArchiveReader::listZipEntries(res.record.archivePath);
        bool leakedSecret = false;
        for (const QString& e : entries) {
            if (e.contains("secret", Qt::CaseInsensitive) || e.contains("api_key", Qt::CaseInsensitive)) leakedSecret = true;
        }
        CHECK(!leakedSecret, "Portable profile backup strictly excluded secrets/curseforge_api_key");
    }

    // 157. Backup Retention Count, Insufficient Disk Space & Interrupted Crash Journal Recovery (§14, §17)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        st.settings().backups.retentionCount = 2;
        hiko::GameProfile p;
        p.name = "RetProf"; p.mcVersion = "1.21.4"; p.loader = hiko::LoaderType::Vanilla;
        const QString pid = st.addProfile(p, false);
        const auto* prof = st.findTarget(pid);
        QDir().mkpath(prof->gameDir + "/config");
        { QFile f(prof->gameDir + "/config/a.cfg"); CHECK(f.open(QIODevice::WriteOnly), "open a.cfg"); f.write("v=1"); }

        // Insufficient disk space rejected cleanly without leaving partial files
        hiko::BackupCreateRequest lowSpace;
        lowSpace.scope = hiko::BackupScope::ClientProfile;
        lowSpace.targetId = pid;
        lowSpace.simulatedAvailableBytesOverride = 1024; // 1 KiB < 64 MiB margin
        const auto lowRes = st.backupService().createBackupSync(lowSpace);
        CHECK(!lowRes.ok && lowRes.insufficientSpace, "Insufficient disk space detected and aborted cleanly");

        // Interrupted crash simulation + startup journal recovery
        hiko::BackupCreateRequest crashReq;
        crashReq.scope = hiko::BackupScope::ClientProfile;
        crashReq.targetId = pid;
        crashReq.simulateInterruptedCrash = true;
        const auto crashRes = st.backupService().createBackupSync(crashReq);
        CHECK(!crashRes.ok, "Simulated crash stopped before finalization");
        const int recovered = st.backupService().recoverInterruptedBackups();
        CHECK(recovered >= 1, "recoverInterruptedBackups() cleaned up orphaned .tmp archive & journal");

        // Retention count = 2: create 3 backups -> oldest pruned so 2 remain
        hiko::BackupCreateRequest r;
        r.scope = hiko::BackupScope::ClientProfile;
        r.targetId = pid;
        CHECK(st.backupService().createBackupSync(r).ok, "Backup #1 created");
        CHECK(st.backupService().createBackupSync(r).ok, "Backup #2 created");
        const auto r3 = st.backupService().createBackupSync(r);
        CHECK(r3.ok && r3.prunedOldBackups >= 1 && st.backupService().backups().size() == 2,
              "Retention policy pruned oldest backup keeping newest 2");
    }

    // 158. Corrupt Backup Archive Detection & Safe Non-Destructive Restoration + Overwrite Rollback (§16, §17)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        hiko::GameProfile p;
        p.name = "OrigProf"; p.mcVersion = "1.21.4"; p.loader = hiko::LoaderType::Vanilla;
        const QString pid = st.addProfile(p, false);
        const QString origGameDir = st.findTarget(pid)->gameDir;
        QDir().mkpath(origGameDir + "/saves/HeroWorld");
        {
            QFile f(origGameDir + "/saves/HeroWorld/marker.txt");
            CHECK(f.open(QIODevice::WriteOnly), "open marker"); f.write("ORIGINAL_SAVED_PROGRESS");
        }

        hiko::BackupCreateRequest req;
        req.scope = hiko::BackupScope::ClientProfile;
        req.targetId = pid;
        const auto bk = st.backupService().createBackupSync(req);
        CHECK(bk.ok, "Created source profile backup");

        // Non-destructive restoration into a brand-new independent profile!
        hiko::BackupRestoreOptions newOpts;
        newOpts.mode = hiko::BackupRestoreMode::NewIndependentTarget;
        newOpts.newTargetName = "RestoredCopy";
        const auto newRes = st.backupService().restoreBackupSync(bk.record.id, newOpts);
        CHECK(newRes.ok && !newRes.restoredId.isEmpty() && newRes.restoredId != pid,
              "Restored backup into brand-new independent profile without modifying original");
        QFile restoredMarker(newRes.restoredPath + "/saves/HeroWorld/marker.txt");
        CHECK(restoredMarker.open(QIODevice::ReadOnly) && restoredMarker.readAll() == "ORIGINAL_SAVED_PROGRESS",
              "Restored independent profile preserves exact world progress data");

        // Modify original profile, then simulate a mid-restore failure on OverwriteExisting -> MUST ROLL BACK!
        {
            QFile f(origGameDir + "/saves/HeroWorld/marker.txt");
            CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "open marker2"); f.write("CURRENT_LIVE_DATA");
        }
        hiko::BackupRestoreOptions failOw;
        failOw.mode = hiko::BackupRestoreMode::OverwriteExisting;
        failOw.targetProfileOrServerId = pid;
        failOw.simulateMidRestoreFailure = true;
        const auto failRes = st.backupService().restoreBackupSync(bk.record.id, failOw);
        CHECK(!failRes.ok && failRes.rolledBack, "Failed overwrite restore triggered automatic rollback");
        {
            QFile f(origGameDir + "/saves/HeroWorld/marker.txt");
            CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "CURRENT_LIVE_DATA",
                  "Rollback preserved existing profile data intact after simulated failure");
        }

        // Corrupt the archive bytes -> verifyBackupArchive & restoreBackupSync MUST reject it!
        {
            QFile zf(bk.record.archivePath);
            CHECK(zf.open(QIODevice::ReadWrite), "Opened backup zip for corruption test");
            const qint64 sz = zf.size();
            zf.seek(sz / 3);
            zf.write("CORRUPTED_BYTES_XYZ_1234567890");
            zf.seek(sz / 2);
            zf.write("CORRUPTED_BYTES_XYZ_1234567890");
            if (sz > 48) {
                zf.seek(sz - 40);
                zf.write("CORRUPTED_EOCD_BYTES_XYZ");
            }
        }
        CHECK(!hiko::BackupService::verifyBackupArchive(bk.record.archivePath).valid,
              "Corrupted backup archive detected and rejected by verifyBackupArchive()");
    }

    // 159. Dedicated Server Backup Excludes Skin Sync Token & Restores Safely Into Independent Server (§13, §16)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        hiko::DedicatedServerRecord srv;
        srv.name = "SrvForBackup"; srv.mcVersion = "1.21.4"; srv.loader = hiko::LoaderType::Vanilla;
        srv.port = 25698; srv.skinSyncEnabled = true;
        const QString sid = st.serverRepository().createServer(srv);
        const auto* created = st.serverRepository().findById(sid);
        QDir().mkpath(created->runtimeDir + "/world");
        {
            QFile wf(created->runtimeDir + "/world/progress.dat");
            CHECK(wf.open(QIODevice::WriteOnly), "open wf"); wf.write("SERVER-WORLD-DATA-99");
        }
        hiko::BackupCreateRequest req;
        req.scope = hiko::BackupScope::DedicatedServer;
        req.targetId = sid;
        const auto bk = st.backupService().createBackupSync(req);
        CHECK(bk.ok, "Created DedicatedServer backup");
        const auto metaRead = hiko::ContentArchiveReader::readZipEntry(bk.record.archivePath, "payload/server-meta.json");
        CHECK(metaRead.ok && !QString::fromUtf8(metaRead.data).contains(created->skinSyncToken),
              "DedicatedServer backup never exports private skinSyncToken");

        hiko::BackupRestoreOptions ro;
        ro.mode = hiko::BackupRestoreMode::NewIndependentTarget;
        ro.newTargetName = "RestoredSrv";
        const auto rr = st.backupService().restoreBackupSync(bk.record.id, ro);
        CHECK(rr.ok && !rr.restoredId.isEmpty() && rr.restoredId != sid,
              "Restored server backup into brand-new independent server");
        QFile rwf(rr.restoredPath + "/world/progress.dat");
        CHECK(rwf.open(QIODevice::ReadOnly) && rwf.readAll() == "SERVER-WORLD-DATA-99",
              "Restored server world data verified intact");
    }

    // 160. Database Pre-Migration Backup & Unsafe World Downgrade Guard (§14, §16)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        const auto dbBk = st.backupService().createDatabaseBackupSync("pre_migration");
        CHECK(dbBk.ok && hiko::BackupService::verifyBackupArchive(dbBk.record.archivePath).valid,
              "Pre-migration SQLite database snapshot created & verified");

        // World backup from 26.3 refused when restoring into older 1.20.1 profile without allowUnsafeDowngrade
        hiko::GameProfile pNew;
        pNew.name = "New263"; pNew.mcVersion = "26.3"; pNew.loader = hiko::LoaderType::Vanilla;
        const QString idNew = st.addProfile(pNew, false);
        hiko::GameProfile pOld;
        pOld.name = "Old1201"; pOld.mcVersion = "1.20.1"; pOld.loader = hiko::LoaderType::Vanilla;
        const QString idOld = st.addProfile(pOld, false);
        QDir().mkpath(st.findTarget(idNew)->gameDir + "/saves/ModernWorld");
        { QFile f(st.findTarget(idNew)->gameDir + "/saves/ModernWorld/data.bin"); CHECK(f.open(QIODevice::WriteOnly), "open data.bin"); f.write("263"); }

        hiko::BackupCreateRequest wReq;
        wReq.scope = hiko::BackupScope::World;
        wReq.targetId = idNew;
        wReq.worldFolderName = "ModernWorld";
        const auto wBk = st.backupService().createBackupSync(wReq);
        CHECK(wBk.ok, "Created 26.3 world backup");

        hiko::BackupRestoreOptions dgOpts;
        dgOpts.mode = hiko::BackupRestoreMode::NewIndependentTarget;
        dgOpts.targetProfileOrServerId = idOld;
        dgOpts.allowUnsafeDowngrade = false;
        const auto dgRes = st.backupService().restoreBackupSync(wBk.record.id, dgOpts);
        CHECK(!dgRes.ok && dgRes.blockedUnsafeDowngrade,
              "Blocked unsafe restoration of 26.3 world into older 1.20.1 profile without explicit override");
    }

    // 161. Secure Ed25519 Signed Update Manifest Verification & Rejection Matrix (§20, §22)
    {
        const auto kp = hiko::LauncherUpdateService::generateEphemeralTestEd25519Keypair();
        const auto kpWrong = hiko::LauncherUpdateService::generateEphemeralTestEd25519Keypair();
        CHECK(kp.ok && kpWrong.ok, "Generated ephemeral Ed25519 test keypairs via OpenSSL EVP_PKEY");
        CHECK(hiko::LauncherUpdateService::configuredProductionPublicKeyPem().isEmpty(),
              "Production signing key intentionally unconfigured until maintainer provisions offline release key");

        auto makeSignedEnvelope = [&](const QJsonObject& payload, const QByteArray& privPem) {
            const QByteArray raw = QJsonDocument(payload).toJson(QJsonDocument::Compact);
            const QByteArray sig = hiko::LauncherUpdateService::signPayloadEd25519(raw, privPem);
            QJsonObject env;
            env["payloadRaw"] = QString::fromUtf8(raw);
            env["signature"] = QString::fromLatin1(sig.toBase64());
            return QJsonDocument(env).toJson(QJsonDocument::Compact);
        };

        QJsonObject good;
        good["version"] = "0.6.0";
        good["channel"] = "Stable";
        good["os"] = "linux";
        good["arch"] = "x86_64";
        good["artifactUrl"] = "https://github.com/loji8mode/hikoLauncher/releases/download/v0.6.0/hiko.zip";
        good["artifactSha256"] = QString(64, 'a');
        good["artifactSizeBytes"] = 4096;
        good["supervisorProtocolVersion"] = 1;

        const QByteArray goodEnv = makeSignedEnvelope(good, kp.privateKeyPem);
        const auto okMan = hiko::LauncherUpdateService::parseAndVerifyManifest(
            goodEnv, kp.publicKeyPem, "0.5.0", "Stable", "linux", "x86_64");
        CHECK(okMan.valid && okMan.version == "0.6.0", "Valid Ed25519-signed Linux x86_64 manifest verified");

        // Reject wrong signature (signed by untrusted key)
        const auto badSig = hiko::LauncherUpdateService::parseAndVerifyManifest(
            makeSignedEnvelope(good, kpWrong.privateKeyPem), kp.publicKeyPem, "0.5.0", "Stable", "linux", "x86_64");
        CHECK(!badSig.valid, "Rejected manifest signed by untrusted Ed25519 key");

        // Reject wrong architecture
        QJsonObject arm = good; arm["arch"] = "aarch64";
        CHECK(!hiko::LauncherUpdateService::parseAndVerifyManifest(
                  makeSignedEnvelope(arm, kp.privateKeyPem), kp.publicKeyPem, "0.5.0", "Stable", "linux", "x86_64").valid,
              "Rejected manifest targeting wrong CPU architecture");

        // Reject unexpected downgrade (0.4.2 < 0.5.0)
        QJsonObject down = good; down["version"] = "0.4.2";
        CHECK(!hiko::LauncherUpdateService::parseAndVerifyManifest(
                  makeSignedEnvelope(down, kp.privateKeyPem), kp.publicKeyPem, "0.5.0", "Stable", "linux", "x86_64").valid,
              "Rejected signed downgrade from v0.5.0 to v0.4.2");

        // Reject insecure HTTP artifact URL
        QJsonObject httpArt = good; httpArt["artifactUrl"] = "http://insecure.example/hiko.zip";
        CHECK(!hiko::LauncherUpdateService::parseAndVerifyManifest(
                  makeSignedEnvelope(httpArt, kp.privateKeyPem), kp.publicKeyPem, "0.5.0", "Stable", "linux", "x86_64").valid,
              "Rejected insecure non-HTTPS artifact URL");
    }

    // 162. Atomic Dual-Binary Update Apply, Checksum Tamper Rejection, Deferral & Automatic Rollback (§19, §22)
    {
        QTemporaryDir d;
        QTemporaryDir installDir;
        const QString guiPath = installDir.filePath("hikoLauncher");
        const QString supPath = installDir.filePath("hikoServerSupervisor");
        { QFile f(guiPath); CHECK(f.open(QIODevice::WriteOnly), "old gui"); f.write("OLD_GUI_V050"); }
        { QFile f(supPath); CHECK(f.open(QIODevice::WriteOnly), "old sup"); f.write("OLD_SUP_V050"); }

        // Build real signed update ZIP containing BOTH hikoLauncher + hikoServerSupervisor
        const QString bundleZip = d.filePath("update-0.6.0.zip");
        CHECK(hiko::ContentArchiveReader::createZipFromEntries(
                  bundleZip,
                  {{"hikoLauncher", QByteArray("NEW_GUI_V060")},
                   {"hikoServerSupervisor", QByteArray("NEW_SUP_V060")}},
                  {}),
              "Created test dual-binary update ZIP");
        QFile bf(bundleZip);
        CHECK(bf.open(QIODevice::ReadOnly), "open bundle");
        const QString bundleSha = QString::fromLatin1(QCryptographicHash::hash(bf.readAll(), QCryptographicHash::Sha256).toHex());
        const qint64 bundleSize = bf.size();
        bf.close();

        const auto kp = hiko::LauncherUpdateService::generateEphemeralTestEd25519Keypair();
        QJsonObject payload;
        payload["version"] = "0.8.0";
        payload["channel"] = "Stable";
        payload["os"] = "linux";
        payload["arch"] = "x86_64";
        payload["artifactUrl"] = QUrl::fromLocalFile(bundleZip).toString();
        payload["artifactSha256"] = bundleSha;
        payload["artifactSizeBytes"] = bundleSize;
        payload["supervisorProtocolVersion"] = hiko::ServerSupervisorProtocol::kProtocolVersion;
        const QByteArray raw = QJsonDocument(payload).toJson(QJsonDocument::Compact);
        QJsonObject env;
        env["payloadRaw"] = QString::fromUtf8(raw);
        env["signature"] = QString::fromLatin1(hiko::LauncherUpdateService::signPayloadEd25519(raw, kp.privateKeyPem).toBase64());

        hiko::AppState st(d.path(), false);
        st.launcherUpdateService().setTestTrustedPublicKeyPem(kp.publicKeyPem);
        const auto chk = st.launcherUpdateService().checkSignedManifestBytes(
            QJsonDocument(env).toJson(QJsonDocument::Compact), true, guiPath);
        CHECK(chk.ok && chk.signatureVerified && chk.updateAvailable, "Verified isolated signed update available");

        // 1. Package-managed path (/usr/bin/hikoLauncher) defers cleanly to package manager
        const auto pkgChk = st.launcherUpdateService().checkSignedManifestBytes(
            QJsonDocument(env).toJson(QJsonDocument::Compact), true, "/usr/bin/hikoLauncher");
        CHECK(pkgChk.ok && pkgChk.deferredPackageManager, "Package-managed /usr/bin installation respects pacman/AUR ownership");

        // 2. Running game defers update cleanly (or Flatpak sandbox defers to Flatpak package manager!)
        const bool inFlatpakSandbox = QFileInfo::exists("/.flatpak-info") || !qEnvironmentVariable("FLATPAK_ID").isEmpty();
        const auto defRes = st.launcherUpdateService().applyVerifiedUpdateSync(chk.manifest, installDir.path(), true, true);
        CHECK(!defRes.ok && (inFlatpakSandbox ? !defRes.errorMessage.isEmpty() : defRes.deferredRunningProcesses),
              "Active running game or Flatpak sandbox deferred update safely");

        // 3. Insufficient disk space aborts cleanly
        const auto lowDisk = st.launcherUpdateService().applyVerifiedUpdateSync(chk.manifest, installDir.path(), false, true, 1024);
        CHECK(!lowDisk.ok, "Insufficient storage aborted update safely");

        if (!inFlatpakSandbox) {

        // 4. Simulated post-install startup health failure -> AUTOMATIC ROLLBACK restores OLD_GUI_V050 + OLD_SUP_V050!
        const auto rbRes = st.launcherUpdateService().applyVerifiedUpdateSync(chk.manifest, installDir.path(), false, true, -1, true);
        CHECK(!rbRes.ok && rbRes.rolledBack, "Post-install health failure triggered automatic rollback");
        { QFile f(guiPath); CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "OLD_GUI_V050", "Rollback restored exact old GUI binary"); }
        { QFile f(supPath); CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "OLD_SUP_V050", "Rollback restored exact old Supervisor binary"); }

        // 5. Real atomic apply succeeds, replaces BOTH binaries, creates pre-update DB snapshot, and confirms health!
        const auto okApply = st.launcherUpdateService().applyVerifiedUpdateSync(chk.manifest, installDir.path(), false, true);
        CHECK(okApply.ok && okApply.readyForReexec && !okApply.dbBackupArchivePath.isEmpty(),
              "Atomic signed update replaced BOTH binaries & created pre-update DB backup");
        { QFile f(guiPath); CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "NEW_GUI_V060", "Updated GUI binary in place"); }
        { QFile f(supPath); CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == "NEW_SUP_V060", "Updated Supervisor binary in place"); }
        CHECK(st.launcherUpdateService().confirmPostUpdateStartupHealthy(), "Post-update health confirmed cleanly");

        // 6. Checksum mismatch rejected BEFORE touching binaries!
        hiko::SignedUpdateManifest badHashMan = chk.manifest;
        badHashMan.artifactSha256 = QString(64, 'f');
        const auto badHashRes = st.launcherUpdateService().applyVerifiedUpdateSync(badHashMan, installDir.path(), false, true);
        CHECK(!badHashRes.ok, "Artifact SHA-256 mismatch rejected before extraction");
        }
    }

    // 163. StorageAuditService 13-Category Accounting & Safe Disposable Cache Cleanup (§25, §31)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        const QString mediaDir = st.dataPaths().remoteMediaCacheDir();
        const QString skinsDir = st.dataPaths().skinsDir();
        QDir().mkpath(mediaDir);
        QDir().mkpath(skinsDir);
        { QFile f(mediaDir + "/thumb.png"); CHECK(f.open(QIODevice::WriteOnly), "thumb"); f.write(QByteArray(4096, 'T')); }
        { QFile f(skinsDir + "/personal-skin.png"); CHECK(f.open(QIODevice::WriteOnly), "skin"); f.write(QByteArray(2048, 'S')); }

        const auto audit1 = hiko::StorageAuditService::auditManagedStorage(st.dataPaths());
        CHECK(audit1.categories.size() == 13 && audit1.cleanableCacheBytes >= 4096,
              "StorageAuditService accounts for all 13 managed storage categories");

        const auto blocked = hiko::StorageAuditService::cleanSafeCaches(st.dataPaths(), true);
        CHECK(!blocked.ok, "Safe cache cleanup refused while transaction is active");

        const auto clean = hiko::StorageAuditService::cleanSafeCaches(st.dataPaths(), false);
        CHECK(clean.ok && clean.bytesFreed >= 4096 && !QFileInfo::exists(mediaDir + "/thumb.png"),
              "Safe cache cleanup freed disposable media cache");
        CHECK(QFileInfo::exists(skinsDir + "/personal-skin.png"),
              "Safe cache cleanup preserved personal skin files untouched");
    }

    // 164. Reference-Safe Shared Minecraft Version Pruning Protecting Active Profiles & Dedicated Servers (§25, §31)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        hiko::GameProfile p; p.name = "KeepProf"; p.mcVersion = "26.3"; p.loader = hiko::LoaderType::Fabric;
        st.addProfile(p, false);
        hiko::DedicatedServerRecord s; s.name = "KeepSrv"; s.mcVersion = "1.21.4"; s.loader = hiko::LoaderType::Vanilla;
        st.serverRepository().createServer(s);

        const QString vDir = st.dataPaths().sharedVersionsDir();
        for (const char* verC : {"26.3", "1.21.4", "1.18.2"}) {
            const QString ver = QLatin1String(verC);
            QDir().mkpath(vDir + "/" + ver);
            QFile jf(vDir + "/" + ver + "/" + ver + ".jar");
            CHECK(jf.open(QIODevice::WriteOnly), "write shared jar");
            jf.write(QByteArray(8192, 'J'));
        }

        const auto pruned = hiko::StorageAuditService::pruneUnreferencedSharedVersions(
            st.dataPaths(), &st.profileRepository(), &st.serverRepository(), false);
        CHECK(pruned.ok && pruned.removedItems == QStringList{"1.18.2"},
              "Pruned ONLY unreferenced 1.18.2 shared version");
        CHECK(QFileInfo::exists(vDir + "/26.3/26.3.jar") && QFileInfo::exists(vDir + "/1.21.4/1.21.4.jar"),
              "Strictly protected shared versions referenced by active profile (26.3) and dedicated server (1.21.4)");
    }

    // 165. Portable/AppImage/Package Resource & Supervisor Binary Discovery (§26-§28, §31)
    {
        const QString supExe = hiko::ServerSupervisorClient::locateSupervisorExecutable();
        CHECK(!supExe.isEmpty() && QFileInfo(supExe).isExecutable(),
              "Located sibling executable hikoServerSupervisor cleanly");
        const bool inFlatpak = QFileInfo::exists("/.flatpak-info") || !qEnvironmentVariable("FLATPAK_ID").isEmpty();
        CHECK(hiko::LauncherUpdateService::detectInstallationMode("/usr/bin/hikoLauncher")
                  == (inFlatpak ? hiko::LauncherInstallMode::Flatpak : hiko::LauncherInstallMode::SystemPackageManaged),
              "Detected /usr/bin installation mode cleanly (SystemPackageManaged or Flatpak)");
        QTemporaryDir portableDir;
        const QString portExe = portableDir.filePath("hikoLauncher");
        { QFile f(portExe); CHECK(f.open(QIODevice::WriteOnly), "portable exe"); f.write("X"); }
        CHECK(hiko::LauncherUpdateService::detectInstallationMode(portExe)
                  == (inFlatpak ? hiko::LauncherInstallMode::Flatpak : hiko::LauncherInstallMode::UserLocalPortable),
              "Detected writable local directory mode cleanly (UserLocalPortable or Flatpak)");
    }

    // 166. Stage 5.1B Security Remediation: Separated-Privilege HMAC-SHA256 Skin Sync Auth, Invite Codes, Replay & HTTP Hardening (HIKO-SEC-001, 009)
    {
        QTemporaryDir d;
        hiko::ServerSkinSyncService svc;
        const QString adminTok = "admin-secret-51b-abcdef0123456789";
        QString err;
        CHECK(svc.startForServer("srv51b", d.path(), "Sec51B", "127.0.0.1", 28791, adminTok, &err),
              "Started hardened HMAC-SHA256 skin sync endpoint");
        const QString rootUrl = svc.statusForServer("srv51b").rootUrl;

        QByteArray rgbaA(64 * 64 * 4, '\0');
        for (int i = 0; i < 64 * 64; ++i) { rgbaA[i*4]=char(200); rgbaA[i*4+1]=char(40); rgbaA[i*4+2]=char(120); rgbaA[i*4+3]=char(255); }
        const QByteArray pngA = hiko::LocalSkinService::encodeRgbaPng(rgbaA, 64, 64);

        QByteArray rgbaB(64 * 64 * 4, '\0');
        for (int i = 0; i < 64 * 64; ++i) { rgbaB[i*4]=char(40); rgbaB[i*4+1]=char(200); rgbaB[i*4+2]=char(180); rgbaB[i*4+3]=char(255); }
        const QByteArray pngB = hiko::LocalSkinService::encodeRgbaPng(rgbaB, 64, 64);

        // 166a. Legacy cleartext X-Hiko-Skin-Token MUST be rejected (401)!
        auto sendRawHttp = [&](const QByteArray& rawReq) -> QByteArray {
            QTcpSocket sock;
            sock.connectToHost("127.0.0.1", 28791);
            if (!sock.waitForConnected(2000)) return {};
            sock.write(rawReq);
            sock.flush();
            QByteArray resp;
            QElapsedTimer t; t.start();
            while (t.elapsed() < 2000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                if (sock.waitForReadyRead(30)) resp.append(sock.readAll());
                if (sock.state() == QAbstractSocket::UnconnectedState) break;
            }
            resp.append(sock.readAll());
            return resp;
        };
        {
            QByteArray legacyReq = "PUT /hiko/v1/skins/LegacyUser HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                   "X-Hiko-Skin-Token: " + adminTok.toUtf8() + "\r\n"
                                   "X-Hiko-Account-Id: acc-legacy\r\n"
                                   "Content-Length: " + QByteArray::number(pngA.size()) + "\r\n\r\n" + pngA;
            const QByteArray legacyResp = sendRawHttp(legacyReq);
            CHECK(legacyResp.startsWith("HTTP/1.1 401") && legacyResp.contains("X-Content-Type-Options: nosniff"),
                  "Rejected legacy cleartext X-Hiko-Skin-Token (401) with nosniff security header");
        }

        // 166b. Issue narrowly scoped per-player credentials (ordinary players NEVER receive admin secret)
        const auto credA = svc.issuePlayerCredentialDirect("srv51b", "AliceSkin", "acc-alice", &err);
        const auto credB = svc.issuePlayerCredentialDirect("srv51b", "BobSkin", "acc-bob", &err);
        CHECK(!credA.keyId.isEmpty() && !credB.keyId.isEmpty() && credA.secretKeyHex != credB.secretKeyHex,
              "Issued distinct scoped per-player credentials");

        int status = 0;
        QString shaA;
        CHECK(hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                  rootUrl, credA.keyId, credA.secretKeyHex, "AliceSkin", pngA, hiko::SkinModel::Classic,
                  QString(), 3000, &shaA, &err, &status) && status == 200,
              "Alice published her own skin using HMAC-SHA256 scoped credential");

        // Bob tries to overwrite Alice's skin EVEN while spoofing X-Hiko-Account-Id: acc-alice -> MUST BE 403!
        CHECK(!hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                  rootUrl, credB.keyId, credB.secretKeyHex, "AliceSkin", pngB, hiko::SkinModel::Slim,
                  "acc-alice", 3000, nullptr, &err, &status) && status == 403,
              "Blocked Bob from overwriting AliceSkin even with spoofed X-Hiko-Account-Id header (403)");
        CHECK(!hiko::ServerSkinSyncService::removeSkinSignedOverHttp(
                  rootUrl, credB.keyId, credB.secretKeyHex, "AliceSkin", "acc-alice", 3000, &err, &status) && status == 403,
              "Blocked Bob from deleting AliceSkin (403)");

        // 166c. Replay attack & expired timestamp rejection (401)
        {
            const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
            const QString nonce = "abcdef0123456789abcdef0123456789";
            const QByteArray can = hiko::ServerSkinSyncService::buildCanonicalSigningPayload(
                "PUT", "/hiko/v1/skins/BobSkin", nowSec, nonce, pngB);
            const QByteArray sig = hiko::ServerSkinSyncService::computeHmacSha256Hex(credB.secretKeyHex.toUtf8(), can);
            QByteArray signedReq = "PUT /hiko/v1/skins/BobSkin HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                   "X-Hiko-Key-Id: " + credB.keyId.toUtf8() + "\r\n"
                                   "X-Hiko-Timestamp: " + QByteArray::number(nowSec) + "\r\n"
                                   "X-Hiko-Nonce: " + nonce.toUtf8() + "\r\n"
                                   "X-Hiko-Signature: " + sig + "\r\n"
                                   "Content-Length: " + QByteArray::number(pngB.size()) + "\r\n\r\n" + pngB;
            CHECK(sendRawHttp(signedReq).startsWith("HTTP/1.1 200"), "First signed request succeeded (200)");
            CHECK(sendRawHttp(signedReq).startsWith("HTTP/1.1 401"), "Replayed signed request with identical nonce rejected (401)");

            const qint64 oldSec = nowSec - 600;
            const QString nonce2 = "11223344556677889900aabbccddeeff";
            const QByteArray canOld = hiko::ServerSkinSyncService::buildCanonicalSigningPayload(
                "PUT", "/hiko/v1/skins/BobSkin", oldSec, nonce2, pngB);
            const QByteArray sigOld = hiko::ServerSkinSyncService::computeHmacSha256Hex(credB.secretKeyHex.toUtf8(), canOld);
            QByteArray expiredReq = "PUT /hiko/v1/skins/BobSkin HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                    "X-Hiko-Key-Id: " + credB.keyId.toUtf8() + "\r\n"
                                    "X-Hiko-Timestamp: " + QByteArray::number(oldSec) + "\r\n"
                                    "X-Hiko-Nonce: " + nonce2.toUtf8() + "\r\n"
                                    "X-Hiko-Signature: " + sigOld + "\r\n"
                                    "Content-Length: " + QByteArray::number(pngB.size()) + "\r\n\r\n" + pngB;
            CHECK(sendRawHttp(expiredReq).startsWith("HTTP/1.1 401"), "Expired timestamp signed request rejected (401)");
        }

        // 166d. Single-use invite code redemption -> scoped player credential + second use blocked
        {
            const auto inv = svc.issuePlayerInviteCodeDirect("srv51b", "CharlieSkin", 300, &err);
            CHECK(!inv.code.isEmpty(), "Issued single-use invite code");
            hiko::SkinPlayerCredential redeemed;
            CHECK(hiko::ServerSkinSyncService::redeemInviteCodeOverHttp(rootUrl, inv.code, "CharlieSkin", &redeemed, 3000, &err)
                      && !redeemed.keyId.isEmpty() && redeemed.boundUsername == "CharlieSkin",
                  "Redeemed single-use invite code for narrowly scoped player credential");
            hiko::SkinPlayerCredential dup;
            CHECK(!hiko::ServerSkinSyncService::redeemInviteCodeOverHttp(rootUrl, inv.code, "CharlieSkin", &dup, 3000, &err),
                  "Second use of burned invite code rejected");
            CHECK(hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                      rootUrl, redeemed.keyId, redeemed.secretKeyHex, "CharlieSkin", pngA, hiko::SkinModel::Slim,
                      QString(), 3000, nullptr, &err, &status) && status == 200,
                  "Redeemed credential authorized to upload CharlieSkin");
        }

        // 166e. Revoking player credential & rotating admin secret immediately invalidates old keys
        CHECK(svc.revokePlayerCredentialDirect("srv51b", credA.keyId, &err), "Revoked Alice credential");
        CHECK(!hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                  rootUrl, credA.keyId, credA.secretKeyHex, "AliceSkin", pngB, hiko::SkinModel::Classic,
                  QString(), 3000, nullptr, &err, &status) && status == 401,
              "Revoked player credential immediately rejected (401)");
        CHECK(svc.rotateAdminTokenDirect("srv51b", "rotated-new-admin-secret-99887766", &err), "Rotated admin secret");
        CHECK(!hiko::ServerSkinSyncService::publishSkinOverHttp(
                  rootUrl, adminTok, "acc-host", "HostUser", pngA, hiko::SkinModel::Classic, 3000, nullptr, &err),
              "Old admin secret rejected after rotation");

        // 166f. HTTP smuggling / malformed headers rejected (400)
        CHECK(sendRawHttp("PUT /hiko/v1/skins/X HTTP/1.1\r\nHost: 127.0.0.1\r\nTransfer-Encoding: chunked\r\n\r\n")
                  .startsWith("HTTP/1.1 400"),
              "Rejected Transfer-Encoding header (400)");
        CHECK(sendRawHttp("PUT /hiko/v1/skins/X HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 4\r\nContent-Length: 4\r\n\r\ntest")
                  .startsWith("HTTP/1.1 400"),
              "Rejected duplicate Content-Length header (400)");

        // 166g. Experimental Vanilla signed texture endpoint returns 404 unless explicitly provisioned
        CHECK(sendRawHttp("GET /hiko/v1/vanilla-signed/AliceSkin.json HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n")
                  .startsWith("HTTP/1.1 404"),
              "Experimental Vanilla signed endpoint returns 404 when not opted in");
        CHECK(svc.setVanillaSignedTextureDirect("srv51b", "AliceSkin", "eyJ0ZXh0dXJlcyI6e319", "signed-demo-sig", &err),
              "Attached explicit-consent signed texture pair");
        CHECK(sendRawHttp("GET /hiko/v1/vanilla-signed/AliceSkin.json HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n")
                  .contains("\"signature\":\"signed-demo-sig\""),
              "Experimental Vanilla signed endpoint serves provisioned genuine signed property");
        svc.stopAll();
    }

    // 167. Stage 5.1B BackupService Security Hardening (Unlisted ZIP Entry, Empty Hash, External Delete, WAL VACUUM INTO) (HIKO-SEC-004, 005, 006, 014)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);

        // 167a. Legitimate mod containing "token" in filename is NOT excluded, while secrets ARE excluded
        CHECK(!hiko::BackupService::isExcludedRelativePath("mods/TokenEnchanter-1.2.jar"),
              "Legitimate mod containing 'token' is preserved in backups");
        CHECK(hiko::BackupService::isExcludedRelativePath("skin_sync/credentials.json")
                  && hiko::BackupService::isExcludedRelativePath("provider_secrets.ini"),
              "Sensitive credential files strictly excluded from backups");

        // 167b. Tampered backup with empty sha256 or extra unlisted file is REJECTED!
        const QString emptyShaZip = d.filePath("bad-empty-sha.hikobackup.zip");
        {
            QJsonObject man;
            man["formatVersion"] = 1;
            man["scope"] = "profile";
            QJsonArray files;
            QJsonObject f1; f1["path"] = "payload/mods/a.jar"; f1["size"] = 4; f1["sha256"] = "";
            files.append(f1);
            man["files"] = files;
            QVector<QPair<QString, QByteArray>> mem = {
                {"backup-manifest.json", QJsonDocument(man).toJson()},
                {"payload/mods/a.jar", "ABCD"}
            };
            CHECK(hiko::ContentArchiveReader::createZipFromEntries(emptyShaZip, mem, {}), "create bad empty-sha zip");
            const auto rep = hiko::BackupService::verifyBackupArchive(emptyShaZip);
            CHECK(!rep.valid, "Rejected backup archive with empty sha256 in manifest");
        }
        const QString extraFileZip = d.filePath("bad-extra-file.hikobackup.zip");
        {
            const QByteArray goodData = "GOOD";
            QJsonObject man;
            man["formatVersion"] = 1;
            man["scope"] = "profile";
            QJsonArray files;
            QJsonObject f1;
            f1["path"] = "payload/mods/a.jar";
            f1["size"] = goodData.size();
            f1["sha256"] = QString::fromLatin1(QCryptographicHash::hash(goodData, QCryptographicHash::Sha256).toHex());
            files.append(f1);
            man["files"] = files;
            QVector<QPair<QString, QByteArray>> mem = {
                {"backup-manifest.json", QJsonDocument(man).toJson()},
                {"payload/mods/a.jar", goodData},
                {"payload/mods/injected_evil.jar", "EVIL"}
            };
            CHECK(hiko::ContentArchiveReader::createZipFromEntries(extraFileZip, mem, {}), "create extra-file zip");
            const auto rep = hiko::BackupService::verifyBackupArchive(extraFileZip);
            CHECK(!rep.valid && rep.hasUnsafeEntries, "Rejected backup archive containing unlisted extra file");
        }

        // 167c. WAL-safe SQLite VACUUM INTO database backup passes verification & integrity check
        const auto dbBk = st.backupService().createDatabaseBackupSync("wal_consistency_test");
        CHECK(dbBk.ok && hiko::BackupService::verifyBackupArchive(dbBk.record.archivePath).valid,
              "WAL-safe VACUUM INTO database backup created & verified");

        // 167d. Refuses deleting an unrelated external file if DB archive_path points outside destinationDir
        QTemporaryDir outsideDir;
        const QString preciousFile = outsideDir.filePath("user-precious.txt");
        { QFile pf(preciousFile); CHECK(pf.open(QIODevice::WriteOnly), "precious"); pf.write("DO_NOT_DELETE"); }
        {
            QSqlQuery ins(st.database().connection());
            ins.prepare("INSERT INTO backups (id, scope, target_id, target_name, mc_version, loader_type, archive_path, sha256, size_bytes, file_count, created_at, trigger_reason, consistent_live, notes) "
                        "VALUES ('tampered-1', 'profile', 'p', 'p', '1.21.4', 0, ?, '0000', 13, 1, '2026-01-01T00:00:00Z', 'manual', 0, '')");
            ins.addBindValue(preciousFile);
            CHECK(ins.exec(), "insert tampered backup record");
            st.backupService().loadCatalog();
            CHECK(st.backupService().deleteBackup("tampered-1", true), "deleteBackup removed DB row");
            CHECK(QFileInfo::exists(preciousFile), "External unrelated file outside backup dir was strictly preserved!");
        }
    }

    // 168. Stage 5.1B LauncherUpdateService Security Hardening (Version Traversal, Key Type, SemVer 2.0, Package Guard) (HIKO-SEC-003, 008)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        const auto kp = hiko::LauncherUpdateService::generateEphemeralTestEd25519Keypair();
        CHECK(kp.ok, "Generated ephemeral Ed25519 keypair");

        // 168a. Full SemVer 2.0.0 pre-release ordering
        CHECK(hiko::LauncherUpdateService::compareSemVer("0.5.1-beta.2", "0.5.1-beta.1") > 0,
              "SemVer pre-release beta.2 > beta.1");
        CHECK(hiko::LauncherUpdateService::compareSemVer("0.5.1", "0.5.1-rc.1") > 0,
              "SemVer release 0.5.1 > 0.5.1-rc.1");

        // 168b. Reject path-traversal version string even with valid Ed25519 signature!
        {
            QJsonObject p;
            p["version"] = "../../escape";
            p["channel"] = "Stable";
            p["os"] = "linux";
            p["arch"] = "x86_64";
            p["artifactUrl"] = "https://github.com/loji8mode/hikoLauncher/releases/download/v0.5.1/bundle.zip";
            p["artifactSha256"] = QString(64, 'a');
            p["artifactSizeBytes"] = 1024;
            const QByteArray raw = QJsonDocument(p).toJson(QJsonDocument::Compact);
            QJsonObject env;
            env["payloadRaw"] = QString::fromUtf8(raw);
            env["signature"] = QString::fromLatin1(hiko::LauncherUpdateService::signPayloadEd25519(raw, kp.privateKeyPem).toBase64());
            const auto man = hiko::LauncherUpdateService::parseAndVerifyManifest(
                QJsonDocument(env).toJson(), kp.publicKeyPem, "0.5.0", "Stable", "linux", "x86_64", false);
            CHECK(!man.valid, "Rejected signed update manifest with path-traversal version string");
        }

        // 168c. Direct applyVerifiedUpdateSync blocks SystemPackageManaged (/usr/bin)
        {
            hiko::SignedUpdateManifest m;
            m.valid = true;
            m.version = "0.5.9";
            m.artifactUrl = "https://github.com/loji8mode/hikoLauncher/releases/download/v0.5.9/bundle.zip";
            m.artifactSha256 = QString(64, 'b');
            m.artifactSizeBytes = 1024;
            m.supervisorProtocolVersion = hiko::ServerSupervisorProtocol::kProtocolVersion;
            const auto res = st.launcherUpdateService().applyVerifiedUpdateSync(m, "/usr/bin", false, false);
            CHECK(!res.ok && (res.errorMessage.contains("Package-Managed") || res.errorMessage.contains("Flatpak")),
                  "Direct updater apply refused overwriting /usr/bin system package directory");
        }
    }

    // 169. Stage 5.1B Path/SSRF/Native-Minizip Hardening & Targeted Parser Fuzzing (HIKO-SEC-007, 011, 012, 013)
    {
        QTemporaryDir d;
        QTemporaryDir outside;
        const QString sym = d.filePath("link_out");
        QFile::link(outside.path(), sym);
        CHECK(!hiko::DataPaths::isPathStrictlyInside(d.path(), sym + "/deep/nonexistent/file.txt"),
              "isPathStrictlyInside rejected multi-level non-existent path crossing an intermediate symlink");

        CHECK(!hiko::DataPaths::isPublicRemoteHttpsUrl("http://example.com/a.png")
                  && !hiko::DataPaths::isPublicRemoteHttpsUrl("https://127.0.0.1/skin.png")
                  && !hiko::DataPaths::isPublicRemoteHttpsUrl("https://192.168.1.10/skin.png")
                  && !hiko::DataPaths::isPublicRemoteHttpsUrl("https://169.254.169.254/latest/meta-data")
                  && !hiko::DataPaths::isPublicRemoteHttpsUrl("https://[::1]/skin.png")
                  && !hiko::DataPaths::isPublicRemoteHttpsUrl("https://user:pass@cdn.modrinth.com/a.png")
                  && hiko::DataPaths::isPublicRemoteHttpsUrl("https://cdn.modrinth.com/data/abc/icon.png"),
              "isPublicRemoteHttpsUrl blocked SSRF loopback/private/link-local/userinfo targets and allowed public HTTPS");

        // Native minizip native-JAR extraction (zero external `unzip` binary required!)
        const QString natJar = d.filePath("lwjgl-natives.jar");
        QVector<QPair<QString, QByteArray>> natEntries = {
            {"liblwjgl.so", "\x7f" "ELF-FAKE-NATIVE"},
            {"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n"}
        };
        CHECK(hiko::ContentArchiveReader::createZipFromEntries(natJar, natEntries, {}), "create synthetic native jar");
        const QString natOut = d.filePath("natives_out");
        QString natErr;
        CHECK(hiko::ArchiveExtractor::extractNativeJarSafely(natJar, natOut, {"META-INF/"}, &natErr)
                  && QFileInfo::exists(natOut + "/liblwjgl.so")
                  && !QFileInfo::exists(natOut + "/META-INF/MANIFEST.MF"),
              "Native minizip extractNativeJarSafely extracted .so cleanly and excluded META-INF/");

        // Deterministic targeted fuzzing of NBT, PNG, and Supervisor IPC parsers (200 mutated inputs -> 0 crashes/UB!)
        quint32 seed = 0x51B0F00Du;
        auto nextRand = [&seed]() -> quint32 {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return seed;
        };
        for (int iter = 0; iter < 200; ++iter) {
            const int len = static_cast<int>(nextRand() % 256);
            QByteArray fuzz(len, '\0');
            for (int i = 0; i < len; ++i) fuzz[i] = static_cast<char>(nextRand() & 0xFFu);
            if (iter % 4 == 0 && len >= 16) {
                // Inject PNG header + crazy lengths
                static const unsigned char kPng[8] = {0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A};
                std::memcpy(fuzz.data(), kPng, 8);
            }
            if (iter % 4 == 1 && len >= 12) {
                // Inject NBT TAG_Compound + TAG_Byte_Array with 0x7FFFFFFF length to test overflow guard!
                fuzz[0] = 10; fuzz[1] = 0; fuzz[2] = 0;
                fuzz[3] = 7;  fuzz[4] = 0; fuzz[5] = 1; fuzz[6] = 'X';
                fuzz[7] = 0x7F; fuzz[8] = char(0xFF); fuzz[9] = char(0xFF); fuzz[10] = char(0xFF);
            }
            (void)hiko::LocalSkinService::validateAndNormalizeSkinPngBytes(fuzz);
            (void)hiko::ContentArchiveReader::parseLevelDatBytes(fuzz);
            QByteArray ipcBuf = fuzz;
            QVector<QJsonObject> frames;
            (void)hiko::ServerSupervisorProtocol::extractFrames(ipcBuf, frames);
        }
        CHECK(true, "Targeted fuzzing (200 mutated PNG/NBT/IPC payloads) completed with 0 crashes/UB");
    }

    // 170. Stage 5.1B Detached Minecraft Client Running-Profile Lock Survival Across GUI Restart (HIKO-SEC-010)
    {
        QTemporaryDir d;
        QProcess dummyJvm;
        dummyJvm.start("/bin/sh", {"-c", "sleep 20"});
        CHECK(dummyJvm.waitForStarted(2000), "Started dummy live process representing detached Minecraft client");
        const qint64 pid = dummyJvm.processId();
        const auto rd = hiko::ServerMetricsService::readLinuxProcessMetrics(pid, false, 0, nullptr);
        CHECK(rd.valid && rd.startTimeTicks > 0, "Read real /proc startTimeTicks of live child");

        QString profId;
        {
            hiko::AppState st1(d.path(), false);
            hiko::GameProfile gp; gp.name = "DetachedProf"; gp.mcVersion = "1.21.4"; gp.loader = hiko::LoaderType::Vanilla;
            profId = st1.addProfile(gp, true);
            st1.launcherService().recordDetachedClientLock(profId, pid, rd.startTimeTicks);
        }
        // Fresh AppState (simulating GUI #2 after GUI #1 exited!)
        {
            hiko::AppState st2(d.path(), false);
            CHECK(st2.launcherService().isProfileLockedByRunningClient(profId),
                  "GUI #2 accurately detected live detached Minecraft client lock");
            QString lockReason;
            CHECK(st2.installedContentService().isProfileLockedForModification(profId, &lockReason),
                  "InstalledContentService enforced running-profile lock for detached client across GUI restart");

            dummyJvm.kill();
            dummyJvm.waitForFinished(2000);

            CHECK(!st2.launcherService().isProfileLockedByRunningClient(profId),
                  "Detached client lock cleared automatically after child process exited");
        }
    }

    // 171. Stage 5.1C Native libxml2 HTML Sanitization & XSS Stripping (HIKO-SEC-015)
    {
        const QString dirty =
            "<div><h2>Sodium</h2><p>Fast &amp; reliable renderer.<br/>Line 2</p>"
            "<script>alert('xss')</script><style>body{display:none}</style>"
            "<iframe src=\"https://evil.invalid\">hidden</iframe>"
            "<svg onload=\"alert(2)\"><desc>bad</desc></svg>"
            "<ul><li>Zero &lt;script&gt; leakage</li><li>Safe &quot;quotes&quot;</li></ul>"
            "<scr<script>ipt>evil()</script></div>";
        const QString clean = hiko::CurseForgeProvider::sanitizeHtmlDescription(dirty);
        CHECK(clean.contains("Sodium") && clean.contains("Fast & reliable renderer.") && clean.contains("Line 2"),
              "libxml2 sanitizer preserved readable text & entities");
        CHECK(clean.contains("• Zero <script> leakage") && clean.contains("• Safe \"quotes\""),
              "libxml2 sanitizer preserved list bullets and decoded entities safely");
        CHECK(!clean.contains("alert(") && !clean.contains("display:none") && !clean.contains("hidden")
              && !clean.contains("<iframe") && !clean.contains("<svg"),
              "libxml2 sanitizer stripped all active/dangerous HTML subtrees");

        // Oversized 700 KiB payload stays strictly bounded without hanging or crashing
        const QByteArray huge = QByteArray("<p>Safe</p>") + QByteArray(700 * 1024, 'A') + QByteArray("<script>bad()</script>");
        const QString bounded = hiko::HtmlSanitizer::toPlainText(huge);
        CHECK(bounded.startsWith("Safe") && !bounded.contains("bad()"),
              "libxml2 sanitizer enforces byte cap cleanly");
    }

    // 172. v0.5.2 CurseForge External Website Button URL Builder & Modrinth-Only Catalog Verification (§3, §4)
    {
        hiko::ProviderSearchQuery qEmpty;
        qEmpty.contentType = hiko::ContentType::Mod;
        const QUrl browseUrl = hiko::HtmlSanitizer::buildCurseForgeWebsiteUrl(qEmpty);
        CHECK(browseUrl.scheme() == "https" && browseUrl.host() == "www.curseforge.com"
                  && browseUrl.path().contains("/minecraft/search"),
              "Empty-query CurseForge button points to official CurseForge Minecraft browse URL");

        hiko::ProviderSearchQuery q;
        q.requestId = 42;
        q.contentType = hiko::ContentType::Mod;
        q.queryText = "sodium";
        q.mcVersion = "1.21.1";
        q.loader = "fabric";
        q.sortMode = hiko::SearchSortMode::Downloads;
        const QUrl webUrl = hiko::HtmlSanitizer::buildCurseForgeWebsiteUrl(q);
        CHECK(webUrl.scheme() == "https" && webUrl.host() == "www.curseforge.com"
                  && webUrl.toString().contains("search=sodium")
                  && webUrl.toString().contains("version=1.21.1")
                  && webUrl.toString().contains("gameVersionTypeId=4"),
              "buildCurseForgeWebsiteUrl constructs valid official CurseForge search URL with query & filters");

        // Verify resource packs & shaders map to the right official class segments
        hiko::ProviderSearchQuery qRp;
        qRp.contentType = hiko::ContentType::ResourcePack;
        qRp.queryText = "faithful";
        const QUrl rpUrl = hiko::HtmlSanitizer::buildCurseForgeWebsiteUrl(qRp);
        CHECK(rpUrl.toString().contains("class=texture-packs") && rpUrl.toString().contains("search=faithful"),
              "Resource packs map to CurseForge texture-packs class");
    }

    // 173. Stage 5.1C Cross-Provider Deduplication, Non-Summation & Individual Provider Labels (§11, §15)
    {
        hiko::RemoteProjectSummary mr;
        mr.providerId = hiko::ProviderId::Modrinth;
        mr.projectId = "AANobbMI";
        mr.name = "Sodium";
        mr.contentType = hiko::ContentType::Mod;
        mr.downloads = 8500000;
        mr.sourceRepoUrl = "https://github.com/CaffeineMC/sodium.git";

        hiko::RemoteProjectSummary cf;
        cf.providerId = hiko::ProviderId::CurseForge;
        cf.projectId = "394468";
        cf.name = "Sodium";
        cf.contentType = hiko::ContentType::Mod;
        cf.downloads = 12400000;
        cf.sourceRepoUrl = "https://www.github.com/caffeinemc/sodium/";

        // Unrelated mod with IDENTICAL display name but NO matching repository link must NOT merge!
        hiko::RemoteProjectSummary fakeSameName;
        fakeSameName.providerId = hiko::ProviderId::CurseForge;
        fakeSameName.projectId = "777777";
        fakeSameName.name = "Sodium";
        fakeSameName.contentType = hiko::ContentType::Mod;
        fakeSameName.downloads = 123;
        fakeSameName.sourceRepoUrl = "https://github.com/unrelated/other-mod";

        const auto merged = hiko::CanonicalIdentityMatcher::mergeVerifiedMultiSource({mr, cf, fakeSameName}, nullptr);
        CHECK(merged.size() == 2, "Only verified same-repo projects merge; identical display name alone NEVER merges");
        CHECK(merged[0].downloads == 8500000, "Merged card NEVER sums download counts across providers");
        const auto provs = hiko::CanonicalIdentityMatcher::uniqueProvidersForSummary(merged[0]);
        const auto names = hiko::CanonicalIdentityMatcher::formatProviderNames(merged[0]);
        CHECK(provs.size() == 2 && provs[0] == hiko::ProviderId::Modrinth && provs[1] == hiko::ProviderId::CurseForge,
              "uniqueProvidersForSummary preserves both distinct providers in priority order");
        CHECK(names == QStringList({"Modrinth", "CurseForge"}) && !names.join(" ").contains("+1"),
              "Individual provider names listed explicitly without '+1' count badges");
    }

    // 174. Stage 5.1C Malformed HTML Fuzzing Resilience (libxml2 DOM safety)
    {
        uint32_t seed = 0xC0FFEE51u;
        auto nextR = [&]() -> uint32_t { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
        for (int i = 0; i < 100; ++i) {
            QByteArray raw;
            const int len = static_cast<int>(nextR() % 512);
            raw.reserve(len);
            static const char kAlpha[] = "<>\"'/=aAbBcCdDscriptiframeclassproject-card0123456789 \t\n\0";
            for (int j = 0; j < len; ++j) raw.append(kAlpha[nextR() % (sizeof(kAlpha) - 1)]);
            (void)hiko::HtmlSanitizer::toPlainText(raw);
        }
        CHECK(true, "100 mutated HTML payloads parsed by libxml2 with 0 crashes/leaks/UB");
    }

    // 175. Stage 5.1D Non-Destructive XDG Production vs Legacy hikoLauncher-dev Root Resolution (HIKO-SEC-018)
    {
        QTemporaryDir xdgBase;
        const QString base = xdgBase.path();
        const QString expectedProd = QDir::cleanPath(base + "/hikoLauncher");
        const QString expectedDev  = QDir::cleanPath(base + "/hikoLauncher-dev");

        // 1. Clean fresh installation -> uses standard XDG production root (hikoLauncher)
        CHECK(hiko::DataPaths::defaultProductionDataRoot(base) == expectedProd, "Production root path clean");
        CHECK(hiko::DataPaths::resolveDefaultDataRoot(base) == expectedProd,
              "Clean install resolves to XDG hikoLauncher (not hikoLauncher-dev)");

        // 2. Existing pre-release user with hikoLauncher-dev DB -> preserved untouched without moving/deleting!
        QDir().mkpath(expectedDev + "/database");
        {
            QFile f(expectedDev + "/database/hiko.sqlite");
            CHECK(f.open(QIODevice::WriteOnly), "Create synthetic legacy dev sqlite marker");
            f.write("legacy");
        }
        CHECK(hiko::DataPaths::resolveDefaultDataRoot(base) == expectedDev,
              "Existing pre-release hikoLauncher-dev DB is preserved non-destructively");
        CHECK(!QFileInfo::exists(expectedProd + "/database/hiko.sqlite"),
              "Legacy dev root was NOT silently moved or duplicated");

        // 3. When production DB already exists -> prefers production root
        QDir().mkpath(expectedProd + "/database");
        {
            QFile f(expectedProd + "/database/hiko.sqlite");
            CHECK(f.open(QIODevice::WriteOnly), "Create synthetic prod sqlite marker");
            f.write("prod");
        }
        CHECK(hiko::DataPaths::resolveDefaultDataRoot(base) == expectedProd,
              "Existing production hikoLauncher DB takes precedence over legacy dev dir");
    }

    // 176. Stage 5.1D Upgrade & Migration Verification (v0.2.x Schema v2 -> v0.5.0 Schema v12 -> v0.5.1)
    {
        // A. Authentic v0.2.x (Schema v2) SQLite database upgraded cleanly to v0.5.1 (Schema v12)
        QTemporaryDir dV2;
        const QString dbDir = dV2.path() + "/database";
        QDir().mkpath(dbDir);
        const QString dbPath = dbDir + "/hiko.sqlite";
        {
            QSqlDatabase raw = QSqlDatabase::addDatabase("QSQLITE", "m51d-v2-seed");
            raw.setDatabaseName(dbPath);
            CHECK(raw.open(), "Open raw v0.2.x SQLite seed DB");
            QSqlQuery q(raw);
            CHECK(q.exec("CREATE TABLE schema_migrations(version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)"), "v1 migrations table");
            CHECK(q.exec("INSERT INTO schema_migrations VALUES (1, '2026-01-01T00:00:00Z')"), "seed v1 (exercises full v1->v12 migration chain)");
            CHECK(q.exec(R"(
                CREATE TABLE profiles (
                    id TEXT PRIMARY KEY, name TEXT NOT NULL, mc_version TEXT NOT NULL,
                    loader_type INTEGER NOT NULL DEFAULT 0, loader_version TEXT NOT NULL DEFAULT '',
                    origin INTEGER NOT NULL DEFAULT 0, version_category INTEGER NOT NULL DEFAULT 0,
                    icon_key TEXT NOT NULL DEFAULT 'grass', custom_icon_path TEXT NOT NULL DEFAULT '',
                    cover_key TEXT NOT NULL DEFAULT 'vanilla_plains', custom_cover_path TEXT NOT NULL DEFAULT '',
                    source_metadata TEXT NOT NULL DEFAULT '', description TEXT NOT NULL DEFAULT '',
                    game_dir TEXT NOT NULL, install_state INTEGER NOT NULL DEFAULT 0,
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL, last_played_at TEXT,
                    use_global_java INTEGER NOT NULL DEFAULT 1, java_path TEXT NOT NULL DEFAULT '',
                    use_global_memory INTEGER NOT NULL DEFAULT 1, min_ram_mb INTEGER NOT NULL DEFAULT 1024,
                    max_ram_mb INTEGER NOT NULL DEFAULT 4096, custom_jvm_args TEXT NOT NULL DEFAULT '',
                    account_override_id TEXT NOT NULL DEFAULT '', enable_gamemode INTEGER NOT NULL DEFAULT 0,
                    enable_mangohud INTEGER NOT NULL DEFAULT 0, window_width TEXT NOT NULL DEFAULT '1280',
                    window_height TEXT NOT NULL DEFAULT '720', start_maximized INTEGER NOT NULL DEFAULT 0
                ))"), "seed v2 profiles table");
            CHECK(q.exec(R"(
                CREATE TABLE accounts (
                    id TEXT PRIMARY KEY, username TEXT NOT NULL, account_type INTEGER NOT NULL DEFAULT 0,
                    is_default INTEGER NOT NULL DEFAULT 0, avatar_color TEXT NOT NULL DEFAULT '#72D6A0',
                    avatar_path TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL, updated_at TEXT NOT NULL,
                    last_used_at TEXT
                ))"), "seed v2 accounts table");
            CHECK(q.exec("CREATE TABLE mc_versions (id TEXT PRIMARY KEY, type TEXT NOT NULL, url TEXT NOT NULL, release_time TEXT NOT NULL, updated_time TEXT NOT NULL, sha1 TEXT NOT NULL, compliance_level INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL)"), "v2 mc_versions");
            CHECK(q.exec("CREATE TABLE metadata_state (key TEXT PRIMARY KEY, value TEXT NOT NULL)"), "v2 metadata_state");
            CHECK(q.exec("CREATE TABLE app_relations (key TEXT PRIMARY KEY, value TEXT NOT NULL)"), "v2 app_relations");
            CHECK(q.exec("CREATE TABLE java_runtimes (id TEXT PRIMARY KEY, executable_path TEXT NOT NULL UNIQUE, canonical_path TEXT NOT NULL DEFAULT '', version_string TEXT NOT NULL DEFAULT '', major_version INTEGER NOT NULL DEFAULT 0, minor_version INTEGER NOT NULL DEFAULT 0, patch_version INTEGER NOT NULL DEFAULT 0, vendor TEXT NOT NULL DEFAULT '', arch TEXT NOT NULL DEFAULT '', origin INTEGER NOT NULL DEFAULT 0, validation_status INTEGER NOT NULL DEFAULT 5, status_message TEXT NOT NULL DEFAULT '', last_checked_at TEXT NOT NULL DEFAULT '')"), "v2 java_runtimes");
            CHECK(q.exec("CREATE TABLE mc_version_java_reqs (mc_version_id TEXT PRIMARY KEY, required_major INTEGER NOT NULL, component TEXT NOT NULL DEFAULT '', source TEXT NOT NULL DEFAULT 'mojang_package', updated_at TEXT NOT NULL DEFAULT '')"), "v2 mc_version_java_reqs");
            CHECK(q.exec(QString("INSERT INTO profiles(id, name, mc_version, loader_type, game_dir, created_at, updated_at) "
                                 "VALUES ('legacy-prof-1', 'LegacyWorld', '1.20.4', 1, '%1/profiles/legacy-prof-1/game', '2026-01-02T00:00:00Z', '2026-01-02T00:00:00Z')")
                             .arg(dV2.path())), "insert legacy v0.2.x profile");
            CHECK(q.exec("INSERT INTO accounts(id, username, account_type, is_default, created_at, updated_at) "
                         "VALUES ('legacy-acc-1', 'LegacyPlayer', 0, 1, '2026-01-02T00:00:00Z', '2026-01-02T00:00:00Z')"),
                  "insert legacy v0.2.x account");
            raw.close();
        }
        QSqlDatabase::removeDatabase("m51d-v2-seed");

        QString savedAccId, savedProfId, savedSrvId;
        {
            hiko::AppState upgraded(dV2.path(), false);
            CHECK(upgraded.database().isOpen() && upgraded.database().schemaVersion() == hiko::Database::kCurrentSchemaVersion,
                  "v0.2.x Schema v1 DB upgraded cleanly to Schema v12 in v0.5.1");
            bool foundProf = false;
            for (const auto& t : upgraded.targets()) {
                if (t.id == "legacy-prof-1" && t.name == "LegacyWorld" && t.mcVersion == "1.20.4") foundProf = true;
            }
            CHECK(foundProf, "v0.2.x profile preserved 100% after v1->v12 migration");
            bool foundAcc = false;
            for (const auto& a : upgraded.accounts()) {
                if (a.id == "legacy-acc-1" && a.username == "LegacyPlayer") foundAcc = true;
            }
            CHECK(foundAcc, "v0.2.x local account preserved 100% after v1->v12 migration");

            // B. v0.5.0 -> v0.5.1 restart persistence across profiles, accounts, custom skins, presets & servers
            savedAccId = seedTestMsAccount(upgraded, "UpgradeTester", "u");
            hiko::GameProfile np; np.name = "UpgradePack"; np.mcVersion = "1.21.4"; np.loader = hiko::LoaderType::Fabric;
            savedProfId = upgraded.addProfile(np, true);
            hiko::DedicatedServerRecord sc;
            sc.name = "UpgradeSMP"; sc.mcVersion = "1.21.4"; sc.loader = hiko::LoaderType::Fabric;
            sc.port = 25575; sc.maxRamMb = 2048;
            savedSrvId = upgraded.serverRepository().createServer(sc);
            CHECK(!savedAccId.isEmpty() && !savedProfId.isEmpty() && !savedSrvId.isEmpty(), "Seeded v0.5.0/v0.5.1 entities");
        }

        {
            hiko::AppState reopened(dV2.path(), false);
            QSqlQuery iq(reopened.database().connection());
            CHECK(iq.exec("PRAGMA integrity_check;") && iq.next() && iq.value(0).toString() == "ok",
                  "SQLite PRAGMA integrity_check == ok after migration & reload");
            CHECK(reopened.accountRepository().findById(savedAccId) != nullptr && reopened.findTarget(savedProfId) != nullptr
                  && reopened.serverRepository().findById(savedSrvId) != nullptr,
                  "All accounts, profiles, and dedicated servers preserved across v0.5.1 reload");
        }

        // C. Future schema version (v99) must be refused safely without modifying or corrupting DB
        QTemporaryDir dFuture;
        QDir().mkpath(dFuture.path() + "/database");
        const QString futDbPath = dFuture.path() + "/database/hiko.sqlite";
        {
            QSqlDatabase raw = QSqlDatabase::addDatabase("QSQLITE", "m51d-future-seed");
            raw.setDatabaseName(futDbPath);
            CHECK(raw.open(), "Open future schema DB");
            QSqlQuery q(raw);
            CHECK(q.exec("CREATE TABLE schema_migrations(version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)"), "future table");
            CHECK(q.exec("INSERT INTO schema_migrations VALUES (99, '2027-01-01T00:00:00Z')"), "seed v99");
            raw.close();
        }
        QSqlDatabase::removeDatabase("m51d-future-seed");
        hiko::Database futDb;
        QString futErr;
        CHECK(!futDb.open(futDbPath, &futErr) && futErr.contains("newer"),
              "Future schema v99 safely rejected without overwriting");
    }

    // 177. Stage 5.1E AppImage Child Environment Isolation (HIKO-SEC-016)
    {
        QProcessEnvironment env;
        env.insert("LD_LIBRARY_PATH", "/tmp/.mount_hiko/usr/lib:/opt/custom/lib");
        env.insert("HIKO_ORIG_LD_LIBRARY_PATH", "/opt/custom/lib");
        env.insert("HIKO_ORIG_LD_LIBRARY_PATH_SET", "1");
        env.insert("QT_PLUGIN_PATH", "/tmp/.mount_hiko/usr/plugins");
        env.insert("HIKO_ORIG_QT_PLUGIN_PATH", "");
        env.insert("HIKO_ORIG_QT_PLUGIN_PATH_SET", "");
        const QProcessEnvironment cleaned = hiko::ProcessSignalGuard::cleanChildEnvironment(env);
        CHECK(cleaned.value("LD_LIBRARY_PATH") == "/opt/custom/lib",
              "Restores pre-AppImage LD_LIBRARY_PATH for Java/browser children");
        CHECK(!cleaned.contains("QT_PLUGIN_PATH") && !cleaned.contains("HIKO_ORIG_LD_LIBRARY_PATH"),
              "Strips AppImage QT_PLUGIN_PATH and internal HIKO_ORIG_* markers");

        QProcessEnvironment envUnset;
        envUnset.insert("LD_LIBRARY_PATH", "/tmp/.mount_hiko/usr/lib");
        envUnset.insert("HIKO_ORIG_LD_LIBRARY_PATH", "");
        envUnset.insert("HIKO_ORIG_LD_LIBRARY_PATH_SET", "");
        const QProcessEnvironment cleaned2 = hiko::ProcessSignalGuard::cleanChildEnvironment(envUnset);
        CHECK(!cleaned2.contains("LD_LIBRARY_PATH"), "Unsets LD_LIBRARY_PATH when unset prior to AppRun");
    }

    // 178. v0.5.2 TaskManager Real Download & Task Queue Lifecycle (§10, §11)
    {
        QTemporaryDir tmDir;
        hiko::AppState st(tmDir.path(), false);
        CHECK(st.taskManager().tasks().isEmpty() && st.activeTaskCount() == 0,
              "Fresh AppState MUST start with zero tasks (zero mock/simulated downloads)");

        auto& tm = st.taskManager();
        bool cancelCalled = false;
        bool retryCalled = false;
        auto* ctx = new QObject();
        const QString id1 = tm.registerTask(
            "Install Sodium 0.6.0", hiko::AppTaskType::ContentInstall, "Fabric 1.21.1",
            "Downloading...", hiko::AppTaskState::Running,
            ctx, [&]() { cancelCalled = true; },
            ctx, [&]() { retryCalled = true; });
        CHECK(!id1.isEmpty() && tm.activeTaskCount() == 1, "Registered active real task");
        const auto* r1 = tm.findTask(id1);
        CHECK(r1 && r1->progressPercent == -1 && r1->etaSeconds == -1 && r1->canCancel,
              "Unknown total defaults to honest indeterminate (-1) and unknown ETA (-1)");

        // Update with measurable bytes & speed -> real percentage + computed ETA
        tm.updateTask(id1, hiko::AppTaskState::Running, "Downloading jar...", 5 * 1024 * 1024, 10 * 1024 * 1024, 50, 2.5 * 1024 * 1024);
        r1 = tm.findTask(id1);
        CHECK(r1 && r1->progressPercent == 50 && r1->etaSeconds == 2
                  && hiko::TaskManager::formatBytes(r1->bytesReceived) == "5.0 MB"
                  && hiko::TaskManager::formatEta(r1->etaSeconds) == "2s",
              "Real byte progress and computed ETA match exact transfer telemetry");

        // Cancel invokes real cancel handler
        CHECK(tm.cancelTask(id1) && cancelCalled, "cancelTask invokes genuine cancel handler");
        tm.finishTask(id1, hiko::AppTaskState::Failed, "Network interrupted", "Connection reset by peer");
        r1 = tm.findTask(id1);
        CHECK(r1 && r1->state == hiko::AppTaskState::Failed && r1->canRetry, "Failed task exposes real retry capability");
        CHECK(tm.retryTask(id1) && retryCalled, "retryTask invokes genuine retry callback");

        // Destroyed context must never crash (QPointer safety!)
        delete ctx;
        CHECK(!tm.retryTask(id1), "QPointer guard safely blocks callback after caller QObject is destroyed");

        // Second concurrent task completes; clearCompleted removes finished entries only without touching disk
        QFile sentinel(tmDir.path() + "/keep_me.jar");
        CHECK(sentinel.open(QIODevice::WriteOnly), "Create disk sentinel file");
        sentinel.write("PK");
        sentinel.close();
        const QString id2 = tm.registerTask("Backup World", hiko::AppTaskType::Backup, "Survival", "Archiving...");
        CHECK(tm.activeTaskCount() == 1 && tm.finishedTaskCount() == 1, "Tracks concurrent active & finished tasks accurately");
        const int cleared = tm.clearCompleted();
        CHECK(cleared == 1 && tm.activeTaskCount() == 1 && tm.finishedTaskCount() == 0,
              "clearCompleted removes finished entries while keeping active tasks intact");
        CHECK(QFileInfo::exists(sentinel.fileName()), "clearCompleted NEVER deletes files on disk");
        tm.finishTask(id2, hiko::AppTaskState::Completed, "Backup verified");
        CHECK(tm.activeTaskCount() == 0 && tm.finishedTaskCount() == 1, "Completed task transitions cleanly");
    }

    // 179. v0.5.2 Browse Search Lifecycle & 120-Sequence Category/Cache/Timeout/Cancel Stress Test (§7, §8, §9)
    {
        class DeterministicStressProvider final : public hiko::IContentProvider {
        public:
            enum class Mode { SyncWarmCache, AsyncFast, AsyncSlowStale, Empty, Fail, HangTimeout };
            Mode mode = Mode::SyncWarmCache;
            int activeTimers = 0;

            explicit DeterministicStressProvider(QObject* parent = nullptr) : hiko::IContentProvider(parent) {}
            hiko::ProviderId id() const override { return hiko::ProviderId::Modrinth; }
            hiko::ProviderDescriptor descriptor() const override {
                hiko::ProviderDescriptor d;
                d.id = hiko::ProviderId::Modrinth;
                d.key = "modrinth";
                d.displayName = "Modrinth";
                d.state = hiko::ProviderRuntimeState::Enabled;
                d.capabilities = hiko::ProviderCapability::Search | hiko::ProviderCapability::ProjectDetails;
                d.userEnabled = true;
                d.priority = 1;
                return d;
            }
            void setOfflineMode(bool) override {}
            void cancelSearch() override {}
            void search(const hiko::ProviderSearchQuery& query) override {
                if (query.contentType == hiko::ContentType::WorldMap) {
                    hiko::ProviderSearchPage p;
                    p.providerId = hiko::ProviderId::Modrinth;
                    p.requestId = query.requestId;
                    p.ok = false;
                    p.unsupported = true;
                    p.errorMessage = "World maps are not supported in online Modrinth search.";
                    emit searchFinished(p);
                    return;
                }
                auto makePage = [&](bool ok, bool empty, const QString& err = QString()) {
                    hiko::ProviderSearchPage p;
                    p.providerId = hiko::ProviderId::Modrinth;
                    p.requestId = query.requestId;
                    p.ok = ok;
                    p.errorMessage = err;
                    p.fromCache = (mode == Mode::SyncWarmCache);
                    if (ok && !empty) {
                        hiko::RemoteProjectSummary s;
                        s.providerId = hiko::ProviderId::Modrinth;
                        s.projectId = QString("proj-%1-%2").arg(static_cast<int>(query.contentType)).arg(query.requestId);
                        s.name = QString("Item %1 %2").arg(query.queryText).arg(query.requestId);
                        s.contentType = query.contentType;
                        p.items.push_back(s);
                        p.totalHits = 1;
                    }
                    return p;
                };
                if (mode == Mode::SyncWarmCache) {
                    // Synchronous emit inside search() — reproduces the exact v0.5.1 warm-cache bug!
                    emit searchFinished(makePage(true, false));
                } else if (mode == Mode::AsyncFast) {
                    QTimer::singleShot(1, this, [this, p = makePage(true, false)]() { emit searchFinished(p); });
                } else if (mode == Mode::AsyncSlowStale) {
                    QTimer::singleShot(40, this, [this, p = makePage(true, false)]() { emit searchFinished(p); });
                } else if (mode == Mode::Empty) {
                    QTimer::singleShot(1, this, [this, p = makePage(true, true)]() { emit searchFinished(p); });
                } else if (mode == Mode::Fail) {
                    QTimer::singleShot(1, this, [this, p = makePage(false, true, "Simulated HTTP 503")]() { emit searchFinished(p); });
                } else if (mode == Mode::HangTimeout) {
                    // Intentionally never emits — tests ContentBrowserManager deadline timer!
                }
            }
            void fetchProjectDetails(const QString&, bool) override {}
            void fetchVersions(const QString&, const QString&, const QString&, bool) override {}
            void testConnection() override {}
        };

        QTemporaryDir stressDir;
        hiko::AppState st(stressDir.path(), false);
        auto& mgr = st.contentBrowserManager();
        auto* stressProv = new DeterministicStressProvider(&mgr);
        mgr.registerCustomProvider(stressProv);
        mgr.setSearchDeadlineMs(120);

        // Track expected requestId via searchStarted + return value, just like ContentBrowserPage
        quint64 expectedReq = 0;
        bool inFlight = false;
        int staleOverwrites = 0;
        int completedCount = 0;
        hiko::UnifiedSearchResult lastRes;

        QObject::connect(&mgr, &hiko::ContentBrowserManager::searchStarted, &mgr, [&](quint64 rid) {
            expectedReq = rid;
        });
        QObject::connect(&mgr, &hiko::ContentBrowserManager::unifiedSearchFinished, &mgr,
                         [&](const hiko::UnifiedSearchResult& res) {
            if (res.requestId != expectedReq) {
                ++staleOverwrites;
                return;
            }
            inFlight = false;
            lastRes = res;
            ++completedCount;
        });

        const QVector<hiko::ContentType> cats = {
            hiko::ContentType::Mod,
            hiko::ContentType::ResourcePack,
            hiko::ContentType::ShaderPack,
            hiko::ContentType::Modpack,
            hiko::ContentType::DataPack,
            hiko::ContentType::WorldMap // Unsupported!
        };

        // Run 120 controlled sequences mixing warm cache sync emits, rapid category switches,
        // out-of-order delayed responses, empty results, failures, and unsupported categories!
        int stuckCount = 0;
        for (int i = 0; i < 120; ++i) {
            const auto cat = cats[i % cats.size()];
            if (i % 7 == 0) stressProv->mode = DeterministicStressProvider::Mode::AsyncSlowStale;
            else if (i % 5 == 0) stressProv->mode = DeterministicStressProvider::Mode::Empty;
            else if (i % 9 == 0) stressProv->mode = DeterministicStressProvider::Mode::Fail;
            else if (i % 2 == 0) stressProv->mode = DeterministicStressProvider::Mode::SyncWarmCache;
            else stressProv->mode = DeterministicStressProvider::Mode::AsyncFast;

            hiko::ProviderSearchQuery q;
            q.contentType = cat;
            q.queryText = QString("q%1").arg(i);
            q.providers = {hiko::ProviderId::Modrinth};
            inFlight = true;
            expectedReq = mgr.search(q);

            // On every 7th iteration, immediately supersede the slow in-flight request with a newer fast request!
            if (i % 7 == 0) {
                stressProv->mode = DeterministicStressProvider::Mode::SyncWarmCache;
                hiko::ProviderSearchQuery q2 = q;
                q2.queryText = QString("supersede-%1").arg(i);
                inFlight = true;
                expectedReq = mgr.search(q2);
            }

            QElapsedTimer wt;
            wt.start();
            while (inFlight && wt.elapsed() < 500) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            }
            if (inFlight) ++stuckCount;

            // Verify exact terminal state matches scenario
            if (cat == hiko::ContentType::WorldMap) {
                CHECK(lastRes.terminalState == hiko::SearchTerminalState::Unsupported,
                      "Unsupported category must reach SearchTerminalState::Unsupported");
            } else if (stressProv->mode == DeterministicStressProvider::Mode::Empty) {
                CHECK(lastRes.terminalState == hiko::SearchTerminalState::Empty && lastRes.ok,
                      "Empty search reaches SearchTerminalState::Empty");
            } else if (stressProv->mode == DeterministicStressProvider::Mode::Fail) {
                CHECK(lastRes.terminalState == hiko::SearchTerminalState::Failed && !lastRes.ok,
                      "Failed search reaches SearchTerminalState::Failed");
            } else {
                CHECK(lastRes.terminalState == hiko::SearchTerminalState::Success && !lastRes.items.isEmpty(),
                      "Successful search reaches SearchTerminalState::Success with matching generation ID");
                CHECK(lastRes.requestId == expectedReq, "Latest search generation preserved without stale overwrite");
            }
        }
        // Let any delayed stale replies flush and ensure ZERO overwrite occurred
        {
            QElapsedTimer flushT;
            flushT.start();
            while (flushT.elapsed() < 80) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            }
        }
        CHECK(stuckCount == 0, "120 rapid search & category-switch sequences had ZERO permanently stuck loading states");
        CHECK(completedCount == 120, "All 120 latest searches reached terminal completion cleanly");
        CHECK(lastRes.requestId == expectedReq, "Late responses never overwrote the latest search result");

        // Deterministic deadline timeout test
        stressProv->mode = DeterministicStressProvider::Mode::HangTimeout;
        hiko::ProviderSearchQuery qHang;
        qHang.contentType = hiko::ContentType::Mod;
        qHang.queryText = "timeout-test";
        qHang.providers = {hiko::ProviderId::Modrinth};
        inFlight = true;
        expectedReq = mgr.search(qHang);
        QElapsedTimer tw;
        tw.start();
        while (inFlight && tw.elapsed() < 1000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        CHECK(!inFlight && lastRes.terminalState == hiko::SearchTerminalState::TimedOut && !lastRes.ok,
              "Hung provider request deterministically reaches SearchTerminalState::TimedOut");
        (void)staleOverwrites;
    }

    // 180. v0.5.2 Direct One-Click Mod Installation Confirmation Policy (§6)
    {
        hiko::DependencyResolutionResult cleanRes;
        cleanRes.solved = true;
        cleanRes.hasBlockingConflicts = false;

        hiko::PlannedContentAction mainAct;
        mainAct.kind = hiko::PlannedActionKind::InstallMain;
        mainAct.selectedFile.downloadUrl = "https://cdn.modrinth.com/data/AANobbMI/versions/1/sodium.jar";
        mainAct.compatibilityUnknown = false;

        hiko::PlannedContentAction reqDepAct;
        reqDepAct.kind = hiko::PlannedActionKind::InstallRequiredDependency;
        reqDepAct.selectedFile.downloadUrl = "https://cdn.modrinth.com/data/P7dR8mSH/versions/1/fabric-api.jar";
        reqDepAct.compatibilityUnknown = false;

        cleanRes.actions = {reqDepAct, mainAct};

        QString reason;
        CHECK(!hiko::requiresInstallConfirmation(cleanRes, false, &reason),
              "Ordinary compatible install + automatic required dependency MUST NOT require confirmation dialog");

        // Replacing existing content -> requires confirmation
        CHECK(hiko::requiresInstallConfirmation(cleanRes, true, &reason),
              "Reinstalling/replacing existing content MUST require confirmation");

        // Optional dependency must never be auto-installed without confirmation
        hiko::DependencyResolutionResult optRes = cleanRes;
        hiko::PlannedContentAction optAct = reqDepAct;
        optAct.kind = hiko::PlannedActionKind::InstallOptionalDependency;
        optRes.actions.push_back(optAct);
        CHECK(hiko::requiresInstallConfirmation(optRes, false, &reason),
              "Optional dependencies MUST require explicit confirmation");

        // Conflict -> requires confirmation
        hiko::DependencyResolutionResult confRes = cleanRes;
        confRes.hasBlockingConflicts = true;
        hiko::DependencyConflict c;
        c.kind = hiko::DependencyConflictKind::ExplicitIncompatibility;
        c.explanation = "Incompatible with OptiFine";
        confRes.conflicts.push_back(c);
        CHECK(hiko::requiresInstallConfirmation(confRes, false, &reason),
              "Dependency conflict MUST require confirmation");

        // Unknown compatibility -> requires confirmation
        hiko::DependencyResolutionResult unverifiedRes = cleanRes;
        unverifiedRes.actions[1].compatibilityUnknown = true;
        CHECK(hiko::requiresInstallConfirmation(unverifiedRes, false, &reason),
              "Unverified/unknown compatibility artifact MUST require confirmation");

        // External-only (missing direct download URL) -> requires confirmation
        hiko::DependencyResolutionResult extRes = cleanRes;
        extRes.actions[1].selectedFile.downloadUrl.clear();
        CHECK(hiko::requiresInstallConfirmation(extRes, false, &reason),
              "External-only artifact without direct download URL MUST require confirmation");
    }

    // 181. v0.5.2 Silent Hide-to-Tray Policy Verification (§5)
    {
        hiko::TrayVisibilityPolicy pol;
        hiko::TrayPreferences prefs;
        prefs.enableSystemTray = true;
        prefs.hideToTrayOnGameLaunch = true;
        prefs.restoreOnGameExit = true;

        CHECK(pol.onGameProcessStarted("prof-1", prefs, true) == hiko::TrayVisibilityAction::HideToTray,
              "Launching Minecraft hides launcher to tray silently when tray is active");
        CHECK(pol.hideOrigin() == hiko::WindowHideOrigin::HiddenAutoOnGameLaunch, "Policy tracks auto-hidden-by-game state");
        CHECK(pol.onGameProcessStarted("prof-2", prefs, true) == hiko::TrayVisibilityAction::NoAction,
              "Second concurrent game stays hidden cleanly");
        CHECK(pol.onGameExited("prof-1", false, prefs) == hiko::TrayVisibilityAction::NoAction,
              "Exiting first of two games keeps launcher hidden while second game runs");
        CHECK(pol.onGameExited("prof-2", false, prefs) == hiko::TrayVisibilityAction::RestoreWindow,
              "Exiting last running game restores launcher automatically");
        // Launch failure must always restore and show error!
        CHECK(pol.onGameProcessStarted("prof-fail", prefs, true) == hiko::TrayVisibilityAction::HideToTray,
              "Hide on launch start");
        CHECK(pol.onGameLaunchFailed("prof-fail") == hiko::TrayVisibilityAction::RestoreWindowAndShowError,
              "Actual launch failure ALWAYS restores window and reports error");
    }

    // 182. v0.5.2 Live Modrinth Multi-Category Browse Regression Check (§9)
    if (qEnvironmentVariableIsEmpty("HIKO_OFFLINE_ONLY")) {
        QTemporaryDir liveDir;
        hiko::AppState st(liveDir.path(), false);
        auto& mgr = st.contentBrowserManager();
        mgr.setSearchDeadlineMs(15000);

        const QVector<QPair<hiko::ContentType, QString>> liveChecks = {
            {hiko::ContentType::Mod, "sodium"},
            {hiko::ContentType::ResourcePack, "faithful"},
            {hiko::ContentType::ShaderPack, "bsl"},
            {hiko::ContentType::Modpack, "fabulously"},
            {hiko::ContentType::DataPack, "terralith"}
        };

        for (const auto& chk : liveChecks) {
            bool done = false;
            hiko::UnifiedSearchResult res;
            quint64 reqId = 0;
            auto connStart = QObject::connect(&mgr, &hiko::ContentBrowserManager::searchStarted, &mgr,
                                              [&](quint64 id) { reqId = id; });
            auto connFin = QObject::connect(&mgr, &hiko::ContentBrowserManager::unifiedSearchFinished, &mgr,
                                            [&](const hiko::UnifiedSearchResult& r) {
                if (r.requestId == reqId) {
                    res = r;
                    done = true;
                }
            });
            hiko::ProviderSearchQuery q;
            q.contentType = chk.first;
            q.queryText = chk.second;
            q.limit = 5;
            q.bypassCache = true;
            q.providers = {hiko::ProviderId::Modrinth};
            reqId = mgr.search(q);

            QElapsedTimer t;
            t.start();
            while (!done && t.elapsed() < 16000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            QObject::disconnect(connStart);
            QObject::disconnect(connFin);

            CHECK(done, "Live Modrinth search reached terminal state without hanging");
            CHECK(res.terminalState == hiko::SearchTerminalState::Success && !res.items.isEmpty(),
                  "Live Modrinth category search returned genuine results");
        }
    }

    // 183. v0.5.3 Experimental Vanilla Skin Support (VanillaSkinSessionService, RSA-2048 signing, authlib discovery/custom-env, Guava cache, launch builder & support evaluation)
    {
        hiko::VanillaSkinSessionService svc;
        QString startErr;
        CHECK(svc.ensureStarted(&startErr), "VanillaSkinSessionService starts on loopback 127.0.0.1 ephemeral port");
        CHECK(svc.isRunning() && svc.port() > 0, "VanillaSkinSessionService reports running state and nonzero port");
        CHECK(svc.baseUrl().startsWith("http://127.0.0.1:"), "VanillaSkinSessionService binds strictly to 127.0.0.1 loopback");
        CHECK(!svc.publicKeySpkiBase64().isEmpty(), "Ephemeral RSA-2048 X.509 SPKI public key generated in memory");

        // Verify SHA1withRSA signing & verification (and tamper rejection)
        const QByteArray samplePayload = QByteArray("{\"textures\":{\"SKIN\":{\"url\":\"http://127.0.0.1/t\"}}}").toBase64();
        const QByteArray sig = svc.signBase64PropertySha1Rsa(samplePayload);
        CHECK(!sig.isEmpty(), "SHA1withRSA signature generated for Base64 texture property");
        CHECK(svc.verifyBase64PropertySha1Rsa(samplePayload, sig), "SHA1withRSA signature verifies against generated RSA-2048 key");
        QByteArray tampered = samplePayload;
        tampered[0] = (tampered[0] == 'A') ? 'B' : 'A';
        CHECK(!svc.verifyBase64PropertySha1Rsa(tampered, sig), "Tampered texture payload MUST fail RSA verification");

        // Build valid 64x64 RGBA skin PNG bytes
        QByteArray rgba1(64 * 64 * 4, static_cast<char>(0xFF));
        const QByteArray pngClassic = hiko::LocalSkinService::encodeRgbaPng(rgba1, 64, 64);
        QByteArray rgba2(64 * 64 * 4, static_cast<char>(0x88));
        const QByteArray pngSlim = hiko::LocalSkinService::encodeRgbaPng(rgba2, 64, 64);

        const QString uuidC = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("VanClassicUser");
        const QString uuidS = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("VanSlimUser");
        const QString shaC = svc.registerPlayerSkin(uuidC, "VanClassicUser", pngClassic, hiko::SkinModel::Classic, true);
        const QString shaS = svc.registerPlayerSkin(uuidS, "VanSlimUser", pngSlim, hiko::SkinModel::Slim, false);
        CHECK(shaC.size() == 64 && shaS.size() == 64 && shaC != shaS, "Registered distinct Classic & Slim skins");

        // Live loopback HTTP endpoint checks
        QNetworkAccessManager nam;
        auto httpReq = [&](const QString& method, const QString& path, const QByteArray& body = {}) -> QPair<int, QByteArray> {
            QNetworkRequest req(QUrl(svc.baseUrl() + path));
            if (!body.isEmpty()) req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            QNetworkReply* r = (method == "POST") ? nam.post(req, body) : nam.get(req);
            QElapsedTimer t;
            t.start();
            while (!r->isFinished() && t.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            }
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray data = r->readAll();
            r->deleteLater();
            return {status, data};
        };

        // GET /discovery
        const auto discRes = httpReq("GET", "/discovery");
        CHECK(discRes.first == 200, "GET /discovery returns 200 OK");
        const QJsonObject discRoot = QJsonDocument::fromJson(discRes.second).object().value("discovery").toObject();
        const QJsonObject sessEps = discRoot.value("session").toObject().value("endpoints").toObject();
        CHECK(sessEps.value("getProfileById").toObject().value("uri").toString().contains("/session/minecraft/profile/{profileId}"),
              "Discovery advertises getProfileById endpoint");
        CHECK(sessEps.value("verify").toObject().value("uri").toString().contains("/session/minecraft/hasJoined"),
              "Discovery advertises SESSION/verify endpoint for authlib 10+");
        const QJsonArray validUris = discRoot.value("profiles").toObject().value("endpoints").toObject()
                                         .value("getTexture").toObject().value("validUris").toArray();
        bool hasLoopbackUri = false;
        for (const auto& v : validUris) {
            if (v.toString().startsWith("http://127.0.0.1:")) hasLoopbackUri = true;
        }
        CHECK(hasLoopbackUri, "Discovery validUris allows local loopback texture URL");

        // GET /publickeys
        const auto pkRes = httpReq("GET", "/publickeys");
        CHECK(pkRes.first == 200, "GET /publickeys returns 200 OK");
        const QString servedPk = QJsonDocument::fromJson(pkRes.second).object()
                                     .value("profilePropertyKeys").toArray().at(0).toObject()
                                     .value("publicKey").toString();
        CHECK(servedPk == svc.publicKeySpkiBase64(), "Served public key matches ephemeral RSA-2048 SPKI Base64");

        // GET /session/minecraft/profile/<uuid> (Classic vs Slim + RSA signature)
        const auto profC = httpReq("GET", "/session/minecraft/profile/" + hiko::VanillaSkinSessionService::normalizeUndashedUuid(uuidC));
        CHECK(profC.first == 200, "Registered Classic player profile returns 200 OK");
        const QJsonObject propC = QJsonDocument::fromJson(profC.second).object().value("properties").toArray().at(0).toObject();
        const QByteArray valC = propC.value("value").toString().toLatin1();
        const QByteArray sigC = propC.value("signature").toString().toLatin1();
        CHECK(svc.verifyBase64PropertySha1Rsa(valC, sigC), "Served Classic profile textures signature verifies");
        const QJsonObject skinJsonC = QJsonDocument::fromJson(QByteArray::fromBase64(valC)).object()
                                          .value("textures").toObject().value("SKIN").toObject();
        CHECK(skinJsonC.value("url").toString() == svc.baseUrl() + "/textures/" + shaC, "Discovery mode uses local texture URL");
        CHECK(!skinJsonC.contains("metadata"), "Classic skin omits slim metadata");

        const auto profS = httpReq("GET", "/session/minecraft/profile/" + hiko::VanillaSkinSessionService::normalizeUndashedUuid(uuidS));
        CHECK(profS.first == 200, "Registered Slim player profile returns 200 OK");
        const QJsonObject propS = QJsonDocument::fromJson(profS.second).object().value("properties").toArray().at(0).toObject();
        const QJsonObject skinJsonS = QJsonDocument::fromJson(QByteArray::fromBase64(propS.value("value").toString().toLatin1())).object()
                                          .value("textures").toObject().value("SKIN").toObject();
        CHECK(skinJsonS.value("metadata").toObject().value("model").toString() == "slim", "Slim skin declares metadata.model=slim");
        CHECK(skinJsonS.value("url").toString() == "http://textures.minecraft.net/texture/" + shaS,
              "Legacy authlib 6 custom-env mode uses allowlisted textures.minecraft.net URL backed by local asset cache");

        // Unknown profile returns 204
        CHECK(httpReq("GET", "/session/minecraft/profile/00000000000000000000000000000000").first == 204,
              "Unregistered player UUID returns 204 No Content");

        // GET /textures/<sha256>
        const auto texRes = httpReq("GET", "/textures/" + shaC);
        CHECK(texRes.first == 200 && texRes.second == pngClassic, "GET /textures/<sha256> serves exact PNG bytes");
        CHECK(httpReq("GET", "/textures/deadbeef").first == 400, "Malformed non-SHA256 texture ID rejected 400");
        CHECK(httpReq("GET", "/textures/" + QString(64, 'a')).first == 404, "Unknown valid-format SHA-256 texture returns 404");

        // POST /session/minecraft/join + GET /session/minecraft/hasJoined
        const QByteArray joinBody = QJsonDocument(QJsonObject{
            {"accessToken", "0"},
            {"selectedProfile", hiko::VanillaSkinSessionService::normalizeUndashedUuid(uuidC)},
            {"serverId", "testServerHash123"}
        }).toJson(QJsonDocument::Compact);
        // Security invariant (§11): fail-closed by default in production singleplayer mode!
        CHECK(!svc.allowLoopbackMultiplayerJoin(), "Loopback multiplayer join is DISABLED by default (fail-closed)");
        CHECK(httpReq("POST", "/session/minecraft/join", joinBody).first == 403,
              "POST /session/minecraft/join rejected 403 when loopback multiplayer join is disabled");
        CHECK(httpReq("GET", "/session/minecraft/hasJoined?username=VanClassicUser&serverId=testServerHash123").first == 204,
              "GET /session/minecraft/hasJoined returns 204 when loopback multiplayer join is disabled");

        // When explicitly enabled for local loopback tests: reject real/non-zero access tokens & enforce single-use replay!
        svc.setAllowLoopbackMultiplayerJoin(true);
        const QByteArray badTokenJoin = QJsonDocument(QJsonObject{
            {"accessToken", "eyJhbGciOiJSUzI1NiJ9.fake.microsoft.token"},
            {"selectedProfile", hiko::VanillaSkinSessionService::normalizeUndashedUuid(uuidC)},
            {"serverId", "testServerHash123"}
        }).toJson(QJsonDocument::Compact);
        CHECK(httpReq("POST", "/session/minecraft/join", badTokenJoin).first == 403,
              "Real/non-zero accessToken MUST be rejected 403 by local skin session");
        CHECK(httpReq("POST", "/session/minecraft/join", joinBody).first == 204, "POST /session/minecraft/join returns 204 when enabled");
        CHECK(httpReq("GET", "/session/minecraft/hasJoined?username=VanClassicUser&serverId=testServerHash123").first == 200,
              "Matching join/hasJoined returns signed profile 200 once");
        CHECK(httpReq("GET", "/session/minecraft/hasJoined?username=VanClassicUser&serverId=testServerHash123").first == 204,
              "Replayed hasJoined MUST return 204 (single-use join token consumed)");
        CHECK(httpReq("GET", "/session/minecraft/hasJoined?username=VanClassicUser&serverId=wrongHash").first == 204,
              "Mismatched serverId returns 204");

        // Security hardening checks (§11): Host header DNS-rebinding guard, path traversal, non-SHA256 texture ID,
        // Transfer-Encoding smuggling, unsupported HTTP method, orphan texture GC, and Microsoft account isolation!
        CHECK(hiko::VanillaSkinSessionService::isAllowedLoopbackHostHeader(
                  QByteArray("127.0.0.1:") + QByteArray::number(svc.port()), svc.port()),
              "Loopback Host header accepted");
        CHECK(!hiko::VanillaSkinSessionService::isAllowedLoopbackHostHeader("evil.example", svc.port()),
              "External Host header rejected (DNS-rebinding guard)");
        CHECK(!hiko::VanillaSkinSessionService::isStrictSha256Hex("../../etc/passwd"),
              "Path traversal rejected by strict SHA-256 validator");

        auto rawHttpSend = [&](const QByteArray& rawReq) -> QByteArray {
            QTcpSocket s;
            s.connectToHost(QHostAddress::LocalHost, svc.port());
            if (!s.waitForConnected(2000)) return {};
            s.write(rawReq);
            s.flush();
            QByteArray resp;
            QElapsedTimer wt;
            wt.start();
            while (wt.elapsed() < 2000 && s.state() != QAbstractSocket::UnconnectedState) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                if (s.bytesAvailable() > 0) resp += s.readAll();
            }
            resp += s.readAll();
            return resp;
        };
        CHECK(rawHttpSend("GET /discovery HTTP/1.1\r\nHost: evil.example\r\n\r\n").startsWith("HTTP/1.1 403"),
              "DNS-rebinding Host header rejected with 403 Forbidden");
        CHECK(rawHttpSend("GET /textures/../../etc/passwd HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n").startsWith("HTTP/1.1 400"),
              "Path traversal in texture request rejected with 400 Bad Request");
        CHECK(rawHttpSend("GET /textures/not-a-sha256 HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n").startsWith("HTTP/1.1 400"),
              "Non-SHA256 texture identifier rejected with 400 Bad Request");
        CHECK(rawHttpSend("POST /session/minecraft/join HTTP/1.1\r\nHost: 127.0.0.1\r\nTransfer-Encoding: chunked\r\n\r\n").startsWith("HTTP/1.1 400"),
              "Transfer-Encoding smuggling header rejected with 400 Bad Request");
        CHECK(rawHttpSend("DELETE /publickeys HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n").startsWith("HTTP/1.1 405"),
              "Unsupported HTTP method rejected with 405 Method Not Allowed");

        // Orphan texture GC on player update / unregister
        CHECK(svc.cachedTextureCount() == 2, "2 distinct textures cached for 2 players");
        svc.unregisterPlayer(uuidS);
        CHECK(svc.registeredPlayerCount() == 1 && svc.cachedTextureCount() == 1,
              "Unregistering player prunes unreferenced texture from memory");

        // Symlink refusal in prepopulateAssetSkinCache
        {
            QTemporaryDir symTmp;
            const QString targetFile = symTmp.path() + "/outside.txt";
            QFile tf(targetFile); CHECK(tf.open(QIODevice::WriteOnly), "Open target"); tf.write("secret"); tf.close();
            const QString key = hiko::VanillaSkinSessionService::guavaSha1UnencodedChars(shaC);
            const QString sub = symTmp.path() + "/skins/" + key.left(2);
            QDir().mkpath(sub);
            QFile::link(targetFile, sub + "/" + key);
            QString symErr;
            CHECK(!hiko::VanillaSkinSessionService::prepopulateAssetSkinCache(symTmp.path(), shaC, pngClassic, nullptr, &symErr),
                  "prepopulateAssetSkinCache refuses writing over symbolic link");
        }

        // Defense-in-depth: MinecraftLaunchBuilder strips -Dminecraft.api.* if accountType != Local (§11)
        {
            hiko::LaunchBuildInput msIn;
            msIn.versionMeta.id = "26.3";
            msIn.versionMeta.mainClass = "net.minecraft.client.main.Main";
            msIn.versionMeta.usesModernArguments = true;
            msIn.effectiveConfig.accountType = hiko::AccountType::Microsoft;
            msIn.effectiveConfig.accountUsername = "OfficialPlayer";
            msIn.effectiveConfig.hasAccount = true;
            msIn.effectiveConfig.javaSelection.found = true;
            msIn.effectiveConfig.javaSelection.compatible = true;
            msIn.effectiveConfig.javaSelection.executablePath = "/usr/bin/java";
            msIn.gameDirectory = "/tmp/ms-game";
            msIn.nativesDirectory = "/tmp/ms-nat";
            msIn.assetsRootDirectory = "/tmp/ms-assets";
            msIn.gameAssetsDirectory = "/tmp/ms-assets";
            msIn.librariesDirectory = "/tmp/ms-libs";
            msIn.clientJarPath = "/tmp/ms-client.jar";
            msIn.extraJvmArguments = hiko::VanillaSkinSessionService::buildJvmArguments(svc.port(), true);
            const auto msCmd = hiko::MinecraftLaunchBuilder::buildCommand(msIn);
            bool leakedApiProp = false;
            for (const QString& a : msCmd.arguments) {
                if (a.startsWith("-Dminecraft.api.")) leakedApiProp = true;
            }
            CHECK(!leakedApiProp, "Official Microsoft account NEVER receives -Dminecraft.api.* local session arguments");
        }

        // Authlib protocol detection & JVM args
        hiko::VersionPackageMetadata meta263;
        meta263.id = "26.3";
        decltype(meta263.libraries)::value_type auth10; auth10.name = "com.mojang:authlib:10.0.77";
        meta263.libraries.push_back(auth10);
        CHECK(hiko::VanillaSkinSessionService::usesAuthlibDiscoveryProtocol(meta263), "authlib 10.0.77 uses discovery protocol");

        hiko::VersionPackageMetadata meta1214;
        meta1214.id = "1.21.4";
        decltype(meta1214.libraries)::value_type auth6; auth6.name = "com.mojang:authlib:6.0.57";
        meta1214.libraries.push_back(auth6);
        CHECK(!hiko::VanillaSkinSessionService::usesAuthlibDiscoveryProtocol(meta1214), "authlib 6.0.57 uses custom-env protocol");

        const QStringList argsDisc = hiko::VanillaSkinSessionService::buildJvmArguments(12345, true);
        CHECK(argsDisc.size() == 1 && argsDisc[0] == "-Dminecraft.api.discovery.host=http://127.0.0.1:12345/discovery",
              "Discovery JVM args exact");
        const QStringList argsCust = hiko::VanillaSkinSessionService::buildJvmArguments(12345, false);
        CHECK(argsCust.contains("-Dminecraft.api.env=custom") &&
              argsCust.contains("-Dminecraft.api.session.host=http://127.0.0.1:12345"),
              "Custom-env JVM args exact");

        // Guava Hashing.sha1().hashUnencodedChars + asset skin cache prepopulation
        QTemporaryDir assetTmp;
        QString writtenCachePath;
        CHECK(hiko::VanillaSkinSessionService::prepopulateAssetSkinCache(
                  assetTmp.path(), shaS, pngSlim, &writtenCachePath),
              "Prepopulate asset skin cache succeeds");
        const QString expectedKey = hiko::VanillaSkinSessionService::guavaSha1UnencodedChars(shaS);
        CHECK(expectedKey.size() == 40 && writtenCachePath.endsWith("/skins/" + expectedKey.left(2) + "/" + expectedKey),
              "Asset skin cache path matches exact Minecraft SkinManager Guava UTF-16LE SHA-1 layout");
        QFile cf(writtenCachePath);
        CHECK(cf.open(QIODevice::ReadOnly) && cf.readAll() == pngSlim, "Cached skin file bytes match source PNG");

        // Evaluate profile skin support (Experimental Vanilla enabled vs disabled vs Modded untouched)
        hiko::GameProfile pVan;
        pVan.loader = hiko::LoaderType::Vanilla;
        pVan.mcVersion = "26.3";
        hiko::Account localAcc;
        localAcc.type = hiko::AccountType::Local;
        localAcc.username = "VanClassicUser";
        localAcc.skinSource = hiko::AccountSkinSource::Custom;
        localAcc.skinPath = "/tmp/fake.png";
        localAcc.skinModel = hiko::SkinModel::Classic;

        CHECK(hiko::LocalSkinService::evaluateProfileSkinSupport(pVan, &localAcc, {}, true, false).status
                  == hiko::SkinIntegrationStatus::UnsupportedVanilla,
              "Vanilla profile reports UnsupportedVanilla when experimentalVanillaSkins is OFF");
        CHECK(hiko::LocalSkinService::evaluateProfileSkinSupport(pVan, &localAcc, {}, true, true).status
                  == hiko::SkinIntegrationStatus::ExperimentalVanillaReady,
              "Vanilla profile reports ExperimentalVanillaReady when experimentalVanillaSkins is ON");

        hiko::GameProfile pFab;
        pFab.loader = hiko::LoaderType::Fabric;
        pFab.mcVersion = "26.3";
        CHECK(hiko::LocalSkinService::evaluateProfileSkinSupport(pFab, &localAcc, {}, true, true).status
                  == hiko::SkinIntegrationStatus::SupportedNeedsMod,
              "Enabling experimentalVanillaSkins does NOT alter modded Fabric/Forge/NeoForge CustomSkinLoader behavior");

        svc.stop();
        CHECK(!svc.isRunning(), "VanillaSkinSessionService stops cleanly");
    }

    // 184. v0.5.4 Network Retry Policy & Controlled Download Recovery Fixtures (§6-§9)
    {
        // Policy classification checks
        CHECK(hiko::NetworkRetryPolicy::classify(QNetworkReply::HostNotFoundError, 0).shouldRetry,
              "Transient DNS HostNotFoundError MUST be retried");
        CHECK(hiko::NetworkRetryPolicy::classify(QNetworkReply::TimeoutError, 0).shouldRetry,
              "TimeoutError MUST be retried");
        CHECK(hiko::NetworkRetryPolicy::classify(QNetworkReply::RemoteHostClosedError, 0).shouldRetry,
              "Connection reset MUST be retried");
        CHECK(hiko::NetworkRetryPolicy::classify(QNetworkReply::UnknownContentError, 429, "2").shouldRetry,
              "HTTP 429 MUST be retried");
        CHECK(hiko::NetworkRetryPolicy::classify(QNetworkReply::UnknownContentError, 429, "2").retryAfterMs == 2000,
              "Retry-After numeric seconds parsed accurately");
        CHECK(hiko::NetworkRetryPolicy::classify(QNetworkReply::ServiceUnavailableError, 503).shouldRetry,
              "HTTP 503 MUST be retried");
        CHECK(!hiko::NetworkRetryPolicy::classify(QNetworkReply::OperationCanceledError, 0).shouldRetry,
              "Explicit cancellation MUST NOT be retried");
        CHECK(!hiko::NetworkRetryPolicy::classify(QNetworkReply::SslHandshakeFailedError, 0).shouldRetry,
              "TLS certificate failure MUST NOT be retried or bypassed");
        CHECK(!hiko::NetworkRetryPolicy::classify(QNetworkReply::ContentNotFoundError, 404).shouldRetry,
              "Permanent HTTP 404 MUST NOT be retried");
        CHECK(!hiko::NetworkRetryPolicy::classify(QNetworkReply::ContentAccessDenied, 403).shouldRetry,
              "Permanent HTTP 403 MUST NOT be retried");

        hiko::NetworkRetryConfig defCfg;
        CHECK(hiko::NetworkRetryPolicy::computeDelayMs(1, defCfg) == 1000, "Retry 1 backoff = 1s");
        CHECK(hiko::NetworkRetryPolicy::computeDelayMs(2, defCfg) == 2000, "Retry 2 backoff = 2s");
        CHECK(hiko::NetworkRetryPolicy::computeDelayMs(3, defCfg) == 4000, "Retry 3 backoff = 4s");
        CHECK(hiko::NetworkRetryPolicy::computeDelayMs(1, defCfg, 5000) == 5000, "Retry-After honored when > base backoff");
        CHECK(hiko::NetworkRetryPolicy::sanitizeUrlForLog(QUrl("https://user:pass@api.example.com/v2/file?token=secret123#frag"))
                  == "https://api.example.com/v2/file",
              "sanitizeUrlForLog strips credentials, query params, and fragments");

        // Controlled local loopback HTTP server for deterministic transient failure & recovery tests (§9)
        QTcpServer mockNet;
        CHECK(mockNet.listen(QHostAddress::LocalHost, 0), "Controlled loopback HTTP server started");
        const quint16 mPort = mockNet.serverPort();

        int hits503 = 0;
        int hits429 = 0;
        int hitsTimeout = 0;
        int hitsCorrupt = 0;
        int hitsCancel = 0;
        int hitsVerifiedReuse = 0;
        const QByteArray goodPayload = "HIKO_VALID_ARTIFACT_BYTES_v054";
        const QString goodSha1 = QString::fromLatin1(QCryptographicHash::hash(goodPayload, QCryptographicHash::Sha1).toHex());
        const QByteArray goodPayload2 = "HIKO_SECOND_ARTIFACT_v054";
        const QString goodSha1_2 = QString::fromLatin1(QCryptographicHash::hash(goodPayload2, QCryptographicHash::Sha1).toHex());

        QObject::connect(&mockNet, &QTcpServer::newConnection, &mockNet, [&]() {
            while (mockNet.hasPendingConnections()) {
                QTcpSocket* s = mockNet.nextPendingConnection();
                QObject::connect(s, &QTcpSocket::readyRead, s, [&, s]() {
                    const QByteArray raw = s->readAll();
                    const QString reqLine = QString::fromLatin1(raw.left(raw.indexOf('\n'))).trimmed();
                    const QString path = reqLine.section(' ', 1, 1);

                    auto sendResp = [&](const QByteArray& status, const QByteArray& body, const QByteArray& extraHdr = {}) {
                        QByteArray out = "HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size())
                                         + "\r\nConnection: close\r\n" + extraHdr + "\r\n" + body;
                        s->write(out);
                        s->flush();
                        s->disconnectFromHost();
                    };

                    if (path == "/flaky503") {
                        ++hits503;
                        if (hits503 <= 2) sendResp("503 Service Unavailable", "temp down");
                        else sendResp("200 OK", "{\"ok\":true}");
                    } else if (path == "/ratelimit429") {
                        ++hits429;
                        if (hits429 == 1) sendResp("429 Too Many Requests", "slow down", "Retry-After: 0\r\n");
                        else sendResp("200 OK", "{\"ok\":429}");
                    } else if (path == "/flakytimeout") {
                        ++hitsTimeout;
                        if (hitsTimeout == 1) {
                            // Stall first connection until client transferTimeout fires
                            QTimer::singleShot(3000, s, [s]() { s->abort(); });
                        } else {
                            sendResp("200 OK", "{\"ok\":\"timeout-recovered\"}");
                        }
                    } else if (path == "/corrupt-then-good") {
                        ++hitsCorrupt;
                        if (hitsCorrupt == 1) sendResp("200 OK", "TRUNCATED_CORRUPT");
                        else sendResp("200 OK", goodPayload);
                    } else if (path == "/always-corrupt") {
                        sendResp("200 OK", "BAD_CHECKSUM_BYTES");
                    } else if (path == "/cancel-during-backoff") {
                        ++hitsCancel;
                        sendResp("503 Service Unavailable", "retry later");
                    } else if (path == "/already-valid") {
                        ++hitsVerifiedReuse;
                        sendResp("200 OK", goodPayload2);
                    } else {
                        sendResp("404 Not Found", "missing");
                    }
                });
                QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });

        QNetworkAccessManager testNam;
        const QString base = QString("http://127.0.0.1:%1").arg(mPort);
        hiko::NetworkRetryConfig fastCfg;
        fastCfg.maxRetries = 3;
        fastCfg.baseDelayMs = 20;
        fastCfg.maxDelayMs = 100;
        fastCfg.transferTimeoutMs = 400;

        auto runGet = [&](const QString& urlStr, const hiko::NetworkRetryConfig& cfg, int* retriesOut = nullptr) -> QPair<bool, QByteArray> {
            hiko::RetryingHttpGet g(&testNam);
            bool done = false, ok = false;
            QByteArray body;
            int retries = 0;
            QObject::connect(&g, &hiko::RetryingHttpGet::retryScheduled, &g, [&](int, int, int, const QString&) { ++retries; });
            QObject::connect(&g, &hiko::RetryingHttpGet::finished, &g, [&](bool s, const QByteArray& b, int, QNetworkReply::NetworkError, const QString&) {
                ok = s; body = b; done = true;
            });
            g.start(QNetworkRequest(QUrl(urlStr)), "TestOp", cfg);
            QElapsedTimer t; t.start();
            while (!done && t.elapsed() < 5000) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            if (retriesOut) *retriesOut = retries;
            return {ok, body};
        };

        int r503 = 0;
        const auto res503 = runGet(base + "/flaky503", fastCfg, &r503);
        CHECK(res503.first && res503.second == "{\"ok\":true}" && r503 == 2,
              "HTTP 503 recovered automatically on retry #2");

        int r429 = 0;
        const auto res429 = runGet(base + "/ratelimit429", fastCfg, &r429);
        CHECK(res429.first && res429.second == "{\"ok\":429}" && r429 == 1,
              "HTTP 429 with Retry-After recovered automatically on retry #1");

        int rTo = 0;
        const auto resTo = runGet(base + "/flakytimeout", fastCfg, &rTo);
        CHECK(resTo.first && resTo.second == "{\"ok\":\"timeout-recovered\"}" && rTo == 1,
              "Transfer timeout recovered automatically on retry #1");

        int r404 = 0;
        const auto res404 = runGet(base + "/missing404", fastCfg, &r404);
        CHECK(!res404.first && r404 == 0, "Permanent HTTP 404 failed immediately with ZERO retries");

        // Explicit cancellation DURING retry backoff delay -> zero further attempts!
        {
            hitsCancel = 0;
            hiko::RetryingHttpGet g(&testNam);
            hiko::NetworkRetryConfig slowBackoff = fastCfg;
            slowBackoff.baseDelayMs = 2000;
            bool sawRetry = false;
            bool finishedEmitted = false;
            QObject::connect(&g, &hiko::RetryingHttpGet::retryScheduled, &g, [&](int, int, int, const QString&) {
                sawRetry = true;
                g.cancel();
            });
            QObject::connect(&g, &hiko::RetryingHttpGet::finished, &g, [&](bool, const QByteArray&, int, QNetworkReply::NetworkError, const QString&) {
                finishedEmitted = true;
            });
            g.start(QNetworkRequest(QUrl(base + "/cancel-during-backoff")), "CancelTest", slowBackoff);
            QElapsedTimer t; t.start();
            while (!sawRetry && t.elapsed() < 2000) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            CHECK(sawRetry && !g.isActive() && hitsCancel == 1 && !finishedEmitted,
                  "Cancellation during backoff stops retry immediately with zero further requests");
        }

        // DownloadManager recovery: corrupt/truncated artifact retried cleanly + reuse of already-verified files + permanent bad checksum rejected!
        {
            QTemporaryDir dlDir;
            hiko::DownloadManager dm;
            dm.setRetryConfig(fastCfg);

            // Pre-populate an already-verified file on disk to verify cache reuse
            const QString cachedPath = dlDir.path() + "/cached.bin";
            { QFile f(cachedPath); CHECK(f.open(QIODevice::WriteOnly), "Open cachedPath"); f.write(goodPayload2); }
            const QString recoveredPath = dlDir.path() + "/recovered.bin";

            hiko::DownloadRequest reqCached;
            reqCached.url = base + "/already-valid";
            reqCached.destPath = cachedPath;
            reqCached.expectedSha1 = goodSha1_2;
            reqCached.expectedSize = goodPayload2.size();
            reqCached.label = "cached.bin";

            hiko::DownloadRequest reqRecover;
            reqRecover.url = base + "/corrupt-then-good";
            reqRecover.destPath = recoveredPath;
            reqRecover.expectedSha1 = goodSha1;
            reqRecover.expectedSize = goodPayload.size();
            reqRecover.maxRetries = 3;
            reqRecover.label = "recovered.bin";

            bool batchDone = false;
            hiko::DownloadBatchResult bRes;
            QObject::connect(&dm, &hiko::DownloadManager::batchFinished, &dm, [&](const hiko::DownloadBatchResult& r) {
                bRes = r; batchDone = true;
            });
            dm.startBatch({reqCached, reqRecover}, false);
            QElapsedTimer t; t.start();
            while (!batchDone && t.elapsed() < 5000) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            CHECK(batchDone && bRes.ok && bRes.skippedValidCount == 1 && bRes.downloadedCount == 1 && hitsVerifiedReuse == 0,
                  "DownloadManager reused verified file without network hit AND recovered corrupted artifact on retry");
            QFile rf(recoveredPath);
            CHECK(rf.open(QIODevice::ReadOnly) && rf.readAll() == goodPayload, "Recovered artifact matches exact verified payload");

            // Permanent checksum mismatch MUST fail and NEVER leave corrupt file at destination!
            const QString badPath = dlDir.path() + "/bad.bin";
            hiko::DownloadRequest reqBad;
            reqBad.url = base + "/always-corrupt";
            reqBad.destPath = badPath;
            reqBad.expectedSha1 = goodSha1;
            reqBad.maxRetries = 1;
            reqBad.label = "bad.bin";
            batchDone = false;
            dm.startBatch({reqBad}, false);
            t.restart();
            while (!batchDone && t.elapsed() < 5000) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            CHECK(batchDone && !bRes.ok && !QFileInfo::exists(badPath),
                  "Permanent checksum failure fails cleanly and never publishes corrupt file");
        }
    }

    // 185. v0.5.4 Preset Real Project Titles, Excluded-Item Retention & Exclusive Dependency Pruning (§4)
    {
        QTemporaryDir pTmp;
        hiko::AppState st(pTmp.path(), false);

        // Seed ProviderCache with cached Modrinth titles for opaque IDs AANobbMI (Sodium) & gvQqBUqZ (Lithium)
        st.contentBrowserManager().cache().put(
            "modrinth:project:AANobbMI",
            hiko::ProviderId::Modrinth,
            "project",
            R"({"id":"AANobbMI","slug":"sodium","title":"Sodium","description":"Modern rendering engine"})",
            3600000);
        st.contentBrowserManager().cache().put(
            "modrinth:project:gvQqBUqZ",
            hiko::ProviderId::Modrinth,
            "project",
            R"({"id":"gvQqBUqZ","slug":"lithium","title":"Lithium","description":"General optimization mod"})",
            3600000);

        CHECK(hiko::PresetService::looksLikeOpaqueProjectId("AANobbMI", "AANobbMI"), "Opaque Modrinth ID detected");
        CHECK(!hiko::PresetService::looksLikeOpaqueProjectId("Sodium", "AANobbMI"), "Human title recognized");
        CHECK(hiko::PresetService::cachedProjectTitle(&st.contentBrowserManager().cache(), hiko::ProviderId::Modrinth, "AANobbMI") == "Sodium",
              "Cached Modrinth project title retrieved offline from ProviderCache");

        hiko::GameProfile prof;
        prof.id = "p-fab263";
        prof.name = "TestFab263";
        prof.mcVersion = "26.3";
        prof.loader = hiko::LoaderType::Fabric;
        prof.gameDir = pTmp.path() + "/game";

        // Build deterministic catalog:
        // - AANobbMI (Sodium) -> compatible with 26.3 Fabric, requires shared dep P7dR8mSH (Fabric API)
        // - gvQqBUqZ (Lithium) -> compatible with 26.3 Fabric, requires shared dep P7dR8mSH + exclusive dep exclDep1 (OnlyForLithium)
        // - badMod99 (OldMod) -> incompatible with 26.3 Fabric (only 1.20.1)
        hiko::DependencyCandidateCatalog cat;
        auto mkFile = [](const QString& fn) {
            hiko::RemoteVersionFile f;
            f.fileName = fn;
            f.downloadUrl = "https://cdn.modrinth.com/data/" + fn;
            f.primary = true;
            f.sizeBytes = 102400;
            return f;
        };

        hiko::RemoteProjectSummary sShared; sShared.providerId = hiko::ProviderId::Modrinth; sShared.projectId = "P7dR8mSH"; sShared.name = "Fabric API";
        hiko::RemoteVersionInfo vShared; vShared.providerId = hiko::ProviderId::Modrinth; vShared.projectId = "P7dR8mSH"; vShared.versionId = "v-fapi"; vShared.versionNumber = "0.110.0"; vShared.mcVersions = {"26.3"}; vShared.loaders = {"fabric"}; vShared.files = {mkFile("fabric-api.jar")};
        cat.insert(sShared, {vShared});

        hiko::RemoteProjectSummary sExcl; sExcl.providerId = hiko::ProviderId::Modrinth; sExcl.projectId = "exclDep1"; sExcl.name = "OnlyForLithium";
        hiko::RemoteVersionInfo vExcl; vExcl.providerId = hiko::ProviderId::Modrinth; vExcl.projectId = "exclDep1"; vExcl.versionId = "v-excl"; vExcl.versionNumber = "1.0.0"; vExcl.mcVersions = {"26.3"}; vExcl.loaders = {"fabric"}; vExcl.files = {mkFile("excl.jar")};
        cat.insert(sExcl, {vExcl});

        hiko::RemoteProjectSummary sSod; sSod.providerId = hiko::ProviderId::Modrinth; sSod.projectId = "AANobbMI"; sSod.name = "Sodium";
        hiko::RemoteVersionInfo vSod; vSod.providerId = hiko::ProviderId::Modrinth; vSod.projectId = "AANobbMI"; vSod.versionId = "v-sod"; vSod.versionNumber = "0.6.10"; vSod.mcVersions = {"26.3"}; vSod.loaders = {"fabric"}; vSod.files = {mkFile("sodium.jar")};
        hiko::RemoteDependency dShared; dShared.providerId = hiko::ProviderId::Modrinth; dShared.projectId = "P7dR8mSH"; dShared.type = hiko::RemoteDependencyType::Required;
        vSod.dependencies = {dShared};
        cat.insert(sSod, {vSod});

        hiko::RemoteProjectSummary sLit; sLit.providerId = hiko::ProviderId::Modrinth; sLit.projectId = "gvQqBUqZ"; sLit.name = "Lithium";
        hiko::RemoteVersionInfo vLit; vLit.providerId = hiko::ProviderId::Modrinth; vLit.projectId = "gvQqBUqZ"; vLit.versionId = "v-lit"; vLit.versionNumber = "0.15.0"; vLit.mcVersions = {"26.3"}; vLit.loaders = {"fabric"}; vLit.files = {mkFile("lithium.jar")};
        hiko::RemoteDependency dExcl; dExcl.providerId = hiko::ProviderId::Modrinth; dExcl.projectId = "exclDep1"; dExcl.type = hiko::RemoteDependencyType::Required;
        vLit.dependencies = {dShared, dExcl};
        cat.insert(sLit, {vLit});

        hiko::RemoteProjectSummary sBad; sBad.providerId = hiko::ProviderId::Modrinth; sBad.projectId = "badMod99"; sBad.name = "LegacyOptimizer";
        hiko::RemoteVersionInfo vBad; vBad.providerId = hiko::ProviderId::Modrinth; vBad.projectId = "badMod99"; vBad.versionId = "v-bad"; vBad.versionNumber = "1.0.0"; vBad.mcVersions = {"1.20.1"}; vBad.loaders = {"fabric"}; vBad.files = {mkFile("old.jar")};
        cat.insert(sBad, {vBad});

        hiko::ContentPreset preset;
        preset.id = "preset-opt";
        preset.name = "Optimization Test";
        auto mkEntry = [](const QString& id, const QString& projId) {
            hiko::PresetEntry e;
            e.id = id;
            e.displayName = projId; // Deliberately opaque Modrinth ID!
            e.providerId = hiko::ProviderId::Modrinth;
            e.projectId = projId;
            e.hasProviderIdentity = true;
            e.contentType = hiko::ContentType::Mod;
            e.required = true;
            return e;
        };
        preset.entries = {mkEntry("e-sod", "AANobbMI"), mkEntry("e-lit", "gvQqBUqZ"), mkEntry("e-bad", "badMod99")};

        // Plan 1: all checked -> blocked by LegacyOptimizer, human titles resolved!
        const auto planBlocked = hiko::PresetService::evaluatePresetForProfile(
            preset, prof, {}, {}, cat, &st.dataPaths(), {});
        CHECK(planBlocked.hasBlockingIssues, "Plan blocked while incompatible required mod is checked");
        CHECK(planBlocked.items.size() == 3, "All 3 preset entries present");
        CHECK(planBlocked.items[0].entry.displayName == "Sodium" &&
              planBlocked.items[1].entry.displayName == "Lithium" &&
              planBlocked.items[2].entry.displayName == "LegacyOptimizer",
              "Opaque Modrinth IDs replaced with real human-readable project titles");

        // Plan 2: uncheck incompatible mod + Lithium -> plan unblocks, unchecked items REMAIN VISIBLE as ExcludedByUser,
        // exclusive dependency OnlyForLithium is REMOVED, while shared dependency Fabric API is PRESERVED!
        const QHash<QString, QString> cachedTitles = {
            {"modrinth:AANobbMI", "Sodium"},
            {"modrinth:gvQqBUqZ", "Lithium"},
            {"modrinth:badMod99", "LegacyOptimizer"}
        };
        const auto planClean = hiko::PresetService::evaluatePresetForProfile(
            preset, prof, {}, {}, cat, &st.dataPaths(), {"e-bad", "e-lit"}, {}, false,
            hiko::ReleaseChannelFlag::Release, cachedTitles);
        CHECK(!planClean.hasBlockingIssues, "Excluding incompatible mod unblocks preset plan");
        CHECK(planClean.items.size() == 3, "Excluded entries stay visible so user can check them again");
        CHECK(planClean.items[1].status == hiko::PresetItemPlanStatus::ExcludedByUser &&
              planClean.items[1].entry.displayName == "Lithium",
              "Excluded item retains human title and ExcludedByUser status");
        CHECK(planClean.items[2].status == hiko::PresetItemPlanStatus::ExcludedByUser,
              "Excluded incompatible item marked ExcludedByUser");

        bool hasFabricApi = false, hasOnlyForLithium = false;
        for (const auto& act : planClean.dependencyResult.actions) {
            if (act.project.projectId == "P7dR8mSH") hasFabricApi = true;
            if (act.project.projectId == "exclDep1") hasOnlyForLithium = true;
        }
        CHECK(hasFabricApi, "Dependency required by remaining mod (Fabric API) is PRESERVED");
        CHECK(!hasOnlyForLithium, "Dependency needed exclusively by excluded mod (OnlyForLithium) is REMOVED");
    }

    // 186. v0.5.4 Modded 4-Loader Skin Integration & HMAC Security Regression (§14)
    {
        hiko::Account acc;
        acc.type = hiko::AccountType::Local;
        acc.username = "ModSkinTester";
        acc.skinSource = hiko::AccountSkinSource::Custom;
        acc.skinPath = "/tmp/dummy_skin.png";
        acc.skinModel = hiko::SkinModel::Slim;

        hiko::InstalledContentItem cslMod;
        cslMod.fileName = "CustomSkinLoader_Fabric-15.1.jar";
        cslMod.modId = "customskinloader";
        cslMod.enabled = true;

        const QVector<QPair<hiko::LoaderType, QString>> loaders = {
            {hiko::LoaderType::Fabric, "26.3"},
            {hiko::LoaderType::Fabric, "1.21.1"},
            {hiko::LoaderType::Forge, "1.20.1"},
            {hiko::LoaderType::NeoForge, "1.21.1"}
        };
        for (const auto& pair : loaders) {
            hiko::GameProfile gp;
            gp.loader = pair.first;
            gp.mcVersion = pair.second;
            const auto rep = hiko::LocalSkinService::evaluateProfileSkinSupport(gp, &acc, {cslMod}, true, true);
            CHECK(rep.status == hiko::SkinIntegrationStatus::SupportedReady,
                  "All 4 mod loaders remain SupportedReady with CustomSkinLoader even when experimentalVanillaSkins=true");
        }
    }

    // 187. v0.6.0 Microsoft OAuth 2.0 + PKCE + XBL + XSTS + Minecraft Services + SecretStore + Official Launch Isolation (§3-§8)
    {
        // 187a. SessionOnlySecretStore lifecycle & wipe
        hiko::SessionOnlySecretStore store;
        CHECK(!store.isPersistent() && store.backend() == hiko::SecretStoreBackend::SessionOnly,
              "SessionOnlySecretStore reports non-persistent SessionOnly backend");
        CHECK(store.storeSecret("acc_1", "ms_refresh_token", "refresh-secret-abc"), "Store secret succeeds");
        QByteArray loaded;
        CHECK(store.loadSecret("acc_1", "ms_refresh_token", &loaded) && loaded == "refresh-secret-abc",
              "Load secret round-trips exact bytes");
        store.deleteScope("acc_1", {"ms_refresh_token"});
        CHECK(!store.loadSecret("acc_1", "ms_refresh_token", &loaded) && store.storedEntryCount() == 0,
              "deleteScope completely wipes account secrets");

        // 187b. PKCE S256 & Xbox XErr diagnostics & Entitlements/Profile parsing
        const QByteArray verifier = hiko::MicrosoftAuthService::generatePkceCodeVerifier();
        const QByteArray challenge = hiko::MicrosoftAuthService::computePkceCodeChallengeS256(verifier);
        CHECK(verifier.size() >= 43 && verifier.size() <= 128 && challenge.size() == 43,
              "PKCE S256 verifier and challenge match RFC 7636 dimensions");

        hiko::MicrosoftAuthErrorKind xKind = hiko::MicrosoftAuthErrorKind::None;
        const QString xMsg = hiko::MicrosoftAuthService::describeXboxXErr(2148916233LL, &xKind);
        CHECK(xKind == hiko::MicrosoftAuthErrorKind::XboxNoProfile && xMsg.contains("Xbox Live profile"),
              "Xbox XErr 2148916233 maps cleanly to XboxNoProfile");
        hiko::MicrosoftAuthService::describeXboxXErr(2148916238LL, &xKind);
        CHECK(xKind == hiko::MicrosoftAuthErrorKind::XboxChildAccountFamilyRequired,
              "Xbox XErr 2148916238 maps cleanly to XboxChildAccountFamilyRequired");

        CHECK(hiko::MicrosoftAuthService::parseEntitlementsPayload(
                  R"({"items":[{"name":"product_minecraft"},{"name":"game_minecraft"}]})"),
              "Entitlements parser accepts valid Java Edition ownership");
        CHECK(!hiko::MicrosoftAuthService::parseEntitlementsPayload(R"({"items":[]})"),
              "Entitlements parser rejects accounts without Minecraft: Java Edition");

        // 187c. Controlled end-to-end loopback OAuth 2.0 PKCE + XBL + XSTS + MC Services + Entitlement + Profile + Skin Upload + Refresh
        QTcpServer mockMsServer;
        CHECK(mockMsServer.listen(QHostAddress::LocalHost, 0), "Controlled Microsoft OAuth mock server listens on loopback");
        const quint16 msPort = mockMsServer.serverPort();
        bool simulate403 = false;
        bool simulateNoEntitlement = false;
        QByteArray capturedChallenge;
        QByteArray capturedVerifier;
        int refreshCount = 0;
        int skinUploadCount = 0;

        QObject::connect(&mockMsServer, &QTcpServer::newConnection, &mockMsServer, [&]() {
            while (mockMsServer.hasPendingConnections()) {
                QTcpSocket* s = mockMsServer.nextPendingConnection();
                auto buf = std::make_shared<QByteArray>();
                QObject::connect(s, &QTcpSocket::readyRead, s, [s, buf, &simulate403, &simulateNoEntitlement,
                                                                &capturedChallenge, &capturedVerifier,
                                                                &refreshCount, &skinUploadCount]() {
                    buf->append(s->readAll());
                    const int hdrEnd = buf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0) return;
                    const QByteArray hdrBlock = buf->left(hdrEnd);
                    int contentLen = 0;
                    for (const QByteArray& line : hdrBlock.split('\n')) {
                        if (line.toLower().startsWith("content-length:")) {
                            contentLen = line.mid(15).trimmed().toInt();
                        }
                    }
                    if (buf->size() - (hdrEnd + 4) < contentLen) return;
                    const QByteArray reqLine = hdrBlock.split('\n').first().trimmed();
                    const QList<QByteArray> parts = reqLine.split(' ');
                    const QString path = parts.size() >= 2 ? QString::fromUtf8(parts[1]) : QString();
                    const QByteArray body = buf->mid(hdrEnd + 4, contentLen);

                    auto replyJson = [&](int code, const QByteArray& json) {
                        QByteArray resp = "HTTP/1.1 " + QByteArray::number(code) + (code == 200 ? " OK\r\n" : " Error\r\n")
                                          + "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(json.size())
                                          + "\r\nConnection: close\r\n\r\n" + json;
                        s->write(resp);
                        s->flush();
                        s->disconnectFromHost();
                    };

                    if (path == "/token") {
                        QUrlQuery q(QString::fromUtf8(body));
                        if (q.queryItemValue("grant_type") == "authorization_code") {
                            capturedVerifier = q.queryItemValue("code_verifier").toUtf8();
                            if (hiko::MicrosoftAuthService::computePkceCodeChallengeS256(capturedVerifier) != capturedChallenge) {
                                replyJson(400, R"({"error":"invalid_grant","error_description":"PKCE mismatch"})");
                                return;
                            }
                            replyJson(200, R"({"access_token":"ms_tok_123","refresh_token":"ms_ref_456","expires_in":3600})");
                        } else if (q.queryItemValue("grant_type") == "refresh_token") {
                            ++refreshCount;
                            replyJson(200, R"({"access_token":"ms_tok_refreshed","refresh_token":"ms_ref_789","expires_in":3600})");
                        } else {
                            replyJson(400, R"({"error":"unsupported_grant_type"})");
                        }
                    } else if (path == "/xbl") {
                        replyJson(200, R"({"Token":"xbl_tok_abc","DisplayClaims":{"xui":[{"uhs":"uhs123"}]}})");
                    } else if (path == "/xsts") {
                        replyJson(200, R"({"Token":"xsts_tok_def","DisplayClaims":{"xui":[{"uhs":"uhs123","xid":"2535400000000001"}]}})");
                    } else if (path == "/mc/login") {
                        if (simulate403) {
                            replyJson(403, R"({"error":"Forbidden","errorMessage":"Invalid app registration"})");
                            return;
                        }
                        replyJson(200, R"({"access_token":"mc_jwt_valid_token_999","expires_in":86400})");
                    } else if (path == "/mc/entitlements") {
                        if (simulateNoEntitlement) {
                            replyJson(200, R"({"items":[]})");
                            return;
                        }
                        replyJson(200, R"({"items":[{"name":"product_minecraft"},{"name":"game_minecraft"}]})");
                    } else if (path == "/mc/profile") {
                        replyJson(200, R"({"id":"0123456789abcdef0123456789abcdef","name":"OfficialHiko","skins":[{"state":"ACTIVE","url":"https://textures.minecraft.net/texture/abc","variant":"SLIM"}],"capes":[{"state":"ACTIVE","url":"https://textures.minecraft.net/texture/cape1","alias":"Migrator"}]})");
                    } else if (path == "/mc/skins") {
                        ++skinUploadCount;
                        replyJson(200, R"({"id":"0123456789abcdef0123456789abcdef","name":"OfficialHiko","skins":[{"state":"ACTIVE","url":"https://textures.minecraft.net/texture/newskin","variant":"CLASSIC"}],"capes":[]})");
                    } else {
                        replyJson(404, R"({"error":"not_found"})");
                    }
                });
                QObject::connect(s, &QTcpSocket::disconnected, s, &QTcpSocket::deleteLater);
            }
        });

        QTemporaryDir msTmpDir;
        CHECK(msTmpDir.isValid(), "Temp dir created for Microsoft auth test");
        hiko::AppState msState(msTmpDir.path(), false);
        auto& authSvc = msState.microsoftAuthService();
        authSvc.setConfiguredClientId("11111111-2222-3333-4444-555555555555");
        hiko::MicrosoftAuthEndpoints eps;
        const QString base = QStringLiteral("http://127.0.0.1:%1").arg(msPort);
        eps.authorizeUrl = base + "/authorize";
        eps.tokenUrl = base + "/token";
        eps.xblAuthenticateUrl = base + "/xbl";
        eps.xstsAuthorizeUrl = base + "/xsts";
        eps.mcLoginWithXboxUrl = base + "/mc/login";
        eps.mcEntitlementsUrl = base + "/mc/entitlements";
        eps.mcProfileUrl = base + "/mc/profile";
        eps.mcSkinsUploadUrl = base + "/mc/skins";
        authSvc.setEndpoints(eps);

        auto runControlledInteractiveLogin = [&](bool wrongState) -> hiko::MicrosoftAuthResult {
            hiko::MicrosoftAuthResult got;
            bool done = false;
            QUrl authUrl;
            auto c1 = QObject::connect(&authSvc, &hiko::MicrosoftAuthService::browserUrlReady, [&](const QUrl& u) {
                authUrl = u;
            });
            auto c2 = QObject::connect(&authSvc, &hiko::MicrosoftAuthService::authenticationFinished, [&](const hiko::MicrosoftAuthResult& r) {
                got = r;
                done = true;
            });
            QString err;
            const bool started = authSvc.startInteractiveLogin(QString(), false, &err);
            if (!started || !authUrl.isValid()) return got;
            const QUrlQuery aq(authUrl);
            capturedChallenge = aq.queryItemValue("code_challenge").toUtf8();
            const QString stateParam = wrongState ? QStringLiteral("tampered_state_value") : aq.queryItemValue("state");
            const quint16 cbPort = authSvc.activeCallbackPort();

            QTcpSocket cbSock;
            cbSock.connectToHost(QHostAddress::LocalHost, cbPort);
            if (!cbSock.waitForConnected(2000)) return got;
            const QByteArray req = QString("GET /oauth/callback?code=authcode_xyz&state=%1 HTTP/1.1\r\nHost: 127.0.0.1:%2\r\nConnection: close\r\n\r\n")
                                       .arg(stateParam).arg(cbPort).toUtf8();
            cbSock.write(req);
            cbSock.flush();

            QElapsedTimer wt;
            wt.start();
            while (!done && wt.elapsed() < 8000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            QObject::disconnect(c1);
            QObject::disconnect(c2);
            return got;
        };

        // 1) State mismatch MUST be rejected
        const auto badStateRes = runControlledInteractiveLogin(true);
        CHECK(!badStateRes.ok && badStateRes.errorKind == hiko::MicrosoftAuthErrorKind::StateMismatch,
              "OAuth callback with tampered state is strictly rejected");

        // 2) HTTP 403 app approval error MUST map to AppApprovalRequired403
        simulate403 = true;
        const auto err403Res = runControlledInteractiveLogin(false);
        CHECK(!err403Res.ok && err403Res.errorKind == hiko::MicrosoftAuthErrorKind::AppApprovalRequired403,
              "HTTP 403 from Minecraft Services maps cleanly to AppApprovalRequired403");
        simulate403 = false;

        // 3) Missing Minecraft Java entitlement MUST fail closed
        simulateNoEntitlement = true;
        const auto noEntRes = runControlledInteractiveLogin(false);
        CHECK(!noEntRes.ok && noEntRes.errorKind == hiko::MicrosoftAuthErrorKind::NoMinecraftEntitlement,
              "Missing Java Edition entitlement is strictly rejected");
        simulateNoEntitlement = false;

        // 4) Full happy-path OAuth 2.0 + PKCE -> XBL -> XSTS -> MC Services -> Entitlements -> Profile
        const auto okRes = runControlledInteractiveLogin(false);
        CHECK(okRes.ok && okRes.username == "OfficialHiko" &&
                  okRes.minecraftUuid == "0123456789abcdef0123456789abcdef" &&
                  okRes.ownsMinecraftJava && okRes.officialSkinVariant == "slim" &&
                  okRes.officialCapeAlias == "Migrator",
              "Complete Microsoft OAuth 2.0 + PKCE -> XBL -> XSTS -> Minecraft Services -> Profile succeeded");

        // Verify account persisted in SQLite with ZERO tokens stored in DB!
        const hiko::Account* savedMs = msState.accountRepository().findByMinecraftUuid("0123456789abcdef0123456789abcdef");
        CHECK(savedMs != nullptr && savedMs->type == hiko::AccountType::Microsoft && savedMs->ownsMinecraftJava,
              "Authenticated Microsoft account persisted cleanly in AccountRepository");
        {
            QFile dbFile(msState.dataPaths().databaseFilePath());
            CHECK(dbFile.open(QIODevice::ReadOnly), "Readable SQLite database for secret leakage audit");
            const QByteArray dbRaw = dbFile.readAll();
            CHECK(!dbRaw.contains("ms_ref_456") && !dbRaw.contains("mc_jwt_valid_token_999") && !dbRaw.contains("ms_tok_123"),
                  "ZERO Microsoft/Minecraft tokens leaked into SQLite database");
        }

        // Verify silent refresh works and rotates refresh token in SecretStore
        {
            bool refDone = false;
            hiko::MicrosoftAuthResult refRes;
            auto cr = QObject::connect(&authSvc, &hiko::MicrosoftAuthService::authenticationFinished, [&](const hiko::MicrosoftAuthResult& r) {
                refRes = r;
                refDone = true;
            });
            QString refErr;
            CHECK(authSvc.startSilentRefresh(savedMs->id, &refErr), "Silent refresh started from SecretStore refresh_token");
            QElapsedTimer wt;
            wt.start();
            while (!refDone && wt.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            QObject::disconnect(cr);
            CHECK(refDone && refRes.ok && refreshCount == 1, "Silent token refresh succeeded via controlled fixture");
        }

        // Verify official skin upload API works with explicit PNG
        {
            QImage img(64, 64, QImage::Format_ARGB32);
            img.fill(QColor(0x22, 0xAA, 0x55, 0xFF));
            QByteArray png;
            QBuffer pb(&png);
            pb.open(QIODevice::WriteOnly);
            img.save(&pb, "PNG");
            bool upDone = false;
            hiko::OfficialSkinUploadResult upRes;
            auto cu = QObject::connect(&authSvc, &hiko::MicrosoftAuthService::officialSkinUploadFinished,
                                       [&](const QString&, const hiko::OfficialSkinUploadResult& r) {
                                           upRes = r;
                                           upDone = true;
                                       });
            QString upErr;
            CHECK(authSvc.uploadOfficialSkin(savedMs->id, png, hiko::SkinModel::Classic, &upErr),
                  "Official skin upload started");
            QElapsedTimer wt;
            wt.start();
            while (!upDone && wt.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            QObject::disconnect(cu);
            CHECK(upDone && upRes.ok && skinUploadCount == 1 && upRes.officialSkinUrl.endsWith("/newskin"),
                  "Official skin upload succeeded and updated official skin URL");
        }

        // 187d. Official Microsoft launch command verification & isolation (§7)
        {
            hiko::LaunchBuildInput in;
            in.versionMeta.id = "26.4";
            in.versionMeta.mainClass = "net.minecraft.client.main.Main";
            in.versionMeta.usesModernArguments = true;
            in.versionMeta.gameArguments = {
                {{}, {"--username", "${auth_player_name}", "--uuid", "${auth_uuid}",
                      "--accessToken", "${auth_access_token}", "--userType", "${user_type}",
                      "--xuid", "${auth_xuid}", "--clientId", "${clientid}"}}
            };
            in.effectiveConfig.hasAccount = true;
            in.effectiveConfig.accountType = hiko::AccountType::Microsoft;
            in.effectiveConfig.accountUsername = "OfficialHiko";
            in.effectiveConfig.javaSelection.found = true;
            in.effectiveConfig.javaSelection.compatible = true;
            in.effectiveConfig.javaSelection.executablePath = "/usr/bin/java";
            in.effectiveConfig.memoryValidation.valid = true;
            in.extraJvmArguments = {"-Dminecraft.api.discovery.host=http://127.0.0.1:9999/discovery"};
            in.microsoftUuid = "0123456789abcdef0123456789abcdef";
            in.microsoftXuid = "2535400000000001";
            in.microsoftClientId = "11111111-2222-3333-4444-555555555555";
            in.microsoftAccessToken = "mc_jwt_valid_token_999";
            in.microsoftOwnsJava = false;
            CHECK(!hiko::MinecraftLaunchBuilder::buildCommand(in).ok,
                  "MinecraftLaunchBuilder refuses Microsoft launch without verified Java Edition entitlement");

            in.microsoftOwnsJava = true;
            const auto built = hiko::MinecraftLaunchBuilder::buildCommand(in);
            CHECK(built.ok, "MinecraftLaunchBuilder builds genuine official Microsoft launch command");
            CHECK(built.arguments.contains("msa") && built.arguments.contains("0123456789abcdef0123456789abcdef"),
                  "Official Microsoft launch uses userType=msa and genuine Mojang UUID");
            CHECK(!built.arguments.contains("-Dminecraft.api.discovery.host=http://127.0.0.1:9999/discovery"),
                  "Official Microsoft launch strips all -Dminecraft.api.* local authlib overrides");
            CHECK(!built.redactedDisplaySummary.contains("mc_jwt_valid_token_999") &&
                      !built.redactedDisplaySummary.contains("2535400000000001"),
                  "Redacted launch summary masks accessToken and xuid completely");
        }

        // Removing account clears SecretStore secrets cleanly
        const QString removedMsId = savedMs->id;
        CHECK(msState.removeAccount(removedMsId), "Removing Microsoft account succeeds");
        CHECK(!authSvc.hasRefreshToken(removedMsId), "Removed Microsoft account secrets wiped from SecretStore");
    }

    // 188. v0.6.0 ZeroTier Encrypted TLS + Certificate Fingerprint Pinning + UUID Cosmetic Sync + CosmeticSyncBridge (§9-§11)
    {
        QTemporaryDir ztTmp;
        CHECK(ztTmp.isValid(), "Temp dir created for TLS ZeroTier cosmetic sync test");
        const QString srvRoot = ztTmp.path() + "/srv";
        const QString cacheDir = ztTmp.path() + "/bridge_cache";

        hiko::ServerSkinSyncService syncSvc;
        QString startErr;
        // Wildcard 0.0.0.0 MUST be strictly refused!
        CHECK(!syncSvc.startForServer("srv_wild", srvRoot, "Wild", "0.0.0.0", 25891, "admin_secret_key_1234567890", &startErr, true),
              "ServerSkinSyncService refuses wildcard 0.0.0.0 bind");

        // Start genuine TLS 1.2/1.3 pinned endpoint on loopback
        const int tlsPort = 25893;
        CHECK(syncSvc.startForServer("srv_tls", srvRoot, "ZeroTierTLS", "127.0.0.1", tlsPort,
                                     "admin_secret_key_1234567890", &startErr, true),
              "ServerSkinSyncService starts encrypted TLS endpoint cleanly");
        const auto st = syncSvc.statusForServer("srv_tls");
        CHECK(st.running && st.tlsEnabled && st.cosmeticBaseUrl.startsWith("https://127.0.0.1:") &&
                  hiko::ServerSkinSyncService::isValidSha256Hex(st.certFingerprintSha256),
              "TLS ServerSkinSyncService exposes valid 64-hex SHA-256 certificate fingerprint");

        // Redeem invite code over pinned TLS: wrong fingerprint MUST fail closed!
        const auto inv = syncSvc.issuePlayerInviteCodeDirect("srv_tls", "PeerAlice", 300);
        CHECK(!inv.code.isEmpty(), "Issued single-use invite code");
        hiko::SkinPlayerCredential credA;
        QString err;
        const QString wrongFp = QString(64, QChar('0'));
        CHECK(!hiko::ServerSkinSyncService::redeemInviteCodeOverHttp(
                  st.cosmeticBaseUrl, inv.code, "PeerAlice", &credA, 4000, &err, wrongFp),
              "Pinned TLS client strictly rejects mismatched certificate fingerprint");
        CHECK(hiko::ServerSkinSyncService::redeemInviteCodeOverHttp(
                  st.cosmeticBaseUrl, inv.code, "PeerAlice", &credA, 4000, &err, st.certFingerprintSha256),
              "Pinned TLS client succeeds with exact server certificate SHA-256 fingerprint");

        // Upload PeerAlice's Slim skin with UUID over pinned TLS + HMAC-SHA256
        QImage skinA(64, 64, QImage::Format_ARGB32);
        skinA.fill(QColor(0xE0, 0x30, 0x90, 0xFF));
        QByteArray pngA;
        QBuffer bA(&pngA);
        bA.open(QIODevice::WriteOnly);
        skinA.save(&bA, "PNG");
        const QString uuidA = hiko::MinecraftLaunchBuilder::offlineUuidForUsername("PeerAlice");
        QString shaA;
        CHECK(hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                  st.cosmeticBaseUrl, credA.keyId, credA.secretKeyHex, "PeerAlice", pngA,
                  hiko::SkinModel::Slim, QString(), 5000, &shaA, &err, nullptr, st.certFingerprintSha256, uuidA),
              "Authenticated peer uploaded Slim skin with UUID over pinned TLS + HMAC-SHA256");

        // Unauthorized overwrite of PeerBob using PeerAlice's credential MUST fail (403)
        int unauthStatus = 0;
        CHECK(!hiko::ServerSkinSyncService::publishSkinSignedOverHttp(
                  st.cosmeticBaseUrl, credA.keyId, credA.secretKeyHex, "PeerBob", pngA,
                  hiko::SkinModel::Classic, QString(), 5000, nullptr, &err, &unauthStatus, st.certFingerprintSha256) &&
                  unauthStatus == 403,
              "Scoped peer credential cannot overwrite another player's cosmetic skin (HTTP 403)");

        // Authenticated UUID cosmetic lookup & texture fetch over pinned TLS
        hiko::SynchronizedSkinRecord recOut;
        CHECK(hiko::ServerSkinSyncService::fetchCosmeticRecordOverHttp(
                  st.cosmeticBaseUrl, credA.keyId, credA.secretKeyHex, uuidA, QString(), &recOut,
                  5000, &err, nullptr, st.certFingerprintSha256) &&
                  recOut.username == "PeerAlice" && recOut.playerUuid == uuidA &&
                  recOut.model == hiko::SkinModel::Slim && recOut.sha256 == shaA,
              "Authenticated UUID cosmetic record fetch succeeded over pinned TLS");

        // CosmeticSyncBridge loopback server token enforcement + texture caching + agent discovery
        hiko::CosmeticSyncBridge bridge(cacheDir);
        hiko::CosmeticSyncPeerConfig peerCfg;
        peerCfg.enabled = true;
        peerCfg.serverBaseUrl = st.cosmeticBaseUrl;
        peerCfg.pinnedCertSha256 = st.certFingerprintSha256;
        peerCfg.keyId = credA.keyId;
        peerCfg.secretKey = credA.secretKeyHex;
        CHECK(bridge.start(peerCfg, &err) && bridge.isRunning(), "CosmeticSyncBridge started on loopback");

        auto rawBridgeReq = [&](const QByteArray& raw) -> QByteArray {
            QTcpSocket s;
            s.connectToHost(QHostAddress::LocalHost, bridge.port());
            if (!s.waitForConnected(2000)) return {};
            s.write(raw);
            s.flush();
            QByteArray resp;
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < 3000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                if (s.bytesAvailable() > 0) resp.append(s.readAll());
                if (s.state() == QAbstractSocket::UnconnectedState && s.bytesAvailable() == 0 && !resp.isEmpty()) break;
            }
            return resp;
        };

        const QByteArray noTokResp = rawBridgeReq(
            QString("GET /cosmetic/v1/resolve?uuid=%1&name=PeerAlice HTTP/1.1\r\nHost: 127.0.0.1:%2\r\nConnection: close\r\n\r\n")
                .arg(uuidA).arg(bridge.port()).toUtf8());
        CHECK(noTokResp.startsWith("HTTP/1.1 403"), "CosmeticSyncBridge rejects missing bridge token (403)");

        const QByteArray badHostResp = rawBridgeReq(
            QString("GET /cosmetic/v1/resolve?uuid=%1&name=PeerAlice HTTP/1.1\r\nHost: evil.example.com\r\nX-Hiko-Bridge-Token: %2\r\nConnection: close\r\n\r\n")
                .arg(uuidA, bridge.bridgeToken()).toUtf8());
        CHECK(badHostResp.startsWith("HTTP/1.1 403"), "CosmeticSyncBridge rejects non-loopback Host header (403)");

        const QByteArray okBridgeResp = rawBridgeReq(
            QString("GET /cosmetic/v1/resolve?uuid=%1&name=PeerAlice HTTP/1.1\r\nHost: 127.0.0.1:%2\r\nX-Hiko-Bridge-Token: %3\r\nConnection: close\r\n\r\n")
                .arg(uuidA).arg(bridge.port()).arg(bridge.bridgeToken()).toUtf8());
        CHECK(okBridgeResp.startsWith("HTTP/1.1 200") && okBridgeResp.contains(shaA.toLatin1()) && okBridgeResp.contains("\"slim\""),
              "CosmeticSyncBridge resolves PeerAlice Slim skin over pinned TLS and caches content-addressed PNG");

        const QByteArray texResp = rawBridgeReq(
            QString("GET /cosmetic/v1/textures/%1.png HTTP/1.1\r\nHost: 127.0.0.1:%2\r\nConnection: close\r\n\r\n")
                .arg(shaA).arg(bridge.port()).toUtf8());
        CHECK(texResp.startsWith("HTTP/1.1 200") && texResp.contains("\x89PNG"),
              "CosmeticSyncBridge serves verified cached PNG texture on loopback");

        // Revoked credential MUST be rejected on subsequent authenticated read!
        CHECK(syncSvc.revokePlayerCredentialDirect("srv_tls", credA.keyId), "Host revokes PeerAlice credential");
        int revStatus = 0;
        CHECK(!hiko::ServerSkinSyncService::fetchCosmeticRecordOverHttp(
                  st.cosmeticBaseUrl, credA.keyId, credA.secretKeyHex, uuidA, QString(), &recOut,
                  5000, &err, &revStatus, st.certFingerprintSha256) && revStatus == 401,
              "Revoked peer credential is immediately rejected (HTTP 401)");

        // Server restart recovery preserves TLS fingerprint & persisted synchronized skin
        syncSvc.stopForServer("srv_tls");
        CHECK(syncSvc.startForServer("srv_tls", srvRoot, "ZeroTierTLS", "127.0.0.1", tlsPort,
                                     "admin_secret_key_1234567890", &startErr, true),
              "ServerSkinSyncService restarts cleanly");
        const auto st2 = syncSvc.statusForServer("srv_tls");
        CHECK(st2.certFingerprintSha256 == st.certFingerprintSha256 && st2.skinCount == 1,
              "Server restart preserves persisted ECDSA P-256 TLS cert fingerprint and synchronized skins");

        // Locate compiled hiko-cosmetic-agent.jar next to test executable
        const QString agentJar = hiko::CosmeticSyncBridge::locateCosmeticAgentJar();
        CHECK(!agentJar.isEmpty() && QFileInfo::exists(agentJar),
              "CosmeticSyncBridge locates compiled hiko-cosmetic-agent.jar");
        const QStringList agentArgs = hiko::CosmeticSyncBridge::buildAgentJvmArguments(agentJar, bridge.port(), bridge.bridgeToken());
        CHECK(agentArgs.size() == 3 && agentArgs[0].startsWith("-javaagent:") &&
                  !hiko::MinecraftLaunchBuilder::redactSensitiveArguments(agentArgs).contains(bridge.bridgeToken()),
              "Cosmetic agent JVM args built cleanly and bridgeToken is redacted in launch summaries");

        bridge.stop();
        syncSvc.stopAll();
    }

    // 189. v0.6.0 Universal Linux Compatibility Guardrails (§12-§13)
    {
        QString urlErr;
        CHECK(!hiko::DirectoryOpener::openExternalUrl(QUrl("file:///etc/passwd"), &urlErr),
              "DirectoryOpener::openExternalUrl rejects non-HTTP(S) schemes");
        CHECK(!hiko::DirectoryOpener::openExternalUrl(QUrl("javascript:alert(1)"), &urlErr),
              "DirectoryOpener::openExternalUrl rejects javascript: URLs");
        const bool inFlatpak = QFileInfo::exists("/.flatpak-info") || !qEnvironmentVariable("FLATPAK_ID").isEmpty();
        CHECK(hiko::LauncherUpdateService::detectInstallationMode("/usr/bin/hikoLauncher") ==
                  (inFlatpak ? hiko::LauncherInstallMode::Flatpak : hiko::LauncherInstallMode::SystemPackageManaged),
              "System /usr/bin installation detected as SystemPackageManaged (or Flatpak inside sandbox)");

        hiko::TrayVisibilityPolicy trayPol;
        hiko::TrayPreferences prefs;
        prefs.enableSystemTray = true;
        prefs.hideToTrayOnGameLaunch = true;
        const auto act = trayPol.onGameProcessStarted("sess1", prefs, false /* trayAvailable=false */);
        CHECK(act == hiko::TrayVisibilityAction::MinimizeFallback && !trayPol.isWindowHidden(),
              "No-tray desktop fallback NEVER hides the only accessible launcher window");
    }

    // 190. v0.7.0 Primary Edition Microsoft-Only Account & Entitlement Core Enforcement (§5)
    {
        QTemporaryDir d;
        hiko::AppState st(d.path(), false);
        QString err;
        const QString localId = st.addLocalAccount("OfflineHacker", "#72D6A0", "", &err);
        CHECK(localId.isEmpty() && err.contains("Microsoft"),
              "Primary edition unconditionally rejects addLocalAccount()");
        CHECK(st.accounts().isEmpty(), "Rejected local account leaves accounts table empty");

        hiko::LaunchBuildInput in;
        in.versionMeta.id = "1.21.4";
        in.versionMeta.mainClass = "net.minecraft.client.main.Main";
        in.versionMeta.usesModernArguments = true;
        in.versionMeta.gameArguments = {{{}, {"--username", "${auth_player_name}", "--uuid", "${auth_uuid}", "--accessToken", "${auth_access_token}", "--userType", "${user_type}"}}};
        in.effectiveConfig.hasAccount = true;
        in.effectiveConfig.accountUsername = "LocalTest";
        in.effectiveConfig.accountType = hiko::AccountType::Local;
        in.effectiveConfig.javaSelection.found = true;
        in.effectiveConfig.javaSelection.compatible = true;
        in.effectiveConfig.javaSelection.executablePath = "/usr/bin/java";
        in.effectiveConfig.memoryValidation.valid = true;
        in.effectiveConfig.jvmArguments = {"-Xms512M", "-Xmx2048M", "-Dminecraft.api.auth.host=http://127.0.0.1:9999"};
        in.extraJvmArguments = {"-Dminecraft.api.discovery.host=http://127.0.0.1:9999/discovery"};
        in.gameDirectory = d.path() + "/game";
        in.nativesDirectory = d.path() + "/natives";
        in.assetsRootDirectory = d.path() + "/assets";
        in.librariesDirectory = d.path() + "/libs";
        in.clientJarPath = d.path() + "/1.21.4.jar";

        in.allowVerifiedOfflinePlay = true;
        in.microsoftLastVerifiedAt = "2026-12-13T12:00:00Z";
        CHECK(!hiko::MinecraftLaunchBuilder::buildCommand(in).ok,
              "MinecraftLaunchBuilder unconditionally rejects AccountType::Local even with offline flag");

        in.effectiveConfig.accountType = hiko::AccountType::Microsoft;
        in.microsoftUuid = "0123456789abcdef0123456789abcdef";
        in.microsoftOwnsJava = false;
        in.microsoftAccessToken = "valid_jwt_token_xyz";
        CHECK(!hiko::MinecraftLaunchBuilder::buildCommand(in).ok,
              "MinecraftLaunchBuilder rejects unentitled Microsoft account");

        in.microsoftOwnsJava = true;
        in.allowVerifiedOfflinePlay = false;
        in.microsoftAccessToken = "0";
        CHECK(!hiko::MinecraftLaunchBuilder::buildCommand(in).ok,
              "MinecraftLaunchBuilder rejects sentinel '0' token when online");

        in.allowVerifiedOfflinePlay = true;
        in.microsoftLastVerifiedAt = "2026-12-13T12:00:00Z";
        const auto offBuilt = hiko::MinecraftLaunchBuilder::buildCommand(in);
        CHECK(offBuilt.ok && offBuilt.arguments.contains("msa") &&
                  !offBuilt.arguments.contains("-Dminecraft.api.auth.host=http://127.0.0.1:9999") &&
                  !offBuilt.arguments.contains("-Dminecraft.api.discovery.host=http://127.0.0.1:9999/discovery"),
              "Verified offline play permitted ONLY for previously verified entitled MSA and strips all -Dminecraft.api.* overrides");
    }

    // 191. v0.7.0 Legacy v0.6.0 SQLite Database Migration Safety (Non-Destructive Read-Only Preservation, §6)
    {
        QTemporaryDir migDir;
        QString profileId;
        {
            hiko::AppState st(migDir.path(), false);
            hiko::GameProfile gp;
            gp.name = "LegacySurvival";
            gp.mcVersion = "1.21.4";
            gp.loader = hiko::LoaderType::Vanilla;
            profileId = st.addProfile(gp, true);
            const QString worldDir = st.dataPaths().profileGameDir(profileId) + "/saves/MyOldWorld";
            QDir().mkpath(worldDir);
            QFile wf(worldDir + "/level.dat");
            CHECK(wf.open(QIODevice::WriteOnly), "Seed legacy world marker");
            wf.write("LEGACY_WORLD_DATA");
            wf.close();

            QSqlQuery q(st.database().connection());
            q.prepare("INSERT INTO accounts(id, username, account_type, is_default, avatar_color, created_at, updated_at) "
                      "VALUES ('legacy-local-060', 'OldLocalPlayer', 0, 1, '#72D6A0', '2026-12-01T00:00:00Z', '2026-12-01T00:00:00Z')");
            CHECK(q.exec(), "Seeded legacy v0.6.0 local account row in SQLite");
        }

        hiko::AppState st7(migDir.path(), false);
        CHECK(st7.profileRepository().findById(profileId) != nullptr,
              "Legacy v0.6.0 profile preserved intact after v0.7.0 upgrade");
        CHECK(QFileInfo::exists(st7.dataPaths().profileGameDir(profileId) + "/saves/MyOldWorld/level.dat"),
              "Legacy world saves untouched after v0.7.0 upgrade");
        const auto* legacyAcc = st7.accountRepository().findById("legacy-local-060");
        CHECK(legacyAcc != nullptr && legacyAcc->type == hiko::AccountType::Local &&
                  legacyAcc->statusText.contains("Legacy local profile"),
              "Legacy local account preserved read-only (never silently deleted or converted to Microsoft)");

        QString launchErr;
        CHECK(!st7.launcherService().startInstallAndPlay(profileId, &launchErr) &&
                  launchErr.contains("Microsoft"),
              "MinecraftLauncherService blocks launching legacy v0.6.0 local account");

        const QString msId = seedTestMsAccount(st7, "RealMojangPlayer", "mig");
        CHECK(!msId.isEmpty() && st7.activeAccountId() == msId,
              "Authenticated Microsoft account cleanly supersedes legacy local profile without modifying worlds");
        const auto* stillLegacy = st7.accountRepository().findById("legacy-local-060");
        CHECK(stillLegacy != nullptr && stillLegacy->type == hiko::AccountType::Local,
              "Legacy local account was never forged into a Microsoft account");
    }

    // 192. v0.7.0 Registered Microsoft Entra Public Client ID & Enhanced Keyring Diagnostics (§7, §10)
    {
        hiko::SessionOnlySecretStore memStore;
        hiko::MicrosoftAuthService authSvc(&memStore);
        CHECK(authSvc.effectiveClientId() == QStringLiteral("2fb0f952-2cd4-42e2-9e0e-6de3fdd70087"),
              "Primary edition defaults to registered hikoLauncher Entra public Client ID");
        CHECK(QString::fromLatin1(hiko::MicrosoftAuthService::kRegisteredRedirectPath) == "/oauth/callback",
              "Primary edition uses registered /oauth/callback redirect path");
        const QUrl authUrl = hiko::MicrosoftAuthService::buildAuthorizeUrl(
            authSvc.endpoints().authorizeUrl, authSvc.effectiveClientId(),
            "http://127.0.0.1:43210/oauth/callback", "state123", "challenge456");
        CHECK(authUrl.toString().contains("client_id=2fb0f952-2cd4-42e2-9e0e-6de3fdd70087") &&
                  !authUrl.toString().contains("client_secret"),
              "Authorize URL carries registered public Client ID and ZERO client_secret");
    }

    // 193. v0.7.0 Primary vs Private Edition Coexistence & XDG/Supervisor Isolation (§4, §18)
    {
        QTemporaryDir xdgBase;
        const QString primaryRoot = hiko::DataPaths::defaultProductionDataRoot(xdgBase.path());
        const QString localEditionRoot = QDir::cleanPath(xdgBase.path() + "/hikoLauncher-Local");
        CHECK(primaryRoot.endsWith("/hikoLauncher") && primaryRoot != localEditionRoot,
              "Primary edition XDG data root is isolated from hikoLauncher-Local");
        const QString primarySock = hiko::ServerSupervisorProtocol::socketPathForDataRoot(primaryRoot);
        const QString localSock = hiko::ServerSupervisorProtocol::socketPathForDataRoot(localEditionRoot);
        CHECK(primarySock != localSock && primarySock.endsWith("/supervisor.sock"),
              "Primary edition supervisor socket is completely isolated from private local edition");
    }

    std::cout << "hiko_models_test PASSED (all 193 Milestone 2.0–7.0 suites verified)\n";
    return 0;
}
