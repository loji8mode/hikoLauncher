# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic automatic dependency resolution, safe compatible updates, modpack & preset management, custom local account skins, and upcoming integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Milestone — Client Stabilization, Bug Fixes & Custom Local Account Skins (`v0.3.3`, Milestone 3.3)

Milestone 3.3 stabilizes the complete desktop client across Linux desktop environments (including KohikoDE), closes all previous verification gaps, and adds persistent **Custom Local Account Skins** with live interactive 3D preview and real offline-capable in-game skin rendering — while preserving the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge, and Modpack profiles), live synced mod (enabled/total), world, resource pack, and shader counts, validated custom icons/covers, safe duplication & deletion, `Import` / `Export Profile...` (`.hikoprofile.zip` and `.mrpack`), **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with custom skin head avatar, real **Install & Play / Play / Cancel / Stop Game**, and live **Downloads** queue.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, right-eliding **Preset** selector (`Apply` + `Presets ▾` for reusable cross-version/cross-loader presets), **Repo / URL...** button for GitHub/GitLab repository releases, local modpack imports, and direct HTTPS archive imports, debounced live online search across **Modrinth** (and **CurseForge** when configured with a personal user API key), compatibility filtering, async thumbnails (`RemoteMediaCache`), native **Project Details** (`ContentDetailDialog`), **Automatic Dependency Resolution & Transactional Install Preview** (`DependencyDialog`), **Modpack Installation** (`ModpackInstallDialog`), plus the independent right-side **Installed Content** panel with nested Jar-in-Jar & built-in loader dependency analysis, **`Check Updates`**, **`Update All (N)`**, **`[Pinned]`**, per-item release channels, **`ContentUpdateDialog`**, and dependent-mod removal/disable warnings.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions (prototype UI; real local server hosting is scheduled for Milestone 4.0).
4. **Settings** — Two-pane 15-category Settings featuring:
   - **Accounts** — Persistent local accounts with custom PNG skin management (`Classic` 4px / `Slim` 3px arms, automatic `64×32` legacy UV conversion, rotatable 3D preview, safe HTTPS URL import, skin head avatars, and optional offline-capable in-game rendering via GPL-3.0 `CustomSkinLoader`).
   - **Java & Performance** — Non-blocking Linux JVM discovery (Java 8/17/21/25/27+), stale invalid-runtime recovery, and SHA-256-verified Eclipse Adoptium Temurin managed Java installation.
   - **Content Sources** — Provider enable/disable, priority reordering, live async `Test Connection`, owner-only `0600` optional personal CurseForge API key storage, and persistent default update release channels.
   - **Network & ZeroTier** — Real **Offline Mode** (serving cached API/update results honestly without falsely claiming "Up to date"; custom local skins remain fully usable offline).
   - **Storage** — Real XDG paths, `Schema v7 (Healthy)`, live `cache/modpack_staging` disk-usage reporting with **`Clean Temporary Staging`**, and KohikoDE-safe folder opening (`DirectoryOpener`).

