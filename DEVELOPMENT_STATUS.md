# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-01  
**Current Milestone:** Milestone 2.3A — Fabric Support (in progress toward `v0.2.3`)  
**Status:** Milestone 2.3A (Fabric) Complete, Automated-Tested (26 Suites), Live End-to-End Verified (`Fabric 0.20.1` + `Minecraft 1.21.1` + `Lithium 0.15.4+mc1.21.1`), & Checkpointed (`milestone-2.3a-fabric`). Proceeding to Milestone 2.3B (Forge) & 2.3C (NeoForge).

## Milestone 2.3A — Fabric Live Verification Summary (`1.21.1` + `Fabric 0.20.1`)

- **Upstream Metadata:** Official Fabric Meta (`https://meta.fabricmc.net/v2/versions/loader/1.21.1` — 255 versions returned, selected latest stable `0.20.1`; `profile/json` cached atomically in `shared/loaders/fabric/profiles/1.21.1__0.20.1.json`).
- **Java Runtime Used:** `/usr/lib/jvm/java-21-openjdk/bin/java` (`21.0.13.1`, auto-selected).
- **Cold Download (`1.21.1` + `Fabric 0.20.1`):** `3,956` files (~`889 MB` total: `799 MB` assets, `64 MB` libraries incl. `fabric-loader-0.20.1.jar` `1.9 MB`, `sponge-mixin` `1.5 MB`, `ASM 9.10.1` replacing Vanilla `ASM 9.6`, `intermediary`, plus `26 MB` client JAR) in ~`100s`.
- **No-Mods Launch:** Confirmed `Loading Minecraft 1.21.1 with Fabric Loader 0.20.1` (`4 mods`), reached live rendered screen (`01_m23a_fabric_main_menu.png`) in `14.7s` warm (`0.8s` verify + `13.9s` startup).
- **Manual Mod Verification (`Lithium 0.15.4+mc1.21.1`):** Manually dropped official `lithium-fabric-0.15.4+mc1.21.1.jar` (`778.8 KB`, zero deps, Modrinth CDN) into `<gameDir>/mods/`; Profile Editor detected `1 mod` (`03_m23a_fabric_profile_mods.png`), and relaunch logs confirmed `Loading 5 mods: - fabricloader 0.20.1, - lithium 0.15.4+mc1.21.1` (`15.8s` warm).
- **Offline Relaunch:** `Offline Mode = true` relaunched Fabric `1.21.1` + Lithium cleanly in `16.6s` (`sawFabric=true sawLithium=true`).
- **Shared Cache Reuse (2nd Fabric `1.21.1` Profile):** `0 B` downloaded, `3,956` files reused in `0.7s`.
- **Targeted Repair:** Corrupted `fabric-loader-0.20.1.jar` repaired (`1` file / `1.9 MB` re-downloaded, `3,955` reused in `1.3s`) while keeping disposable world AND Lithium mod JAR 100% intact.
- **Automated Tests:** `26/26` suites passed (`ctest` `0.83s`, 0 warnings).

## Previous Verified Baseline (Milestone 2.2 — Vanilla `1.21.4`)

## Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (`DISPLAY=:0`, `XDG_CURRENT_DESKTOP=Kohiko`), AMD Ryzen 3 3200G, NVIDIA GeForce RTX 3060 12 GB, 13,903 MB RAM detected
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
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` in **`0.56s`** (all **23 automated suites** passed with zero runtime warnings):
  - Suites 1–10 (Milestone 2.0): Empty startup, Mojang manifest validation/caching, multi-profile same-version creation, independent Home/Browse selection, rename, isolated duplication, custom media + corrupt image rejection, restart/offline fallback, safe deletion & symlink/path-traversal refusal, corrupt SQLite preservation.
  - Suites 11–17 (Milestone 2.1): SQLite v1 → v2 migration, local account validation/CRUD/cleanup, Java version parsing/probing/deduplication/discovery, Mojang `javaVersion` compatibility & selection, memory/JVM args/effective launch config, Adoptium API v3 & malicious tar blocking, centralized `DirectoryOpener`.
  - Suite 18 (Milestone 2.2): Modern (`1.21.4`) & legacy (`1.8.9`) Mojang per-version JSON parsing, Linux `x86_64` platform/feature rule evaluation, Maven library & native classifier selection, and asset index parsing with path-traversal rejection.
  - Suite 19 (Milestone 2.2): `DownloadManager` streaming SHA-1 + size validation, valid file skip (0 network I/O), canonical destination deduplication, and offline missing-file failure reporting.
  - Suite 20 (Milestone 2.2): `ArchiveExtractor` safe native JAR extraction (`META-INF/` exclusion, malicious `../` traversal rejection) and legacy `virtual` / `map_to_resources` asset reconstruction.
  - Suite 21 (Milestone 2.2): `MinecraftLaunchBuilder` deterministic RFC 4122 UUIDv3 offline player UUID (`OfflinePlayer:Steve` / `OfflinePlayer:Nelyvant`), modern & legacy argument construction, unresolved placeholder rejection, token redaction, and structured `gamemoderun`/`mangohud` wrapping.
  - Suite 22 (Milestone 2.2): `MinecraftLauncherService::analyzeFailureOutput()` deterministic crash categorization (Java mismatch, invalid JVM args, OOM, missing natives, GLFW/OpenGL failure, missing class, corrupted JAR) + `crash-reports/` detection.
  - Suite 23 (Milestone 2.2): Persistent `ProfileInstallState` transitions (`NotInstalled` → `Installing` → `Installed` / `Corrupted`) and `last_played_at` persistence across restart.

## Real End-to-End Vanilla Minecraft Verification Results (Arch Linux / KohikoDE)

All live tests were executed inside an isolated `--data-dir /tmp/hiko-m22-live` workspace (never touching `~/.minecraft`, `~/.tlauncher`, or Prism Launcher data):

1. **Minecraft Version & Java Runtime Used:**
   - **Minecraft Version:** Official Vanilla Java Edition **`1.21.4`**
   - **Auto-Selected Java Runtime:** `/usr/lib/jvm/java-21-openjdk/bin/java` (`21.0.13.1`, Arch Linux OpenJDK 21, exact match to Mojang's `javaVersion.majorVersion = 21`)
   - **Account:** Persistent Local Offline Account `Nelyvant` (deterministic RFC 4122 UUIDv3 `0450aa333b3e309ebd8b7b13692ed049`)
2. **Initial Cold Download & Real First Launch:**
   - **Downloaded & SHA-1 Verified:** **4,113 files** (`521,526,929 bytes` = **`497.4 MB`**) into `shared/{versions,libraries,assets,log_configs}/`
   - **Initial Install Time:** **`63.5s`** (with 8 concurrent connections; peak ~10.2 MB/s observed in live UI)
   - **First Game Launch to Readiness (`OpenAL initialized` / `gui.png-atlas`):** **`11.5s`** (`75.0s` cold install + launch total)
   - **Real Main Menu Confirmation:** Visually confirmed in [`03_m22_minecraft_main_menu.png`](archives/screenshots-m2.2/03_m22_minecraft_main_menu.png) (X11 window `0x4c00007`, `Map State: IsViewable`, `625×978` tiled by KohikoDE) showing **MINECRAFT JAVA EDITION**, 3D Pale Garden panorama, splash text (`Cow Tools!`), **Singleplayer / Multiplayer / Minecraft Realms / Options... / Quit Game** buttons, `Minecraft 1.21.4`, and `Copyright Mojang AB. Do not distribute!`.
   - **Subsequent Warm Launch Time (Cached):** **`12.5s`** total (`0.5s` shared-file verification + `12.0s` JVM/LWJGL/OpenAL startup).
   - **Process Exit & Persistence:** Clean child-safe termination with zero orphan `java`/`gamemoderun` processes; `install_state` persisted as `Installed` and `last_played_at` updated only after confirmed readiness (`2026-12-01T18:05:08Z`).
3. **Shared File Reuse Verification (Second Vanilla `1.21.4` Profile):**
   - Created a second isolated profile (`Vanilla 1.21.4 Second`) targeting `1.21.4`.
   - Result: `ok=true` — **`Minecraft 1.21.4 verified (0 downloaded [0 B], 4113 reused from shared cache in 0.4s–0.5s).`**
4. **Offline Mode Relaunch Verification:**
   - Enabled `Offline Mode = true` and launched `Vanilla 1.21.4 Verify` with zero network downloads allowed.
   - Result: **`ready=true` in `12.0s`**, launched cleanly from local SQLite + shared cache, and exited cleanly.
5. **Targeted Verify / Repair Verification (Non-Destructive):**
   - Created disposable world file `<gameDir>/saves/DisposableWorld/level.dat` and intentionally corrupted 1 shared file (`shared/log_configs/client-1.21.2.xml`).
   - Result: **`ok=true`, `worldIntact=true`** — **`Minecraft 1.21.4 verified (1 downloaded [1.0 KB], 4112 reused from shared cache in 0.7s–0.8s).`** Disposable world was completely untouched.
6. **Real Graphical KohikoDE PCManFM Folder-Opening Verification:**
   - Clicked the actual GUI **`Open Data Folder`** `QPushButton` inside **Settings → Storage** during the live graphical session (`--verify-vanilla`).
   - Result: **`clicked=true visible=true winId=0x4a00007`** — PCManFM visibly opened on `DISPLAY=:0` under KohikoDE.
7. **Visually Inspected Screenshots (`archives/screenshots-m2.2/`):**
   - `01_m22_installing_progress.png` — Live real download progress (`Downloading (41/4113 files • 59.9 MB/497.4 MB • 10.2 MB/s)`, `Downloads (1)`, `Cancel`, `Downloading 12%`)
   - `02_m22_running_state.png` — Active `Running Minecraft 1.21.4` state, `Stop Game` button, `Installed` badge, confirmed `Last played` timestamp
   - `03_m22_minecraft_main_menu.png` — Unoccluded real **Minecraft 1.21.4 Java Edition Main Menu**
   - `04_m22_game_logs.png` — Profile Editor → Logs showing redacted launch command and crisp decoded Log4j2 `[Render thread/INFO]` Minecraft startup logs
   - `05_m22_home_installed_ready.png` — Final Home view with both Vanilla `1.21.4` profiles `Installed`, updated `Last played`, and `Play` ready

## Known Limitations (Intentional for Milestone 2.2)

- **Vanilla Only:** Forge, Fabric, and NeoForge loader metadata & installation are scheduled for **Milestone 2.3** (pressing Play on a non-Vanilla profile surfaces an honest explanatory message).
- **Local Offline Accounts Only:** Real Microsoft OAuth authentication is scheduled for a future milestone; online multiplayer servers requiring Mojang/Microsoft session authentication (`online-mode=true`) require Microsoft login.
- **Deferred Subsystems:** Live Modrinth/CurseForge content downloads, deterministic dependency resolution, real local dedicated server `QProcess` hosting, backup archiving, and self-updating remain honestly marked as pending/mock.
- **Test Harness Note:** In the automated `--verify-vanilla` script, closing the tiled X11 window via `wmctrl -i -c` during automated teardown fell back to graceful `SIGTERM` (`exitCode=143`) when the window manager did not deliver `WM_DELETE_WINDOW` immediately; interactive user clicks on **Quit Game** exit with `exitCode=0`.
