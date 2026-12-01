# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source content browsing, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, or AI assistants.

## Current Milestone — Real Installed Content Management (`v0.2.4`, Milestone 2.4)

This repository implements **Milestone 2.4**, replacing all remaining mock installed-content lists with a unified, widget-free `hiko_core` **Installed Content Management** system (`InstalledContentService`, `ContentMetadataParser`, `ContentArchiveReader`, SQLite schema v3 `content_metadata_cache`) shared across **Browse**, the **Profile Editor**, and **Home** — while preserving the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge), live real mod (enabled/total), world, resource pack, and shader counts synced from `InstalledContentService`, validated custom icons/covers, safe duplication & deletion, **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with real **Install & Play / Play / Cancel / Stop Game**.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, honest **Preview Catalog** banner on the left pane (until online Modrinth/CurseForge providers are integrated), and a **real Installed Content panel** on the right (independent category switcher across Mods, Shaders, Resource Packs, World-Specific Data Packs, Worlds, and Legacy Texture Packs; real extracted icons, reversible `.jar` ↔ `.jar.disabled` toggles, search, drag-and-drop import, bulk enable/disable/copy/remove, details & SHA-1/SHA-512 fingerprints, `Refresh`, and KohikoDE-safe `Folder` opening).
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions (prototype UI pending future `QProcess` server hosting).
4. **Settings** — Two-pane 15-category Settings featuring real persistent **Local Accounts**, real **Java & Performance** (non-blocking Linux JVM scan, verified Eclipse Adoptium Temurin installer into `shared/java/`, loader-aware Java selection, global memory validation, GameMode/MangoHud detection), persisted **Minecraft** defaults, real **Offline Mode**, and **Storage** (`Schema v3 (Healthy)` + live Mojang metadata cache + KohikoDE-safe PCManFM folder opening).

### Data Safety & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or KohikoDE configuration files are ever modified or deleted.**
- Development data is strictly isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` schema v3, shared immutable `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`, isolated mutable `profiles/<uuid>/{game,natives,logs}/`, `media/`, `cache/content_icons/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates both SQLite/game data and `settings.ini` for safe testing.
- **Zero mod code execution:** All mod, pack, and world metadata is parsed in-process using bounded native `minizip` and `zlib` readers with strict path-traversal, symlink, file-count, and uncompressed byte limits. Running profiles are locked against content modification while Minecraft is active.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21, Ninja, and `pkg-config`
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `zlib` and `minizip` (native in-process ZIP/JAR & GZip NBT archive handling)
- `tar` (safe pre-validated Adoptium JRE extraction) and `unzip` (safe pre-validated LWJGL native & Forge/NeoForge installer resource extraction)

### Build
```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (44 Suites + 180-File Benchmark)
```bash
ctest --test-dir build --output-on-failure -V
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--data-dir <path>` — Use a completely isolated data & settings directory.
- `--verify-content <dir>` — End-to-end Milestone 2.4 real installed content management, mod enable/disable live Fabric launch, external drop watcher, packs, worlds, datapacks & GUI screenshot verification.
- `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — End-to-end real Minecraft launch & screenshot verification suites.
- `--screenshot-tour <dir>` / `--preview-startup-update` — UI verification helpers.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Milestone 2.4 installed-content architecture, SQLite schema v3 cache, future online provider integration contract, bounded archive/NBT parsing, and Prism Launcher attribution
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, 44-suite test results, 180-file benchmark metrics, and full live Milestone 2.4 verification results
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 3.0+
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, and local mod/pack/world metadata parsing conventions are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, commits `5c7ad67daa624687dc9a2e798f498af0082216fb` and `19b7e82232d4993633a6075bd77506efec4cf298`, GPL-3.0-only) and **MultiMC** (Apache-2.0). hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