### Key Stabilization Fixes in `v0.3.3`
- **Permanent Linux `SIGCHLD` Normalization:** `ProcessSignalGuard::normalizeSigchldForChildProcesses()` normalizes inherited `SIGCHLD=SIG_IGN`, `SA_NOCLDWAIT`, custom handlers, and blocked `SIGCHLD` to `SIG_DFL` (unblocked) before Qt initializes, fixing false `"Java exited with code 0"` and `"Failed to inspect Java archive contents"` errors under desktop launchers (such as KohikoDE) that inherit ignored `SIGCHLD`.
- **Freedesktop Linux Desktop Integration:** Portable `org.hikolauncher.hikoLauncher.desktop` template matching Qt's desktop file ID (`org.hikolauncher.hikoLauncher`), scalable SVG icon installation, CMake `GNUInstallDirs` install rules, and a no-sudo user-local installer (`scripts/install-desktop-entry.sh`).
- **Accurate Local Dependency Analysis:** Added bounded in-memory nested ZIP reading (`META-INF/jars/*.jar` for Fabric `"jars"` and Forge/NeoForge `jarjar`), Fabric `"provides"` aliases, built-in loader components (`mixinextras`, `fmlcore`, `javafmllanguage`, `lowcodelanguage`, `mclanguage`), lenient JSON control-character sanitization, modern Minecraft `26.x` constraint matching, and automatic stale metadata cache invalidation (`parserVersion = 2`) — eliminating false-positive `Missing Dep` warnings on Sodium, Lithium, BCLib, and similar mods.
- **Modpack Staging Cleanup & Browse Preset Elision:** `ModpackService` reliably removes temporary downloaded archives and exposes `Clean Temporary Staging` in Settings → Storage; Browse's preset selector uses `ElidingComboBox` with full-name tooltips and wide popups so long preset names never clip or crowd the toolbar.

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or desktop-environment configuration files are ever modified or deleted.**
- Default data is isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v7**, `provider_secrets.ini` with `0600` permissions when configured, managed custom skins under `skins/<accountId>.png`, shared immutable `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`, isolated mutable `profiles/<uuid>/{game,natives,logs}/`, `presets/<id>/files/`, `cache/{content_icons,remote_media,staging,modpack_staging,journals}/`, `media/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates SQLite, secrets, skins, caches, journals, game data, and `settings.ini` for safe testing.
- **Zero embedded or borrowed API keys:** CurseForge never embeds or extracts third-party keys; optional personal keys are stored exclusively in owner-only `0600` local files, never logged, never cached in SQLite, and never archived.
- **Zero web views & zero AI heuristics:** Dependency solving, update selection, and 3D skin preview rendering are 100% native Qt C++.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21, Ninja, and `pkg-config`
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `zlib` and `minizip`
- `tar` and `unzip`

### Build
```bash
git clone https://github.com/loji8mode/hikoLauncher.git
cd hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (98 Suites + 180-File Benchmark)
```bash
ctest --test-dir build --output-on-failure -V
```

### Launch Application Directly
```bash
./build/hikoLauncher
```

### Optional User-Local Desktop Entry Installation (No `sudo` Required)
```bash
./scripts/install-desktop-entry.sh --exec "$(pwd)/build/hikoLauncher"
# Add --replace-legacy if replacing an older ~/.local/share/applications/hikoLauncher.desktop entry
```

### Optional CLI Flags
- `--data-dir <path>` — Use a completely isolated data, cache, skins, journals, secrets, and settings directory.
- `--verify-sigchld [--test-managed-java25]` — Verify `SIGCHLD` normalization, system Java discovery, and optional isolated managed Java 25 installation.
- `--verify-m33 <dir>` — End-to-end Milestone 3.3 live verification (real Classic & Slim in-game custom skins, offline skin rendering, real Minecraft world creation/export/import/open, active resource pack + Iris shader + datapack, live running-profile lock, `.mrpack` export/import/launch, MC `26.3` Fabric, Forge `1.20.1`, NeoForge `1.21.1`, Vanilla `1.21.4`, KohikoDE `DirectoryOpener`, and GUI screenshots).
- `--verify-m32 <dir>` / `--verify-m31 <dir>` / `--verify-browser <dir>` / `--verify-content <dir>` / `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — Earlier milestone verification runners.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Complete `v0.3.3` architecture (`ProcessSignalGuard`, `LocalSkinService`, nested JAR dependency analysis, `ModpackService`, `PresetService`, `DependencyResolver`, `ContentTransactionService`, SQLite schema v7, and upstream references)
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Unit-Tested vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified `v0.3.3` build, 98-suite test results, live 8-launch verification matrix, and remaining honest limitations
- [CHANGELOG.md](CHANGELOG.md) — Full milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 4.0 (Local Server Management)
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see full license text in [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local mod/pack/world metadata parsing, Modrinth v2 / CurseForge v1 API conventions, dependency/update metadata handling, and modpack manifests are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). Optional offline-capable local account in-game skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) as an explicitly user-confirmed optional runtime mod. hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
