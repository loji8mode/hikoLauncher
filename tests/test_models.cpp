#include "core/AppState.h"
#include "core/DataPaths.h"
#include "core/Database.h"
#include "core/MinecraftVersionService.h"
#include "core/ProfileRepository.h"
#include "widgets/ProfileMediaManager.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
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

    std::cout << "hiko_models_test PASSED (all 10 Milestone 2.0 real persistence, metadata, media & safety suites verified)\n";
    return 0;
}
