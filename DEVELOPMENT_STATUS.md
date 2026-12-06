# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-06  
**Current Milestone:** Milestone 4.1 — Automatic Server Mod Classification, Dependency Resolution & Compatibility Validation (`v0.4.1`)  
**Status:** Complete, Automated-Tested (**133 Suites + 180-File & 50/100/250/500-Mod Benchmarks**), Live End-to-End Verified on Arch Linux (**4 Loaders: Fabric `26.3`, Fabric `1.21.1`, Forge `1.20.1`, NeoForge `1.21.1`** with real mods, real dedicated servers, automatic transitive server dependency resolution, real multiplayer client joins, SHA-1 isolation proofs, and visible-vs-hidden CPU % measurement under inherited `SIGCHLD=SIG_IGN`), Visually Inspected (**7 Polished Screenshots** across Dark/Light/Narrow `1024×640`), Independent Source-Archive Build-Verified, & Gitleaks-Audited — Ready for User Review Before Milestone 4.2

---

## 1. Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (KohikoDE), AMD Ryzen 3 3200G (Radeon Vega 8 iGPU), 13.9 GB RAM
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS), `zlib`, `minizip`
- **Build Command:**
  ```bash
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings** (also independently verified by extracting `archives/hikoLauncher-milestone4.1-src.tar.gz` into a clean temporary directory and running full configure + build + `ctest`)
- **Test Command:**
  ```bash
  ctest --test-dir build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` — **133/133 automated suites passed, 0 runtime warnings**:
  - Suites 1–121: All Milestone 2.0–4.0 client persistence, accounts/skins, `SIGCHLD` guard, Java discovery/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, Vanilla/Fabric/Forge/NeoForge launching, nested Jar-in-Jar analysis, 180-archive benchmark, multi-provider browsing, dependency solver, journaled transactions, safe updates/pinning, modpacks, presets, authentic 9-character default skins, 3D Z-buffered skin preview, Browse `Install Missing Dependencies`, native Linux system tray policy, and dedicated server core retained and passing.
  - Suites 122–126 (**Stage 4.1A — Mod Environment Metadata & Classification Engine**):
    - Suite 122: Rich static Fabric metadata (`environment`, entrypoints, bounded mixin JSON `mixins`/`client`/`server` configs, `depends`/`recommends`/`suggests`/`breaks`/`conflicts`, `provides`, nested `jars`) & Forge/NeoForge metadata (`mods.toml`/`neoforge.mods.toml` `clientSideOnly`, advisory `displayTest`, dependency `side`/`type`, `jarjar`).
    - Suite 123: All 8 `ServerModClassification` outcomes (`ConfirmedClientOnly`, `ConfirmedServerOnly`, `ClientAndServerCompatible`, `ServerCompatibleClientOptional`, `EmbeddedDependency`, `UnknownEnvironment`, `Incompatible`, `Conflicting`), 3 confidence levels, zero hardcoded mod lists, graphical server-capable mods (`Distant Horizons`), and client-entrypoint-only ambiguity (`UnknownEnvironment`).
    - Suite 124: Contradictory evidence exposure (provider server-compatible vs local `environment="client"`, project vs specific release mismatch, optional client-only dependency on common mod) & conservative policy.
    - Suite 125: Batched Modrinth lookup chunking (≤100/request), exact SHA-512 identity binding, SQLite `ProviderCache` warm-cache reuse (`0` network requests), and offline classification using local JARs + cache.
    - Suite 126: `kMetadataCacheParserVersion = 3` cache invalidation & removal of legacy `kKnownClientOnlyModIds`.
  - Suites 127–132 (**Stage 4.1B — Server Dependency Planning, Transactions, Audits, Diagnostics & Benchmarks**):
    - Suite 127: Environment-aware server dependency graph (`buildServerInstallPlan`): required/optional/transitive/shared/provided-alias/embedded/built-in components, version constraints, disabled deps, client-only dep filtering, server-only dep resolution, cycles, duplicate mod IDs, and blocking unresolved mandatory conflicts.
    - Suite 128: Safe mod-linked config recommendations (`recommendConfigFilesForIncludedMods`) excluding client-only/shader/keybind configs (`options.txt`, `iris.properties`, `sodium-options.json`).
    - Suite 129: Existing server audit (`analyzeExistingServer`), confirmed repair plan execution, running-server lock protection, and advisory client-to-server compatibility (`analyzeClientServerCompatibility`).
    - Suite 130: 9-category server startup failure diagnostics (`analyzeStartupFailure`: `ClientOnlyModCrash`, `MissingDependency`, `DuplicateModId`, `IncompatibleJava`, `PortAlreadyInUse`, `OutOfMemory`, `EulaNotAccepted`, `CorruptedWorldOrConfig`, `UnknownCrash`).
    - Suite 131: Journaled server install & repair transactions (`executeServerInstallPlanSync`, `executeServerRepairPlanSync`), SHA-512/ZIP verification, mid-commit rollback safety, and startup crash recovery (`recoverInterruptedServerTransactions`).
    - Suite 132: Large-profile scalability benchmarks (`50`, `100`, `250`, `500` mods) measuring cold/warm timings, dependency graph latency, delta RSS, and batched provider request budgets.
  - Suite 133 (**Stage 4.1D — Milestone 4.0 Gap Closure**):
    - Settings & account preservation across Schema v9 reload, multi-game simultaneous tray restoration (stays hidden until final game exits), and hidden-launcher dedicated-server quit confirmation protection.

---

## 2. Live Stage 4.1D Real-Mod Classification & 4-Loader Verification (`--verify-m41`, 738.2 s, Exit Code 0)

All live tests executed in completely isolated `--data-dir` temporary directories inside `xvfb-run` under inherited `SIGCHLD=SIG_IGN` (cleaned up afterward), **never modifying** `~/.minecraft`, `~/.tlauncher`, Prism Launcher, `~/.local/share/hikoLauncher-dev`, system Java, or `~/.config/kohiko/kohiko.conf`.

### 2.1 Primary Real-Mod Classification Results on Minecraft `26.3` Fabric (Zero Hardcoded Lists)

| Real Mod (Minecraft `26.3` Fabric) | Local JAR `environment` | Modrinth `(client, server)` | Classification (Confidence) | Recommended | Verified Behavior |
|---|---|---|---|---|---|
| `Sodium` (`mc26.3-0.9.4-beta.3-fabric`) | `client` | `(required, unsupported)` | **Client-Only (High)** | Excluded | Excluded from server; caught immediately when dropped into `ServerCompatibilityDialog` |
| `Iris` (`1.12.3+26.3-fabric`) | `client` | `(required, unsupported)` | **Client-Only (High)** | Excluded | Excluded from server |
| `ImmediatelyFast` (`1.17.1+26.3-fabric`) | `client` | `(required, unsupported)` | **Client-Only (High)** | Excluded | Excluded from server |
| `CustomSkinLoader` (`15.1-Universal`) | `client` | `(required, unsupported)` | **Client-Only (High)** | Excluded | Excluded from server |
| `Distant Horizons` (`3.4.0-26.3`, graphical LOD mod) | `*` | `(optional, optional)` | **Server (Client Optional) (High)** | **Included** | **Not falsely assumed client-only!** Loaded cleanly on dedicated server |
| `Fabric API` (`0.169.0+26.3`) | `*` | `(optional, optional)` | **Server (Client Optional) (Medium)** | **Included** | Loaded cleanly on dedicated server |
| `Lithium` (`mc26.3-0.26.5-fabric`) | `*` | `(optional, optional)` | **Server (Client Optional) (High)** | **Included** | Loaded cleanly on dedicated server |
| `FerriteCore` (`9.0.0-fabric`) | `*` | `(optional, optional)` | **Server (Client Optional) (High)** | **Included** | Loaded cleanly on dedicated server + matched `config/ferritecore-common.toml` |
| `Waystones` (`26.3.0.4+fabric-26.3`) | `*` | `(required, required)` | **Client & Server (High)** | **Included** | Auto-resolved & downloaded transitive server deps **`Balm` (`26.3.0.4+fabric-26.3`)** + **`Shogi` (`26.3.0.3+fabric-26.3`)** |
| `Ambiguous Local Mod` (client entrypoint only, no `environment`, not on Modrinth) | *(none)* | *(none)* | **Unknown Environment (Low)** | Flagged (Excluded) | Conservatively flagged for user review |

### 2.2 Full 4-Loader Mixed-Profile Dedicated Server + Real Client Multiplayer Matrix

| Part | Target Loader & Version | Auto-Classification & Dependency Resolution Observed | Live Server + Client + Isolation Result |
|---|---|---|---|
| **1** | **Fabric `26.3`** (10-mod mixed profile) | Excluded 4 confirmed client-only mods (`Sodium`, `Iris`, `ImmediatelyFast`, `CustomSkinLoader`) + flagged 1 unknown local mod; included 5 server-safe mods (`Distant Horizons`, `Fabric API`, `Lithium`, `FerriteCore`, `Waystones`); auto-resolved & downloaded 2 transitive server dependencies (`Balm` + `Shogi`) | Dedicated server booted to `Done!`, responded cleanly to console commands **while launcher was hidden to tray**, **real Fabric `26.3` client joined into world**, SHA-1 client profile isolation 100% intact, graceful `stop` exited `0` — **PASS** |
| **2** | **Fabric `1.21.1`** (7-mod mixed profile) | Excluded 4 confirmed client-only mods (`Sodium`, `Iris`, `ImmediatelyFast`, `CustomSkinLoader`); included `Fabric API`, `Lithium`, `Waystones`; auto-downloaded missing `Balm` | Dedicated server booted, **real Fabric `1.21.1` client joined**, SHA-1 client isolation verified — **PASS** |
| **3** | **Forge `1.20.1`** (4-mod mixed profile, Managed Java 17) | Excluded 2 client-only mods (`Embeddium`, `ImmediatelyFast`); included `FerriteCore`, `Waystones`; auto-downloaded missing `Balm` | Managed Java 17 + Forge `--installServer` + `@unix_args.txt` booted, **real Forge `1.20.1` client joined**, SHA-1 client isolation verified — **PASS** |
| **4** | **NeoForge `1.21.1`** (5-mod mixed profile, Java 21) | Excluded 2 client-only mods (`Sodium`, `ImmediatelyFast`) + caught **`Iris` (`1.8.14-beta.1+1.21.1-neoforge`) as `Incompatible (High)`** because its own `META-INF/neoforge.mods.toml` literally declares `minecraft` range `[1.21,1.21.1)` (exclusive of `1.21.1`!); included `FerriteCore`, `Waystones`; auto-downloaded missing `Balm` | NeoForge `--installServer` + `@unix_args.txt` booted, **real NeoForge `1.21.1` client joined**, SHA-1 client isolation verified — **PASS** |

---

## 3. Measured Performance, CPU % & Large-Profile Scalability Benchmarks

### 3.1 Launcher Visible vs Hidden-to-Tray CPU % & Memory (`--verify-m41`, `/proc/self/stat` + `/proc/self/status`)
- **Visible Idle Launcher:** **`0.00%` CPU** (`RSS = 98,828 KB` / `~96.5 MB`)
- **Hidden-to-Tray Launcher (UI refresh suspended):** **`0.00%` CPU** (`RSS = 98,832 KB` / `~96.5 MB`)
- **Dedicated Server While Hidden:** Confirmed responsive to stdin console commands (`say hidden-launcher-server-alive`) with zero interruption while main window was hidden.

### 3.2 Large-Profile Mod Classification & Dependency Planning Benchmarks (Suite 132)

| Profile Size | Cold Classification | Dependency Graph Build | Warm Cached Classification | Delta VmRSS | Max Batched Provider Requests (Cold / Warm) |
|---|---|---|---|---|---|
| **50 mods** | `3 ms` | `0 ms` | `1 ms` | `0 KB` | `2` / `0` |
| **100 mods** | `6 ms` | `0 ms` | `2 ms` | `0 KB` | `2` / `0` |
| **250 mods** | `15 ms` | `0 ms` | `5 ms` | `+492 KB` | `6` / `0` |
| **500 mods** | `30 ms` | `2 ms` | `12 ms` | `+1,676 KB` | `10` / `0` |

---

## 4. Visual Polish Fixes Caught During Screenshot Inspection

Visual inspection of the Stage 4.1D screenshots (`m41_01..07.png`) caught and fixed 3 real UI issues before final checkpointing:
1. **Unescaped Mnemonic (`CreateServerWizard.cpp`):** `"Confirm & Create Server"` rendered as `Confirm _Create Server` → escaped to `"Confirm && Create Server"`.
2. **Narrow `1024×640` Mods Toolbar Clipping (`LocalServersPage.cpp`):** Reorganized Row 1 (`Analyze Compatibility`, `Client Compatibility...`, `Missing Deps (N)`) and Row 2 (`Modrinth...`, `+ Local JAR...`, `Enable / Disable`, `Remove`, `Folder`) so every button fits cleanly at `1024×640` with zero clipping.
3. **Table Column Breathing Room (`CreateServerWizard.cpp`, `ServerCompatibilityDialog.cpp`, `LocalServersPage.cpp`):** Hid vertical row-number gutters on analysis/audit/comparison/mods tables so `Confidence`, `Evidence / Reason`, `Notes`, and `Compatibility / Dependencies` columns remain spacious and readable.

---

## 5. Known Remaining Limitations (Honest)

- **Metadata vs Runtime Protocol Compatibility:** Client-to-server connection compatibility (`Client Compatibility...`) is intentionally diagnostic and advisory; metadata inspection cannot guarantee full runtime multiplayer network packet compatibility when mods omit or misstate metadata.
- **Ambiguous Forge/NeoForge JARs Offline:** Forge/NeoForge JARs that omit `clientSideOnly` and are analyzed completely offline without prior cached provider metadata remain conservatively classified as `Unknown Environment` until reviewed or analyzed with cached/live provider metadata.
- **CurseForge Live API:** Remains implemented and unit-tested, gated cleanly until the user supplies a personal CurseForge API key in **Settings → Content Sources** (zero unauthorized scraping).
- **Online Authentication (`online-mode=true`):** Production servers default to `online-mode=true`; local offline accounts require `online-mode=false` on loopback (`127.0.0.1`) or trusted private LAN until Microsoft OAuth is implemented.
- **Scheduled for Milestone 4.2+:** ZeroTier/LAN remote sharing, UPnP/port forwarding, detached server hosting after launcher exit, live server CPU/RAM telemetry graphs, player management UI (`ops`/`whitelist`/`bans`), scheduled backups, and Microsoft OAuth.
