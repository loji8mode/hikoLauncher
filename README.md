# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, simultaneous multi-source content browsing and installed-content management, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, or AI assistants.

## Current Milestone — Real Vanilla Minecraft Installation & Launching (`v0.2.2`, Milestone 2.2)

This repository implements **Milestone 2.2**, delivering the complete real **Vanilla Minecraft Java Edition** installation, verification/repair, offline relaunch, and game launching pipeline behind the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Versions, Custom profiles, Modpacks), search/filter/sort, validated custom icons/covers, safe duplication & two-mode deletion, **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with real **Install & Play / Play / Cancel / Stop Game**, live download progress bar, and live **Downloads** status.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, simultaneous Installed Content panel (reflecting real local files), and prototype catalog/preset UI.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions.
4. **Settings** — Two-pane 15-category Settings featuring real persistent **Local Accounts**, real **Java & Performance** (non-blocking Linux JVM scan, verified Eclipse Adoptium Temurin installer into `shared/java/`, global memory validation, GameMode/MangoHud detection), persisted **Minecraft** launch defaults, real **Offline Mode** (supporting verified offline Vanilla relaunch), and **Storage** (`Schema v2 (Healthy)` + live Mojang metadata cache + KohikoDE-safe PCManFM folder opening).

### Data Safety & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, or system Java installations are ever modified or deleted.**
- Development data is strictly isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` schema v2, shared immutable `shared/{versions,libraries,assets,log_configs,java}/`, isolated mutable `profiles/<uuid>/{game,natives,logs}/`, `media/`, `cache/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates both SQLite/game data and `settings.ini` for safe testing.
- Corrupt or future-schema SQLite databases are preserved intact and never silently deleted or recreated.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21 and Ninja
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `tar` (safe pre-validated Adoptium JRE extraction) and `unzip` (safe pre-validated LWJGL native JAR extraction)

### Build
```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (23 Suites)
```bash
ctest --test-dir build --output-on-failure
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--data-dir <path>` — Use a completely isolated data & settings directory.
- `--verify-vanilla <dir>` — Run the real Vanilla Minecraft `1.21.4` end-to-end install, launch, Main Menu, reuse, offline, repair & PCManFM verification suite.
- `--screenshot-tour <dir>` — Run the automated UI visual verification tour.
- `--preview-startup-update` — Preview the startup update dialog before opening the main window.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Milestone 2.2 architecture, shared immutable cache vs per-profile isolation, Vanilla install/launch pipeline, Prism Launcher reference notes (rev `5c7ad67daa624687dc9a2e798f498af0082216fb`), and KohikoDE `DirectoryOpener` design
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, 23-suite test results, live Vanilla Minecraft `1.21.4` metrics, Main Menu verification, shared reuse, offline relaunch, targeted repair, and graphical KohikoDE PCManFM check
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 2.3
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, native library extraction, shared asset layouts, launch argument building, and offline UUIDv3 identity are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, commit `5c7ad67daa624687dc9a2e798f498af0082216fb`, GPL-3.0-only) and **MultiMC** (Apache-2.0). hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
