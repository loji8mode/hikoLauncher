# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-06  
**Current Milestone:** Milestone 3.3 — Client Stabilization, Bug Fixes and Custom Local Account Skins (`v0.3.3`)  
**Status:** Complete, Automated-Tested (**98 Suites + 180-File Benchmark**), Live End-to-End Verified on Arch Linux / KohikoDE (**8 Real Minecraft Launches** in one continuous pass under inherited `SIGCHLD=SIG_IGN` across Fabric `1.21.1` [online & offline], Fabric `26.3`, Forge `1.20.1`, NeoForge `1.21.1`, and Vanilla `1.21.4`, plus Direct `SIGCHLD` + Managed Java 25 Verification & 61-Mod Real MC 26.3 Read-Only Audit), Visually Inspected (7 Screenshots including 2 Real In-Game Third-Person Custom Skin Captures), & Gitleaks-Audited — Ready for User Review Before Milestone 4.0

---

## 1. Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (`XDG_CURRENT_DESKTOP=Kohiko`), AMD Ryzen 3 3200G (Radeon Vega 8 iGPU), 13.9 GB RAM
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS), `zlib`, `minizip`
- **Build Command:**
  ```bash
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:**
  ```bash
  ctest --test-dir build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` — **98/98 automated suites passed, 0 runtime warnings**:
  - Suites 1–84: All Milestone 2.0–3.2 persistence, accounts, Java discovery/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, Fabric/Forge/NeoForge launching, local content, 180-archive benchmark, Modrinth/CurseForge/GitHub/GitLab/Direct HTTPS providers, dependency resolver, journaled transactions, safe updates/pinning, modpacks, and presets retained and passing.
  - Suites 85–89 (**Stage 3.3A**): `ProcessSignalGuard` normalization (`SIG_IGN`, `SA_NOCLDWAIT`, blocked `SIGCHLD`, unrelated signal preservation, `QProcess` child tracking), `describeProcessFailure` diagnostics, stale invalid-Java cache recovery, `JavaInstallerService` corrupt/non-gzip/path-traversal/valid archive validation, and portable `org.hikolauncher.hikoLauncher.desktop.in` validation (via CMake `HIKO_SOURCE_DIR`).
  - Suites 90–94 (**Stage 3.3B**): Sodium `0.8.13`/`0.9.3` nested Fabric Jar-in-Jar submodules, Lithium `0.26.4+mc26.3` built-in `mixinextras` + MC `26.3` constraint, Fabric `"provides"` aliases + Forge `jarjar` + lenient JSON control-char sanitization (`bclib`), `parserVersion = 2` stale metadata cache invalidation, and `ModpackService` staging cleanup protecting active journals.
  - Suites 95–98 (**Stage 3.3C**): Additive SQLite schema `v6 → v7` migration (`accounts` skin columns + `profiles.custom_skin_mode`), pure-zlib PNG validator (`64×64` modern, `64×32 → 64×64` exact Mojang UV conversion, corrupt/invalid dimension/oversized rejection), atomic managed skin storage + rename persistence + DB-failure rollback + cleanup on account removal, and `LocalSkinService` offline `CustomSkinLoader` sync (`classic` ↔ `slim` switching, Vanilla rejection, per-profile override).

---

## 2. Live Real-System Verification Matrix (Arch Linux / KohikoDE)

All live tests were executed in completely isolated `--data-dir` temporary directories (cleaned up afterward), **never modifying** `~/.minecraft`, `~/.tlauncher`, Prism Launcher, `~/.local/share/hikoLauncher-dev` (including the user's `Half_vanilla` MC `26.3` profile), system Java, or `~/.config/kohiko/kohiko.conf`.

### Stage 3.3A Live Verification (Direct Launch with Inherited `SIGCHLD=SIG_IGN` + Blocked `SIGCHLD`)
| Check | Real Evidence Observed | Result |
|---|---|---|
| **Direct Executable under `SIGCHLD=SIG_IGN` + Blocked `SIGCHLD`** | Launched `./build/hikoLauncher --verify-sigchld --test-managed-java25` via `os.execv` after explicitly setting `SIGCHLD=SIG_IGN` and blocking `SIGCHLD`: `ProcessSignalGuard` restored `SIG_DFL` (unblocked) before Qt init | **PASS** |
| **System Java 21 / 25 / 27 Detection** | Detected all 3 system OpenJDK runtimes accurately in **`104 ms`**: Java 21 (`21.0.13.1`), Java 25 (`25.0.5.1`), Java 27 (`27.0.1.1`), Arch Linux, `amd64`, exit code `0` | **PASS** |
| **Managed Eclipse Temurin Java 25 Install** | Downloaded (`61.75 MB`), verified SHA-256 + gzip header, listed archive safely, extracted, and validated Temurin `25.0.5+100000002.0.LTS` in **`7,526 ms`** | **PASS** |
| **Desktop Entry Validation** | Ran `scripts/install-desktop-entry.sh` into isolated `XDG_DATA_HOME` and verified with `desktop-file-validate` (0 errors, 0 warnings) | **PASS** |

### Stage 3.3B Read-Only Real Profile Audit
| Check | Real Evidence Observed | Result |
|---|---|---|
| **Real 61-Mod Minecraft `26.3` Fabric Profile Audit (Read-Only)** | Analyzed all 61 real JARs in the user's `Half_vanilla` profile (`Sodium 0.9.3+mc26.3`, `Lithium 0.26.4+mc26.3`, `BCLib 26.302.2`, `BetterEnd`, `Balm`, etc.) without mutating any user file: **`61/61 Compatible`, `0` false `Missing Dep` warnings** | **PASS** |

### Stage 3.3D Full Live Client Verification (`--verify-m33`, 260.8 s, Exit Code 0, Under Inherited `SIGCHLD=SIG_IGN`)
| # | Verification Check | Real Evidence Observed | Result |
|---|---|---|---|
| 1 | **Fabric `1.21.1` + Classic Custom Skin (`HikoClassic`) + Real World Creation + Third-Person F5 Screenshot** | Installed Fabric `1.21.1`, Iris, Sodium, CustomSkinLoader `15.1-Universal`; created real world (`New World`, `6.0 MB`, valid `level.dat`), placed diamond block beneath player, captured real F5 screenshot (`in_game_01_skin_classic_fabric1211.png`); confirmed `CustomSkinLoader.log` loaded emerald/gold Classic `LocalSkin` | **PASS** |
| 2 | **Fabric `1.21.1` OFFLINE + Slim Custom Skin (`HikoSlim`) + Active Resource Pack + Active Iris Shader + Active Datapack + Live Running-Profile Lock** | Enabled real Offline Mode, switched to `HikoSlim` (sakura/white Slim skin), activated `Low Fire.zip` resource pack, `miniature-shader-2.19.zip` Iris shader on Vega 8, and `hiko_verify_dp.zip` datapack; confirmed `HIKO_DATAPACK_ACTIVE_OK`, `ResourcePackActive=YES`, `IrisShaderActive=YES`, and OFFLINE Slim `LocalSkin` in `CustomSkinLoader.log` + `in_game_02_skin_slim_shader_datapack_offline.png`. While Minecraft was actively running, confirmed BOTH `ContentTransactionService` install AND `Preset` application were cleanly rejected by the live running-profile lock | **PASS** |
| 3 | **Real World Duplication / Export / Import / Re-Open in Isolated Profile** | Duplicated and exported the real world to ZIP (`2.1 MB`), imported into an isolated second profile, and launched Minecraft opening the imported world (`HIKO_DATAPACK_ACTIVE_OK` confirmed in live log) | **PASS** |
| 4 | **`.mrpack` Export → Re-Import into New Profile → Real Launch** | Exported profile to `.mrpack`, imported into a brand-new profile (`6` files), verified `cache/modpack_staging` cleaned to **`0 B`**, and launched the re-imported profile cleanly | **PASS** |
| 5 | **Minecraft `26.3` Fabric + Sodium `0.9.3+mc26.3` + Lithium `0.26.4+mc26.3` + CustomSkinLoader `15.1`** | Selected System Java 25 automatically; installed all 3 mods; verified **`3/3 Compatible` (`0` false warnings)**; launched real Minecraft `26.3` Fabric cleanly | **PASS** |
| 6 | **Forge `1.20.1` + Managed Java 17 + Processors + CustomSkinLoader `14.28-ForgeV2`** | Ran full Forge `1.20.1` processors with managed Java 17 + `recommendedCustomSkinLoaderVersionId` (`14.28-ForgeV2`) and launched cleanly | **PASS** |
| 7 | **NeoForge `1.21.1` + System Java 21 + Processors + CustomSkinLoader `14.27-ForgeV3`** | Ran full NeoForge `1.21.1` processors with System Java 21 + `recommendedCustomSkinLoaderVersionId` (`14.27-ForgeV3`) and launched cleanly | **PASS** |
| 8 | **Vanilla `1.21.4` Regression + KohikoDE `DirectoryOpener`** | Launched real Vanilla `1.21.4` cleanly; `DirectoryOpener` returned `ok=true` (`pcmanfm via pcmanfm.desktop`) | **PASS** |
| 9 | **Visual Inspection (7 Screenshots)** | Inspected all 7 screenshots in `archives/screenshots-m3.3/`: Accounts & Skins (Dark), 3D Skin Editor (Dark), Browse Long Presets (Dark & Light, zero clipping), Settings → Storage Staging (Dark), and 2 real in-game third-person custom skin screenshots | **PASS** |

---

## 3. Confirmed Bugs Discovered & Resolved in Milestone 3.3

1. **Inherited `SIGCHLD=SIG_IGN` Process Failure:** Root cause of both `"Java exited with code 0"` and `"Failed to inspect Java archive contents:"` under KohikoDE. Permanently fixed via `ProcessSignalGuard` before `QApplication`.
2. **Sodium / Lithium / BCLib False `Missing Dep` Warnings:** Root causes were uninspected nested Fabric `"jars"` (`META-INF/jars/*.jar`), missing built-in `mixinextras` recognition, unescaped JSON control characters in `bclib`, and stale metadata cache rows. Permanently fixed (`61/61 Compatible` on real MC `26.3` Fabric profile).
3. **`cache/modpack_staging` Leftover Archive Folder:** Fixed cleanup after install/failure/cancel + exposed live staging size & `Clean Temporary Staging` in Settings → Storage (`0 B` verified live).
4. **Browse Preset Selector & Accounts Checkbox Narrow-Window Clipping:** Fixed with `ElidingComboBox` (`sizeHint`/`minimumSizeHint` + right-arrow-safe `paintEvent`) and concise `Enabled (CustomSkinLoader)` label.
5. **Upstream `CustomSkinLoader 15.1-Universal` Crashes on Forge `1.20.1` & NeoForge `1.21.1` (Caught Live!):** `15.1-Universal` triggered a Java module split-package crash on Forge `1.20.1` and a bytecode patch crash on NeoForge `1.21.1`. Fixed via `LocalSkinService::recommendedCustomSkinLoaderVersionId()` selecting verified `14.28-ForgeV2` (Forge `1.20.x`) and `14.27-ForgeV3` (NeoForge `1.21.x`), while keeping `15.1-Universal` on Fabric `1.21.1` and `26.3`.

---

## 4. Known Remaining Limitations (Honest)

- **CurseForge Live API:** Official CurseForge API application is still pending; CurseForge integration is implemented and unit-tested, and activates immediately once a personal API key is entered in **Settings → Content Sources**.
- **Vanilla Custom Local Skins:** Unmodded Vanilla Minecraft cannot render custom local offline skins without a mod loader; hikoLauncher communicates this honestly and never silently converts Vanilla profiles into modded profiles.
- **Multiplayer Skin Visibility:** Custom local skins via `CustomSkinLoader` (`LocalSkin`) are guaranteed locally in singleplayer and on the local client, but are not guaranteed to be visible to other players on external multiplayer servers.
- **GitLab Live MC-JAR Release:** GitLab API v4 connectivity and unit-tested `.jar`/`.zip` parsing are verified, though no live public GitLab Minecraft mod JAR repository was downloaded end-to-end.
- **Scheduled for Milestone 4.0+:** Real local dedicated Minecraft server `QProcess` hosting, automated backup archiving, and Microsoft OAuth authentication.
