# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, simultaneous multi-source content browsing and installed-content management, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, or AI assistants.

## Current Milestone — Real Account & Java Management (`v0.2.1`, Milestone 2.1)

This repository implements **Milestone 2.1**, adding real persistent local accounts, real Linux Java discovery/compatibility/managed Temurin installation, persistent global & per-profile launch configuration, and a KohikoDE-safe centralized directory opener behind the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Versions, Custom profiles, Modpacks), search/filter/sort, clean empty first-run state, validated custom icons/covers, safe duplication, explicit two-mode deletion, and persistent Bottom Launch Panel displaying the real active account.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, simultaneous Installed Content panel (reflecting real local files), and prototype catalog/preset UI.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions.
4. **Settings** — Two-pane 15-category Settings featuring real persistent **Local Accounts**, real **Java & Performance** (non-blocking Linux JVM scan, executable validation, verified Eclipse Adoptium Temurin installer into `shared/java/`, global memory validation, GameMode/MangoHud detection), persisted **Minecraft** launch defaults, real **Offline Mode**, and **Storage** (`Schema v2 (Healthy)` + live Mojang metadata cache).

### Data Safety & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, or system Java installations are ever modified or deleted.**
- Development data is strictly isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` schema v2, `profiles/<uuid>/game/`, `shared/java/`, `media/`, `cache/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates both SQLite data and `settings.ini` for safe testing.
- Corrupt or future-schema SQLite databases are preserved intact and never silently deleted or recreated.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21 and Ninja
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `tar` (used safely with pre-extraction traversal/symlink validation for Adoptium JRE `.tar.gz` archives)

### Build
```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (17 Suites)
```bash
ctest --test-dir build --output-on-failure
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--data-dir <path>` — Use a completely isolated data & settings directory.
- `--preview-startup-update` — Preview the startup update dialog before opening the main window.
- `--screenshot-tour <dir>` — Run the automated Milestone 2.1 live visual verification tour.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Milestone 2.1 architecture, SQLite v2 schema & v1 → v2 migration, storage authority split, Prism reference notes, and KohikoDE `DirectoryOpener` root cause & design
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, 17-suite test results, live Java discovery, live Adoptium Java 8 install, live KohikoDE PCManFM check, and visual inspection summary
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 2.2
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Java discovery, compatibility rules, and launch configuration are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
