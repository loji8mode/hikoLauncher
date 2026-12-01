# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, simultaneous multi-source content browsing and installed-content management, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, or AI assistants.

## Current Milestone — Real Profile Management & Minecraft Version Metadata (`v0.2.0`, Milestone 2.0)

This repository implements **Milestone 2.0**, replacing mock profile management and hardcoded Minecraft version lists with real persistent backend subsystems while preserving the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Versions, Custom profiles, Modpacks), search/filter/sort, clean empty first-run state, validated custom icon & cover images, safe duplication, explicit two-mode deletion, and honest `Not Installed` status.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile` creation, simultaneous right-hand Installed Content panel (reflecting real local files), and prototype catalog/preset UI.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions.
4. **Settings** — Conventional two-pane settings layout (15 categories) including real **Offline Mode** toggle (**Network & ZeroTier**), real XDG paths + SQLite health + live Mojang metadata cache refresh (**Storage**), and inline Accounts UI.

### Data Safety & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, or Prism Launcher data is ever touched.**
- Development data is strictly isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite`, `profiles/<uuid>/game/`, `shared/`, `media/`, `cache/`, `logs/`, `servers/`, `backups/`).
- Application preferences persist in `QSettings("hikoLauncher-dev", "hikoLauncher-gui")`.
- Corrupt or future-schema SQLite databases are preserved intact and never silently deleted or recreated.

## Visual Identity

- **Palette:** Dark neutral default (`#15171A`, `#1C1F23`, `#25292E`) with **White** (`#F0F2F4`), **Mint Green** (`#72D6A0`) for primary actions & active states, and **Sakura Pink** (`#E99ABB`) as a complementary accent.
- **Themes:** Dark (default), Light, and System theme support with live switching in **Settings → Appearance**.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21 and Ninja
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)

### Build
```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests
```bash
ctest --test-dir build --output-on-failure
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--data-dir <path>` — Use a custom isolated data directory (ideal for testing).
- `--preview-startup-update` — Preview the startup update dialog before opening the main window.
- `--screenshot-tour <dir>` — Run the automated Milestone 2.0 live visual verification tour.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Current Milestone 2.0 architecture, SQLite v1 schema, storage authority split, XDG layout, metadata caching, and Milestone 2.1 Prism integration plan
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, test, live Mojang metadata, and visual inspection status
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for future sessions
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)) in preparation for future integration with **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and its **MultiMC** heritage (Apache-2.0). hikoLauncher uses its own independent identity, branding, and UI.
