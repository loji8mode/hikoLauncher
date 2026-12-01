#include "core/AccountRepository.h"
#include "core/AppState.h"
#include "core/ArchiveExtractor.h"
#include "core/DataPaths.h"
#include "core/Database.h"
#include "core/DirectoryOpener.h"
#include "core/DownloadManager.h"
#include "core/ForgeInstallerProcessor.h"
#include "core/JavaInstallerService.h"
#include "core/JavaRuntimeService.h"
#include "core/LaunchConfig.h"
#include "core/LoaderMetadataService.h"
#include "core/MinecraftLaunchBuilder.h"
#include "core/MinecraftLauncherService.h"
#include "core/MinecraftMetadata.h"
#include "core/MinecraftVersionService.h"
#include "core/ProfileRepository.h"
#include "widgets/ProfileMediaManager.h"

#include <QCryptographicHash>
#include <QDir>
#include <QUrl>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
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
        CHECK(migrated.isDatabaseHealthy(), "v1 -> v2 migration must open cleanly");
        CHECK(migrated.database().schemaVersion() == 2, "Database must migrate to schema v2");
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
            acc1 = st.addLocalAccount("Nelyvant", "#72D6A0", "", &err);
            CHECK(!acc1.isEmpty(), "Creating first local account should succeed");
            CHECK(st.activeAccountId() == acc1, "First account should become active");
            CHECK(st.accountRepository().defaultAccount()->id == acc1, "First account should become default");

            acc2 = st.addLocalAccount("Sakura_Builder", "#E99ABB", "", &err);
            CHECK(!acc2.isEmpty() && acc2 != acc1, "Second account must have distinct stable UUID");
            CHECK(st.setDefaultAccount(acc2, &err), "Set default account should succeed");
            CHECK(st.setActiveAccount(acc2), "Set active account should succeed");

            // Rename without changing stable UUID
            CHECK(st.renameAccount(acc2, "Sakura_Renamed", &err), "Rename local account should succeed");
            CHECK(st.accountRepository().findById(acc2)->username == "Sakura_Renamed", "Renamed username must update");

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
        lbi.effectiveConfig.accountType = hiko::AccountType::Local;
        lbi.effectiveConfig.javaSelection.found = true;
        lbi.effectiveConfig.javaSelection.compatible = true;
        lbi.effectiveConfig.javaSelection.executablePath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        lbi.effectiveConfig.memoryValidation.valid = true;
        lbi.effectiveConfig.jvmArguments = {"-Xms1024M", "-Xmx4096M"};
        lbi.gameDirectory = "/tmp/fab-game";
        lbi.nativesDirectory = "/tmp/fab-natives";
        lbi.assetsRootDirectory = "/tmp/assets";
        lbi.librariesDirectory = "/tmp/libs";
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
                "jvm": ["-DlibraryDirectory=${library_directory}", "-p", "${library_directory}/cpw/mods/bootstraplauncher/2.0.2/bootstraplauncher-2.0.2.jar"],
                "game": ["--fml.neoForgeVersion", "21.1.268", "--launchTarget", "forgeclient"]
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
        lbi.effectiveConfig.accountType = hiko::AccountType::Local;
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
        lbi.effectiveConfig.accountType = hiko::AccountType::Local;
        lbi.effectiveConfig.javaSelection.found = true;
        lbi.effectiveConfig.javaSelection.compatible = true;
        lbi.effectiveConfig.javaSelection.executablePath = "/usr/lib/jvm/java-21-openjdk/bin/java";
        lbi.effectiveConfig.memoryValidation.valid = true;
        lbi.effectiveConfig.jvmArguments = {"-Xms1024M", "-Xmx4096M"};
        lbi.gameDirectory = "/tmp/v-game";
        lbi.nativesDirectory = "/tmp/v-natives";
        lbi.assetsRootDirectory = "/tmp/assets";
        lbi.librariesDirectory = "/tmp/libs";
        lbi.clientJarPath = "/tmp/versions/1.21.4/1.21.4.jar";
        const auto built = hiko::MinecraftLaunchBuilder::buildCommand(lbi);
        CHECK(built.ok && built.arguments.contains("net.minecraft.client.main.Main"), "Vanilla command builds cleanly");
        const int cpIdx = built.arguments.indexOf("-cp");
        CHECK(cpIdx >= 0 && built.arguments[cpIdx + 1].contains("1.21.4.jar"), "Vanilla client JAR stays on -cp");
    }

    std::cout << "hiko_models_test PASSED (all 32 Milestone 2.0–2.3 persistence, Java, metadata, Fabric, Forge, NeoForge, processor, Vanilla regression & safety suites verified)\n";
    return 0;
}
