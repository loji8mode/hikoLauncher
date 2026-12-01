# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-01  
**Current Milestone:** Milestone 2.0 — Real Profile Management & Minecraft Version Metadata (`v0.2.0`)  
**Status:** Complete, Automated-Tested, & Visually Verified — Awaiting User Review & Approval

## Verified Build & Test Results

- **Environment:** Arch Linux, X11 (`DISPLAY=:0`, `XDG_CURRENT_DESKTOP=Kohiko`), AMD Ryzen 3 3200G, NVIDIA GeForce RTX 3060 12 GB, 16 GB RAM
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS)
- **Build Command:**
  ```bash
  cd /home/nelyvant/hikoLauncher && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:**
  ```bash
  ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed (0.06s, zero runtime warnings)`
  - Suite 1: Clean empty startup (0 profiles, no mock seeding) & SQLite schema v1 health
  - Suite 2: Official Mojang `version_manifest_v2.json` validation, SQLite/file caching, and malformed payload rejection preserving valid cache
  - Suite 3: Creating multiple persistent profiles on the identical Minecraft version with unique UUIDs, honest `NotInstalled` state, and isolated `profiles/<uuid>/game/` directories
  - Suite 4: Independent Home Launch Target (`selected_launch_profile_id`) vs Browse Destination (`selected_browse_profile_id`)
  - Suite 5: Renaming a profile while preserving its stable UUID and selection references
  - Suite 6: Duplicating a profile with isolated mutable game files (mutating duplicate does not modify original)
  - Suite 7: Custom icon & cover validation, managed PNG copying surviving original deletion, and corrupt image rejection
  - Suite 8: Persistence across application restart, offline cached metadata loading, and real unreachable-URL network failure preserving cached versions (`ErrorWithCache`)
  - Suite 9: Safe deletion (launcher-record-only vs isolated local files), safe selection fallback, and path-traversal / symlink deletion refusal
  - Suite 10: Corrupt SQLite database handling — refuses to silently delete or overwrite damaged DB files

## Real Live GUI & Network Verification

1. **Live Mojang Metadata Retrieval & X11 Visual Verification (`--screenshot-tour`):**
   - Executed against an isolated temporary `--data-dir` on `DISPLAY=:0`.
   - Verified real HTTPS fetch from `https://piston-meta.mojang.com/mc/game/version_manifest_v2.json`: **927 official Minecraft Java Edition versions** retrieved and cached in SQLite (`mc_versions`) and `cache/mojang_version_manifest_v2.json` (Latest release: `26.3`, latest snapshot: `26.4-pre-2`).
   - Captured and visually inspected 9 Milestone 2.0 screenshots (`archives/screenshots-m2.0/`):
     - `01_m2_empty_first_start.png` — Clean empty first-run state with 0 profiles
     - `02_m2_create_profile_real_versions.png` — `CreateInstanceDialog` populated with 927 live Mojang versions, search, Releases/Snapshots/Historical filters, and honest loader pending state
     - `03_m2_home_real_profiles.png` — Multiple real profiles on identical version `26.3`, honest `Not Installed` badge, `Install (Planned)` bottom button
     - `04_m2_home_custom_cover.png` — Custom imported cover image copied into `media/covers/` and rendered live
     - `05_m2_browse_independent_target.png` — Browse targeting `Sakura Cozy Survival` while Bottom Launch Panel remains independently locked on `Vanilla 26.3`
     - `06_m2_profile_editor_real.png` — Persistent Profile Editor with real game directory, disk content scan, custom media controls, and `Select on Home`
     - `07_m2_server_wizard_real_profiles.png` — Server Wizard populated from real persistent profiles and live Mojang versions
     - `08_m2_settings_storage_real.png` — Settings → Storage displaying real XDG paths, `Schema v1 (Healthy)`, and live `Online • 927 versions` metadata cache status
     - `09_m2_home_light.png` — Light theme verification with real profiles
2. **Issues Caught & Fixed During Build, Test & Visual Inspection:**
   - Fixed `NOT NULL` SQLite constraint bindings for default-constructed null `QString` fields in `Database`, `ProfileRepository`, and `MinecraftVersionService`.
   - Fixed a potential `QVector` pointer-invalidation bug in `ProfileRepository::duplicateProfile()` by copying the source `GameProfile` by value prior to `createProfile()`.
   - Eliminated a Qt `QSqlDatabasePrivate::removeDatabase` runtime warning on corrupt-DB failure by scoping the `QSqlDatabase` handle cleanly before `close()`.
   - Fixed Home sort combobox text clipping (`"Updated"`) by moving the sort selector into the search row with a proper minimum width.
   - Fixed stale card ghosting when Browse switched to an empty result state by hiding and unparenting removed cards immediately before `deleteLater()`.
   - Wired Settings → Storage metadata status label to update live when async Mojang fetches finish.
   - Wired `CreateServerWizard` to real Mojang release versions and real profile worlds instead of hardcoded mock lists.

## Known Limitations (Intentional for Milestone 2.0)

- Real Minecraft binary/asset/library downloading, Java runtime installation, mod loader version metadata (Fabric/Forge/NeoForge), and actual Minecraft game launching are intentionally deferred to **Milestone 2.1**.
- Browse content catalog, presets, local server execution, accounts authentication, downloads manager, and backup archiving remain prototype mocks clearly distinguished from real Milestone 2.0 profile management.
- Local Prism Launcher source code is not yet checked out locally; `ARCHITECTURE.md` documents the clean integration boundary planned for Milestone 2.1.
