# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-02  
**Current Milestone:** Milestone 3.1 — Automatic Dependency Resolution and Safe Content Updates (`v0.3.1`)  
**Status:** Complete, Automated-Tested (**69 Suites + 180-File Benchmark**), Live End-to-End Verified on Arch Linux / KohikoDE (5 Real Minecraft Launches across Fabric `1.21.1`, Forge `1.20.1`, NeoForge `1.21.1`, and Vanilla `1.21.4`; Real Auto-Dependency Installs, Real Bulk & Individual Compatible Updates with Persistent Pinning, Mid-Commit Rollback & World/Config Preservation, Real GitHub & Direct HTTPS JAR Downloads, Disposable World Round-Trip, KohikoDE `DirectoryOpener`), & Visually Inspected (6 Dark & Light Theme Screenshots) — Awaiting User Review & Approval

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
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` in **`0.90s`** (all **69 automated suites** passed with **0 runtime warnings**):
  - Suites 1–53: All Milestone 2.0–3.0 persistence, accounts, Java discovery/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, Fabric/Forge/NeoForge launching, local content management, NBT worlds, 180-archive benchmark (`15–33 ms cold / 14 ms warm`), Modrinth/CurseForge/GitHub/GitLab/Direct HTTPS providers, caching, and identity matching retained and passing.
  - Suite 54: Additive transactional SQLite schema `v4 -> v5` migration creating `content_pins` and `content_update_cache`.
  - Suites 55–59: Deterministic `DependencyResolver` — transitive chains, diamond deduplication, already-installed dependency reuse, topological install order, consistent 2-node dependency cycles, bounded candidate backtracking, conflicting SemVer/Maven ranges, explicit incompatibility, duplicate `modId`, pinned dependency conflict protection, disabled-dependency explicit confirmation (never silently enabled), release-channel filtering, CurseForge distribution-restriction handling, Modpack Milestone 3.2 deferral, and optional dependency selection.
  - Suites 60–63: `ContentTransactionService` — multi-file staged dependency install, disabled-state-preserving replacement (`.jar.disabled` preserved, zero duplicate versions), immediate verified SQLite provider attribution regression check, invalid checksum rejection before touching disk, mid-commit fault-injected full rollback (`setTestFailAfterStep`), simulated crash startup journal recovery (`recoverInterruptedTransactions`), unconfirmed collision refusal, and running-profile lock refusal.
  - Suites 64–69: `ContentUpdateService` & removal safety — compatible update selection rejecting newer releases for other MC versions/loaders/channels, lexicographic filename trap immunity (older release with higher-sorting filename never treated as update), persistent SQLite v5 version pinning & unpinning (`Pinned` still surfaces `hasNewerCompatible` while excluded from bulk updates), global & per-item Release/Beta/Alpha channel preferences, bulk multi-mod update graph resolution (adding newly required dependencies + preserving `.disabled` state), honest `UnknownSource` / `ManualOnly` / `DistributionRestricted` / `UnavailableOffline` (never claiming "Up to date" offline), SQLite v5 `content_update_cache` offline reload with timestamp, and `findDependentInstalledMods` removal/disable impact warnings.

## Mandatory Live Real-System Verification (Arch Linux / KohikoDE)

Executed via `/home/nelyvant/hikoLauncher/build/hikoLauncher --data-dir /tmp/hiko-m31-live --verify-m31 <screenshots-dir>` (completely isolated data directory; KohikoDE workspace saved & restored cleanly right around game launch; never modifying `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or `~/.config/kohiko/kohiko.conf`; temporary `/tmp/hiko-m31-live` removed afterward):

