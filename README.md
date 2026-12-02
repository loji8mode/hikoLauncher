# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Milestone — Real Unified Content Browser (`v0.3.0`, Milestone 3.0)

This repository implements **Milestone 3.0**, replacing the demonstration catalog in **Browse** with a genuinely functional, widget-free `hiko_core` **Unified Online Content Browser** (`ContentBrowserManager`, `ContentProviderRegistry`, `ModrinthProvider`, `CurseForgeProvider`, `GitHubProvider`, `GitLabProvider`, `DirectUrlProvider`, `ProviderCache`, `RemoteMediaCache`, `ContentInstallService`, and SQLite **schema v4**) — while preserving the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge), live synced mod (enabled/total), world, resource pack, and shader counts, validated custom icons/covers, safe duplication & deletion, **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with real **Install & Play / Play / Cancel / Stop Game** and live **Downloads** queue tracking both Minecraft & online content downloads.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, **Repo / URL...** button for GitHub/GitLab repository releases and direct HTTPS archive imports, debounced live online search across **Modrinth** (and **CurseForge** when configured with a personal user API key), compatibility filtering defaulting to the destination profile (with manual filter overrides clearly flagged), async thumbnails via bounded `RemoteMediaCache`, pagination (`Load More`), native **Project Details** (`ContentDetailDialog` with safe Markdown/plain rendering, gallery preview, release picker, declared dependency inspection, and verified source switcher — zero web views), **Download & Install** confirmation (`DependencyDialog`) with SHA-512/SHA-1/ZIP verification, collision protection, and running-profile lock, plus the independent right-side **Installed Content** panel synced live via `InstalledContentService` & SHA-512 hash attribution.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions (prototype UI pending future `QProcess` server hosting).
4. **Settings** — Two-pane 15-category Settings featuring real persistent **Local Accounts**, real **Java & Performance**, real **Content Sources** (provider enable/disable, priority reordering, live async `Test Connection`, bounded SQLite + disk media cache clearing, owner-only `0600` optional personal CurseForge API key storage, and honest `Requires Configuration` / `Not Implemented` states), persisted **Minecraft** defaults, real **Offline Mode** (serving cached API results cleanly offline), and **Storage** (`Schema v4 (Healthy)` + KohikoDE-safe folder opening).

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or KohikoDE configuration files are ever modified or deleted.**
- Development data is strictly isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v4**, `provider_secrets.ini` with `0600` permissions when configured, shared immutable `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`, isolated mutable `profiles/<uuid>/{game,natives,logs}/`, `cache/{content_icons,remote_media,staging}/`, `media/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates SQLite, secrets, caches, game data, and `settings.ini` for safe testing.
- **Zero embedded or borrowed API keys:** CurseForge never embeds or extracts third-party keys; optional personal keys are stored exclusively in owner-only `0600` local files, never logged, never cached in SQLite, and never archived.
- **Zero web views & strict HTTPS:** Project descriptions render safely inside native Qt widgets (`<script>`, `<style>`, `<iframe>` stripped); every remote download enforces HTTPS, stages to `cache/staging/`, validates SHA-512/SHA-1 checksums and ZIP/JAR structure, inspects metadata locally, refuses silent file overwrites, and locks running profiles.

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

### Run Automated Tests (53 Suites + 180-File Benchmark)
```bash
ctest --test-dir build --output-on-failure -V
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--data-dir <path>` — Use a completely isolated data, cache, secrets, and settings directory.
- `--verify-browser <dir>` — End-to-end Milestone 3.0 live content browser, Modrinth/GitHub downloads, SHA-512 hash identification, offline cache, Fabric/Forge/NeoForge/Vanilla real launches (incl. Forge & NeoForge enable/disable cycles), and Dark/Light GUI screenshot verification.
- `--verify-content <dir>` / `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — Earlier milestone regression verification runners.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Milestone 3.0 unified provider architecture, SQLite schema v4, provider capability matrix, security guarantees, and Prism Launcher attribution
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, 53-suite test results, live Modrinth/GitHub/Minecraft verification results, and honest CurseForge live-test note
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 3.1+
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local mod/pack/world metadata parsing, and Modrinth v2 / CurseForge v1 API conventions are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, commits `5c7ad67daa624687dc9a2e798f498af0082216fb` and `19b7e82232d4993633a6075bd77506efec4cf298`, GPL-3.0-only) and **MultiMC** (Apache-2.0). hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
