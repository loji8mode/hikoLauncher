# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-02  
**Current Milestone:** Milestone 2.4 — Real Installed Content Management (`v0.2.4`)  
**Status:** Complete, Automated-Tested (**44 Suites + 180-File Benchmark**), Live End-to-End Verified on Arch Linux / KohikoDE (Real Fabric Mod Enable/Disable Launch Cycle, Forge/NeoForge Metadata Parsing, External Drop Watcher, Resource/Shader Packs, NBT Worlds & Data Packs, Non-Destructive Repair, KohikoDE `DirectoryOpener`), & Visually Inspected (7 Dark & Light Theme Screenshots) — Awaiting User Review & Approval

## Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (`DISPLAY=:0`, `XDG_CURRENT_DESKTOP=Kohiko`), AMD Ryzen 3 3200G, NVIDIA GeForce RTX 3060 12 GB, 13,903 MB RAM detected
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS), `zlib 1.4`, `minizip 1.4`
- **Build Command:**
  ```bash
  cd /home/nelyvant/hikoLauncher && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:**
  ```bash
  ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` in **`0.77s`** (all **44 automated suites** passed with zero runtime warnings; peak RSS of full test binary incl. 180-file scan: **`54.1 MB`**):
  - Suites 1–32: All Milestone 2.0–2.3 persistence, migration, accounts, Java discovery/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, `ArchiveExtractor`, Fabric, Forge, NeoForge, `ForgeInstallerProcessor`, and Vanilla `1.21.4` regression suites retained and passing.
  - Suite 33: Additive SQLite schema `v2 -> v3` migration (`content_metadata_cache` created while preserving 100% of existing v2 profiles & accounts).
  - Suite 34: Real in-process mod metadata parsing (Fabric icon objects/authors/depends, Forge `${file.jarVersion}` manifest expansion & multiple `[[mods]]`, NeoForge `neoforge.mods.toml`, legacy `mcmod.info`, `FMLModType` library-only JAR, metadata-less JAR → `UnknownCompatibility`, corrupt non-ZIP graceful handling).
  - Suite 35: Fabric SemVer & Forge/NeoForge Maven range evaluators + conservative compatibility analyzer (strict Forge vs NeoForge distinction, duplicate enabled mod IDs, missing vs disabled dependencies, unknown compatibility).
  - Suite 36: Reversible `.jar` ↔ `.jar.disabled` toggle, filename collision refusal (zero silent overwrites), restart persistence, SHA-1/SHA-512 caching, empty provider IDs for local files, and running-profile modification lock.
  - Suites 37–38: Resource Packs (ZIP & folder, `pack.mcmeta` `supported_formats`, raw JSON text components + `§` stripping, `pack.png` caching, format compatibility) and Shader Packs (ZIP & folder with Iris/Oculus note).
  - Suites 39–40: Bounded GZip + Big-Endian NBT `level.dat` parsing, world folder/ZIP import, atomic ZIP export, duplicate, folder-only rename (preserving `LevelName`), cross-profile copy with MC version warning, confirmed delete, and world-specific `<world>/datapacks/` operations verifying `level.dat` remains byte-for-byte untouched.
  - Suite 41: Cross-profile copying preview, compatibility warnings, conflict skip/replace safety, and independent file ownership.
  - Suite 42: Security & containment (ZIP path traversal `../../`, absolute path `/tmp/...`, POSIX symlink inside ZIP, uncompressed zip-bomb byte cap, unsafe folder rename rejection).
  - Suite 43: Live `QFileSystemWatcher` detection of externally dropped JAR files.
  - Suite 44 (**Large-Collection Performance Benchmark**): **180 local content archives** (`150` mod JARs + `20` resource packs + `10` shader packs) scanned in **`16 ms` cold** and **`14 ms` warm (SQLite v3 cached)** (`MaxRSS = 54.1 MB` for entire test process).

## Mandatory Live Real-System Verification (Arch Linux / KohikoDE)

Executed via `/home/nelyvant/hikoLauncher/build/hikoLauncher --data-dir /tmp/hiko-m24-live-data --verify-content <screenshots-dir>` (isolated data directory; never modifying `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or `~/.config/kohiko/kohiko.conf`; temporary directory cleaned up afterward):