| Verification Check | Real Evidence Observed | Result |
|---|---|---|
| **Fabric `1.21.1` Auto-Dependency Resolution + Live Launch #1** | Resolved **Iris Shaders** (`YL57xq9U`) via live `DependencyDialog` → automatically resolved required **Sodium** (`AANobbMI`) → transactionally installed both JARs (`2` files) + Modrinth Resource Pack (`Low Fire.zip`) & Shader Pack (`miniature-shader-2.19.zip`) → launched real Fabric `1.21.1` → confirmed BOTH `iris` AND `sodium` loaded in live game logs (note: resource/shader pack files verified on disk in `resourcepacks/` & `shaderpacks/`; interactive in-game Video Settings menu selection was not clicked automatically) | **PASS** |
| **Forge `1.20.1` Auto-Dependency Resolution + Live Launch #2 (Managed Java 17)** | Resolved **Waystones** (`LOpKHB2A`) via live `DependencyResolutionCoordinator` → automatically resolved required **Balm** (`MBAkmtvl`) → transactionally installed `2` Forge JARs → launched real Forge `1.20.1` with managed Adoptium Java 17 → confirmed BOTH `waystones` AND `balm` loaded in live Forge logs | **PASS** |
| **NeoForge `1.21.1` (`21.1.219`) Auto-Dependency Resolution + Live Launch #3** | Resolved **Waystones** (`LOpKHB2A`) → automatically resolved required **Balm** (`MBAkmtvl`) → transactionally installed `2` NeoForge JARs → launched real NeoForge `1.21.1` → confirmed BOTH `waystones` AND `balm` loaded in live NeoForge logs | **PASS** |
| **Real Compatible Update Check + Persistent Version Pinning** | Installed deliberately older compatible releases **Lithium** (`mc1.21.1-0.15.3-fabric`) and **FerriteCore** (`7.0.2-hotfix-fabric`) into Fabric `1.21.1`, pinned FerriteCore → live `checkUpdatesForProfile()` detected Lithium `0.15.3 -> 0.15.4` (`UpdateAvailable`) AND kept FerriteCore `Pinned` at `7.0.2-hotfix-fabric` while surfacing newer `7.0.3-fabric` | **PASS** |
| **Bulk Update (`Update All`) + Individual Update + Live Launch #4** | Bulk update updated Lithium → `0.15.4+mc1.21.1` (`0` duplicate JARs) while leaving pinned FerriteCore untouched at `7.0.2-hotfix`; unpinned FerriteCore → individual update upgraded FerriteCore → `7.0.3` (`0` duplicate JARs) → launched real Fabric `1.21.1` confirming all 4 mods (`lithium`, `ferritecore`, `iris`, `sodium`) loaded cleanly | **PASS** |
| **Mid-Commit Rollback & Disposable World / Config Preservation** | Exported disposable world `HikoM31World` to ZIP → deleted → re-imported cleanly (`HikoM31World`); injected mid-commit failure at step 0 (`setTestFailAfterStep(0)`) → rolled back cleanly, restoring original mod JAR and preserving `config/hiko_preserve.cfg` and `saves/HikoM31World/level.dat` byte-for-byte | **PASS** |
| **GitHub Real Release JAR Download & Local Inspection (M3.0 Gap Closure)** | Downloaded actual GitHub release asset `lithium-fabric-0.26.4+mc26.3.jar` from `CaffeineMC/lithium` via `GitHubProvider` + `ContentInstallService` → locally parsed via `ContentMetadataParser` (`modId=lithium`, `loader=Fabric`) | **PASS** |
| **Direct HTTPS Artifact Download & Local Inspection (M3.0 Gap Closure)** | Downloaded actual HTTPS JAR `lithium-fabric-0.15.4+mc1.21.1.jar` via `DirectUrlProvider::buildDirectInstallArtifacts` + `ContentInstallService` → locally parsed (`modId=lithium`) | **PASS** |
| **GitLab Live Public Release API Check** | Queried `GitLabProvider` live against `gitlab-org/release-cli` (API v4 reached without error; returned `0` downloadable `.jar`/`.zip` MC-artifact releases because `release-cli` publishes Go binaries). GitLab `.jar`/`.zip` release link & subgroup parsing remains deterministically unit-tested in Suite 50 | **API Reachable (No MC-JAR Repo Tested Live)** |
| **CurseForge Live API Verification** | No personal CurseForge API key configured in host environment (and upstream launcher keys are never reused/extracted). Represented honestly as `Requires Configuration`; CurseForge API parsing, distribution-restriction guards for both install and update, HTML sanitization, and MurmurHash2 fingerprinting verified in Suites 49 & 67 | **Blocked by Configuration (Honest)** |
| **Vanilla `1.21.4` Regression Launch #5 & KohikoDE `DirectoryOpener`** | Real Vanilla `1.21.4` launched cleanly to main menu; `DirectoryOpener::openDirectory()` returned `ok=true` (`Default file manager (pcmanfm via pcmanfm.desktop)`) | **PASS** |
| **Visual Inspection (6 Dark & Light Theme Screenshots)** | Visually inspected all 6 screenshots in [`archives/screenshots-m3.1/`](archives/screenshots-m3.1/): `DependencyDialog` (Iris + Sodium), Browse Dark & Light with updates & `[Pinned]`, `ContentUpdateDialog` (Bulk preview + Markdown changelog), Profile Editor Mods tab, and Settings → Content Sources (`Default Update Release Channels`) | **PASS** |

