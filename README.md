# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic automatic dependency resolution, safe compatible content updates, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Milestone — Automatic Dependency Resolution & Safe Content Updates (`v0.3.1`, Milestone 3.1)

This repository implements **Milestone 3.1**, adding a deterministic widget-free `hiko_core` **Automatic Dependency Solver**, **Journaled Transactional Multi-File Content Installer & Crash Recovery Engine**, and **Safe Compatible Content Update & Pinning System** (`DependencyModels`, `DependencyResolver`, `DependencyResolutionCoordinator`, `ContentTransactionService`, `ContentUpdateService`, `ContentUpdateDialog`, upgraded `DependencyDialog`, and additive SQLite **schema v5**) — while preserving the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge), live synced mod (enabled/total), world, resource pack, and shader counts, validated custom icons/covers, safe duplication & deletion, **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with real **Install & Play / Play / Cancel / Stop Game** and live **Downloads** queue tracking Minecraft, online content, and multi-file transaction downloads.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, **Repo / URL...** button for GitHub/GitLab repository releases and direct HTTPS archive imports, debounced live online search across **Modrinth** (and **CurseForge** when configured with a personal user API key), compatibility filtering defaulting to the destination profile, async thumbnails via bounded `RemoteMediaCache`, pagination (`Load More`), native **Project Details** (`ContentDetailDialog`), **Dependency Resolution & Transactional Install Preview** (`DependencyDialog` resolving Main Content + Required Dependencies + Optional Dependencies + Already Satisfied + Conflicts in topological order with bounded backtracking), plus the independent right-side **Installed Content** panel featuring real **`Check Updates`**, **`Update All (N)`**, inline **`Update`** buttons, **`[Pinned]`** indicators, per-item **Pin / Unpin** & **Release Channel** context menus, unified **`ContentUpdateDialog`** (individual & bulk preview with rendered Markdown changelogs), and **dependent-mod warnings** before disabling or removing required libraries.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions (prototype UI pending future `QProcess` server hosting).
4. **Settings** — Two-pane 15-category Settings featuring real persistent **Local Accounts**, real **Java & Performance**, real **Content Sources** (provider enable/disable, priority reordering, live async `Test Connection`, bounded SQLite + disk media cache clearing, owner-only `0600` optional personal CurseForge API key storage, and persistent **Default Update Release Channels**: `Release Only (Recommended)` / `Release + Beta` / `Release + Beta + Alpha`), persisted **Minecraft** defaults, real **Offline Mode** (serving cached API/update results cleanly without falsely claiming "Up to date"), and **Storage** (`Schema v5 (Healthy)` + KohikoDE-safe folder opening).

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or KohikoDE configuration files are ever modified or deleted.**
- Development data is strictly isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v5**, `provider_secrets.ini` with `0600` permissions when configured, shared immutable `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`, isolated mutable `profiles/<uuid>/{game,natives,logs}/`, `cache/{content_icons,remote_media,staging,journals}/`, `media/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates SQLite, secrets, caches, journals, game data, and `settings.ini` for safe testing.
- **Transactional Rollback & Startup Crash Recovery:** Multi-file dependency installs and content updates stage downloads into `cache/staging/`, validate SHA-512/SHA-1 checksums and ZIP/JAR archives, persist `QSaveFile` transaction journals under `cache/journals/txn-*.json`, back up replaced files before moving them (preserving `.jar.disabled` state), automatically roll back all changes on failure, and automatically recover interrupted transactions on startup — leaving existing Minecraft versions, loaders, worlds, and configurations untouched.
- **Zero embedded or borrowed API keys:** CurseForge never embeds or extracts third-party keys; optional personal keys are stored exclusively in owner-only `0600` local files, never logged, never cached in SQLite, and never archived.
- **Zero web views & zero AI heuristics:** Dependency solving and update selection are 100% deterministic; project descriptions and release changelogs render safely inside native Qt widgets.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21, Ninja, and `pkg-config`
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `zlib` and `minizip`
- `tar` and `unzip`

### Build
```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (69 Suites + 180-File Benchmark)
```bash
ctest --test-dir build --output-on-failure -V
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--data-dir <path>` — Use a completely isolated data, cache, journals, secrets, and settings directory.
- `--verify-m31 <dir>` — End-to-end Milestone 3.1 live auto-dependency installation (Fabric/Forge/NeoForge), real compatible individual & bulk updates with version pinning, rollback & world/config preservation, GitHub/GitLab/Direct HTTPS workflows, Vanilla regression, KohikoDE `DirectoryOpener`, and Dark/Light GUI screenshot verification.
- `--verify-browser <dir>` / `--verify-content <dir>` / `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — Earlier milestone regression verification runners.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Milestone 3.1 dependency solver, journaled transaction engine, update & pinning architecture, SQLite schema v5, and Prism Launcher attribution
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, 69-suite test results, live Fabric/Forge/NeoForge/Vanilla verification results, and honest CurseForge/GitLab notes
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 3.2+
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local mod/pack/world metadata parsing, Modrinth v2 / CurseForge v1 API conventions, and dependency/update metadata handling are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, commits `5c7ad67daa624687dc9a2e798f498af0082216fb`, `19b7e82232d4993633a6075bd77506efec4cf298`, and `da6a4bb22b831e35ef7290f608e6a38c40039c4c`, GPL-3.0-only) and **MultiMC** (Apache-2.0). hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.

## Modpacks & Presets (v0.3.2)
Install Modrinth `.mrpack` modpacks from Browse -> Modpacks, import local `.mrpack` / CurseForge `.zip` / `.hikoprofile.zip`, export profiles (`.hikoprofile.zip`, `.mrpack`), and create reusable content presets (Browse top bar) applied to any compatible profile. Modpacks are ordinary independent profiles; presets are not launchable. CurseForge needs your own API key.
