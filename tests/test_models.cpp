#include "core/AccountRepository.h"
#include "core/AppState.h"
#include "core/DataPaths.h"
#include "core/Database.h"
#include "core/DirectoryOpener.h"
#include "core/JavaInstallerService.h"
#include "core/JavaRuntimeService.h"
#include "core/LaunchConfig.h"
#include "core/MinecraftVersionService.h"
#include "core/ProfileRepository.h"
#include "widgets/ProfileMediaManager.h"

#include <QDir>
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

    std::cout << "hiko_models_test PASSED (all 17 Milestone 2.0 + 2.1 persistence, migration, account, Java, launch config & directory safety suites verified)\n";
    return 0;
}
