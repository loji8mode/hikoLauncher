# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, simultaneous multi-source content browsing and installed-content management, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, or AI assistants.

## Current Milestone — Fabric, Forge & NeoForge Support (`v0.2.3`, Milestone 2.3)

This repository implements **Milestone 2.3**, delivering complete real installation, verification/repair, offline relaunch, manual mod loading, and live game launching for **Vanilla**, **Fabric**, **Forge** (`spec >= 1`), and **NeoForge** (`spec >= 1`) behind the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge), search/filter/sort, validated custom icons/covers, safe duplication & deletion, **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with real **Install & Play / Play / Cancel / Stop Game**, distinct loader installation phases, and live **Downloads** status.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile` (with real Fabric/Forge/NeoForge version metadata), simultaneous Installed Content panel (reflecting real local files), and prototype catalog/preset UI.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions.
4. **Settings** — Two-pane 15-category Settings featuring real persistent **Local Accounts**, real **Java & Performance** (non-blocking Linux JVM scan, verified Eclipse Adoptium Temurin installer into `shared/java/`, loader-aware Java selection, global memory validation, GameMode/MangoHud detection), persisted **Minecraft** defaults, real **Offline Mode**, and **Storage** (`Schema v2 (Healthy)` + live Mojang metadata cache + KohikoDE-safe PCManFM folder opening).

### Data Safety & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or KohikoDE configuration files are ever modified or deleted.**
- Development data is strictly isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` schema v2, shared immutable `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`, isolated mutable `profiles/<uuid>/{game,natives,logs}/`, `media/`, `cache/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates both SQLite/game data and `settings.ini` for safe testing.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21 and Ninja
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `tar` (safe pre-validated Adoptium JRE extraction) and `unzip` (safe pre-validated LWJGL native & Forge/NeoForge installer resource extraction)

### Build
```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (32 Suites)
```bash
ctest --test-dir build --output-on-failure
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--data-dir <path>` — Use a completely isolated data & settings directory.
- `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — End-to-end real Minecraft launch & screenshot verification suites.
- `--screenshot-tour <dir>` / `--preview-startup-update` — UI verification helpers.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Milestone 2.3 unified mod loader architecture, official metadata sources, `ForgeInstallerProcessor`, shared storage layout, loader-aware Java rules, and Prism Launcher attribution
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, 32-suite test results, and full live Fabric/Forge/NeoForge/Vanilla verification matrix
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 2.4
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging (`LaunchProfile`), native library extraction, shared asset layouts, launch argument building, and offline UUIDv3 identity are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, commit `5c7ad67daa624687dc9a2e798f498af0082216fb`, GPL-3.0-only) and **MultiMC** (Apache-2.0). hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
