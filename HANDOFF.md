# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Overview & Checkpoints

- **Repository:** `https://github.com/loji8mode/hikoLauncher` (official website maintained separately in `gh-pages`; **nothing pushed yet** pending user review)
- **Current Version & Tag:** **`v0.4.1`** — `milestone-4.1-server-mod-compatibility`
- **Milestone 4.1 Local Stage Checkpoints on `main`:**
  - `milestone-4.1a-mod-classification` (`91015ea`) — Rich static Fabric (`fabric.mod.json` `environment`, entrypoints, mixin configs, `depends`/`breaks`/`conflicts`, `provides`, nested `jars`) & Forge/NeoForge (`mods.toml`/`neoforge.mods.toml` `clientSideOnly`, advisory `displayTest`, dependency `side`/`type`, `jarjar`) metadata parsing (`parserVersion = 3`), batched ProviderCache-backed Modrinth lookups (`POST /v2/version_files` + `GET /v2/projects?ids=[...]`, ≤100/request), widget-free `ServerModClassifier` + `ServerModClassificationCoordinator` (8 outcomes, 3 confidence levels, contradiction detection, zero hardcoded mod lists), removal of legacy `kKnownClientOnlyModIds` (`126` suites)
  - `milestone-4.1b-server-dependency-planning` (`61f1ed0`) — Widget-free `ServerCompatibilityService` (`buildServerInstallPlan`, `recommendConfigFilesForIncludedMods`, `analyzeExistingServer`, `analyzeClientServerCompatibility`, 9-category `analyzeStartupFailure`, journaled `executeServerInstallPlanSync` / `executeServerRepairPlanSync` with SHA-512/SHA-1 & ZIP/JAR checks, rollback & startup crash recovery wired into `AppState`) (`132` suites + 50–500 mod benchmarks)
  - `milestone-4.1c-compatibility-gui` (`ca6db6a`) — Upgraded `CreateServerWizard` (7-column automatic analysis table, 7 filters, quick actions, manual override warnings, safe config checklist, Step 3 Installation Plan Confirmation, transactional execution), `ServerCompatibilityDialog` (`Analyze Compatibility`), advisory `ClientServerCompatDialog` (`Client Compatibility...`), and actionable `ServerStartupDiagnostic` banner in `LocalServersPage` (`132` suites)
  - `milestone-4.1-server-mod-compatibility` (`v0.4.1`) — Version bump to `0.4.1`, Suite 133 (v0.4.0 gap closure: settings/account preservation across Schema v9 reload, multi-game tray restore, hidden-launcher server quit protection), peak-RSS & batched-provider-request metrics in Suite 132, UI polish caught via visual inspection (`Confirm && Create Server` mnemonic fix, compact non-clipping `1024×640` Mods toolbar, hidden table row-number gutters), full 4-loader live verification (`--verify-m41` across Fabric `26.3`, Fabric `1.21.1`, Forge `1.20.1`, NeoForge `1.21.1` with real mods, real servers & real multiplayer joins + `0.00%` visible/hidden CPU metrics), 7 visually inspected screenshots, independent source-archive clean build verification, updated docs, clean source archive, and full-history Gitleaks audit (`133` suites)
- **Isolated Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v9**; `servers/<uuid>/server/`; `profiles/<uuid>/{game,natives,logs}/`; `shared/{versions,libraries,assets,log_configs,java,loaders/}/`; `skins/`; `presets/`; `cache/`; `logs/`; overridable with `--data-dir <path>`)
- **Local Source Archives (`archives/`, gitignored):**
  - `archives/hikoLauncher-milestone4.1a-src.tar.gz`
  - `archives/hikoLauncher-milestone4.1b-src.tar.gz`
  - `archives/hikoLauncher-milestone4.1c-src.tar.gz`
  - `archives/hikoLauncher-milestone4.1-src.tar.gz` (Final `v0.4.1` clean source archive — audited zero JARs, DBs, proprietary textures, worlds, credentials, or build artifacts, and independently extracted + built + tested cleanly)
- **Milestone 4.1 Verification Screenshots (`archives/screenshots-m4.1/`, gitignored):**
  - `m41_01_wizard_26_3_analysis_dark.png`, `m41_02_wizard_narrow_1024x640.png`, `m41_03_wizard_plan_confirmation.png`, `m41_04_server_compat_audit_dark.png`, `m41_05_client_server_compat.png`, `m41_06_local_servers_mods_light.png`, `m41_07_local_servers_mods_narrow_1024x640.png`

## 2. Exact Current State (`v0.4.1`)

- **Automatic Server Mod Classification & Dependency Planning Complete:** Zero hardcoded mod lists; static JAR metadata + batched cached Modrinth evidence; 8 explicit outcomes + confidence + structured evidence + contradiction exposure; transitive server-only dependency resolution; journaled transactional execution & startup recovery; existing server audit & confirmed repair; advisory client-to-server compatibility; and 9-category server startup failure diagnostics.
- **Verification Complete:** `133/133` automated suites (`0` compiler warnings, `0` runtime warnings), 50/100/250/500-mod benchmarks (`30 ms` cold / `12 ms` warm at 500 mods), live 4-loader verification (`Fabric 26.3`, `Fabric 1.21.1`, `Forge 1.20.1`, `NeoForge 1.21.1`) with real mods, real dedicated servers, real multiplayer client joins, SHA-1 isolation proofs, `0.00%` visible/hidden CPU measurements, 7 visually inspected screenshots, independent source-archive clean build + test pass, and clean full-history `gitleaks` audit.

## 3. Quick Build, Test & Run Commands

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir build --output-on-failure -V
./build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, servers, profiles, skins, caches, journals, secrets, and `settings.ini`.
- `--verify-m41 <dir>` / `--verify-m41-gui <dir>` — Full Milestone 4.1 real-mod classification, 4-loader server + client verification, CPU metrics & GUI screenshots (run inside `xvfb-run` with an isolated `--data-dir`).
- `--verify-m40d <dir>` / `--verify-tray <dir>` / `--verify-tray-notray <dir>` — Milestone 4.0 dedicated server & native KohikoDE tray verification.

## 4. Next Milestones — Milestone 4.2+ (After User Review & Approval)

1. **Milestone 4.2 — Remote Local Server Sharing, Telemetry & Operations:**
   - ZeroTier / LAN remote-play integration & connection sharing helpers.
   - Real-time server-only CPU/RAM telemetry graphs & player management UI (`ops.json`, `whitelist.json`, `banned-players.json`).
   - Scheduled world/server backups and optional detached server hosting policy.
2. **Future Milestones:**
   - Microsoft OAuth device-code authentication (enabling official online-mode multiplayer accounts without `online-mode=false`).
   - CurseForge live API verification once official API access is approved.