## Bugs Discovered & Fixed During Milestone 3.1 Verification

1. **`ContentTransactionService::readJournalFile` Use-After-Move (Caught by Suite 62):** Moved `j` into `*out` before checking `!j.transactionId.isEmpty()`, causing crash-recovery journal reads to return `false`; fixed by validating `const bool valid = !j.transactionId.isEmpty();` prior to `std::move(j)`.
2. **`ContentUpdateService::evaluateItemUpdate` Distribution-Restricted Update Masking (Caught by Suite 67):** When an installed CurseForge file was direct-downloadable (`eligible` non-empty) while a newer release had `allowModDistribution == false`, the evaluator returned `UpToDate` instead of `DistributionRestricted`; fixed to check `sawRestrictedNewer` timestamp/version precedence before reporting `UpToDate`.
3. **`ContentTransactionService` & `ContentInstallService::recordProviderAttribution` Missing Attribution (Caught by Live `--verify-m31` & locked by Suite 60):** (a) `ContentTransactionService::validateAndCommit` called `recordProviderAttribution()` before `refreshProfileSync()` had created the new rows in `content_metadata_cache`, and (b) `recordProviderAttribution()` bound default-constructed null `QString()` values (e.g. empty `sourceUrl`) as SQL `NULL` against `NOT NULL` columns. Fixed commit ordering (`refreshProfileSync` → `recordProviderAttribution` → `refreshProfileSync`) and added explicit `nonNull` guards in `ContentInstallService` and `ContentUpdateService`.
4. **GUI Visual Polish (Caught by Screenshot Inspection):** Widened `Proposed`/`Current` version columns in `DependencyDialog` and `ContentUpdateDialog` to prevent version string ellipsis, and compacted `Copy...` / `Folder` labels + toolbar spacing in Profile Editor → Mods so all 10 buttons fit cleanly at `1080px` with zero clipping; re-captured and visually re-verified.

## Known Limitations (Intentional for Milestone 3.1)

- **Ready-Made Modpack Installation & Preset Application:** Scheduled for **Milestone 3.2** (modpacks can be browsed and inspected; installation is honestly deferred).
- **CurseForge Live API Key:** Requires a user-supplied personal CurseForge API key in **Settings → Content Sources**.
- **Microsoft OAuth, Real Local Dedicated Server Hosting, Backup Archiving & Self-Updating:** Remain deferred to upcoming milestones.

## Milestone 3.2 (v0.3.2) Status
- Automated: 84/84 suites, 0 warnings. Live `--verify-m32` passed all steps (see CHANGELOG).
- **Known limitations / honest gaps:** no personal CurseForge API key, so CurseForge is not live-verified; disposable world has a synthetic `level.dat` so world loading in-game, resource-pack and shader activation via GUI were not exercised (Iris/Sodium appear in game log only); running-profile lock during preset apply covered only by automated tests; installed Sodium 0.8.13 shows a "Missing Dep" badge in the installed panel despite launching fine (suspected dependency-analysis false positive, not fixed); the Browse preset selector can clip long names in Dark theme; a downloaded-archive cache folder remains in `cache/modpack_staging` after a Browse install.
- Not implemented: server hosting, Microsoft OAuth, self-update.