| Verification Check | Real Evidence Observed | Result |
|---|---|---|
| **Real Mod Parsing (Fabric, Forge, NeoForge)** | `lithium-fabric-0.15.4+mc1.21.1.jar` → `id=lithium`, `ver=0.15.4+mc1.21.1`, `loader=Fabric`, `Compatible (Fabric • MC 1.21 \|\| 1.21.1)`, real purple feather icon cached, `sha1=7d82a004403b`; `ferritecore-6.0.1-forge.jar` → `ver=6.0.1` (expanded `${file.jarVersion}`), `Forge`, `Compatible (Forge • MC [1.20,1.21))`; `ferritecore-7.0.3-neoforge.jar` → `ver=7.0.3`, `NeoForge`, `Compatible (NeoForge • MC [1.21.1,1.22))` | **PASS** |
| **Live Fabric `1.21.1` Launch 1 (Lithium Enabled)** | `ready=true`, `sawLithium=true` in real game logs, `runningLockActive=true` while Minecraft running | **PASS** |
| **Reversible Disable + Live Launch 2 (Lithium Disabled)** | Renamed to `mods/lithium-fabric-0.15.4+mc1.21.1.jar.disabled`; relaunched Fabric `1.21.1` → `ready=true`, `sawLithium=false` | **PASS** |
| **Restart Persistence** | Fresh `AppState` reload confirmed Lithium remained disabled (`.jar.disabled`) | **PASS** |
| **Re-Enable + Live Launch 3 (Lithium Restored)** | Renamed back to `.jar`; relaunched Fabric `1.21.1` → `ready=true`, `sawLithium=true` | **PASS** |
| **External Filesystem Drop Watcher (PCManFM simulation)** | Copied `ferritecore-6.0.1-forge.jar` directly into Fabric profile's `mods/` → `QFileSystemWatcher` detected it automatically (`detected=true`) and flagged `Incompatible loader (Forge mod on Fabric)` (`crossLoaderIncompatFlagged=true`) | **PASS** |
| **Resource Pack, Shader Pack, World & World Data Pack Ops** | Imported `SakuraCleanUI.zip` (`pack.mcmeta` + `pack.png`), `SoftSakuraShaders.zip`, disposable NBT world `HikoValleySurvival` (`importFolder=1`, `dup=1`, `exportZip=1`, `importZip=1`, `renameFolder=1` preserving `LevelName`, `deleteDisposable=1`), and world-specific `HikoBonusLoot.zip` (`dpAdded=1`, `level.dat` untouched) | **PASS** |
| **Non-Destructive Repair Regression** | `startVerifyOrRepair` on Fabric `1.21.1` → `ok=1`, preserving all `3` mods, `1` resource pack, `1` shader pack, `2` worlds, and `1` data pack intact | **PASS** |
| **KohikoDE `DirectoryOpener`** | `Open Mods Folder` → `ok=1`, `method=Default file manager (pcmanfm via pcmanfm.desktop)` | **PASS** |
| **Visual Inspection (7 Dark & Light Theme Screenshots)** | Visually inspected all 7 screenshots in [`archives/screenshots-m2.4/`](archives/screenshots-m2.4/): Home real counts, Browse Dark & Light real Installed Mods panel (with real extracted Lithium & FerriteCore icons and `Preview Catalog` banner), Profile Editor Mods, Resource Packs, Data Packs (world selector + read-only `level.dat` display), and Worlds tabs | **PASS** |

## Known Limitations (Intentional for Milestone 2.4)

- **Online Content Browsing, Downloads, Updates & Modpacks:** Left Browse catalog remains honestly labeled as `Preview Catalog`; online Modrinth/CurseForge integrations, automatic downloads/updates, dependency resolution, and modpacks are scheduled for Milestone 3.0.
- **Offline Local Accounts & Prototype Local Servers:** Real Microsoft OAuth and real `QProcess` local dedicated server hosting remain deferred to future milestones.
