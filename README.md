# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its long-term goal is to combine streamlined Minecraft launching with deep instance management, unified multi-source content browsing, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, or AI assistants.

## Current Milestone — GUI Foundation (`v0.1.0-gui`)

This repository currently implements **Milestone 1: Complete Interactive GUI Foundation**.
All planned pages, editors, wizards, dialogs, context menus, dark/light/system themes, and system tray integration are built and interactive against isolated mock datasets and read-only system probes.

- **No existing Minecraft, Prism Launcher, or TLauncher data is touched.**
- Settings persist in an isolated `hikoLauncher-dev` QSettings namespace.
- Real Minecraft downloading, launching, Microsoft authentication, API queries, and dedicated server processes are intentionally deferred until the GUI foundation is reviewed and approved.

## Visual Identity

- **Palette:** Dark neutral default (`#15171A`, `#1C1F23`, `#25292E`) with balanced **White** (`#F0F2F4`), **Mint Green** (`#72D6A0`), and **Sakura Pink** (`#E99ABB`) accents.
- **Themes:** Dark (default), Light, and System theme support with live switching and accent balance options.
- **Logo:** Temporary replaceable isometric SVG placeholder in `assets/icons/hikolauncher-logo.svg`.

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21 and Ninja
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`)

### Build
```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Unit Tests
```bash
ctest --test-dir build --output-on-failure
```

### Launch Application
```bash
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional CLI flags:
- `--preview-startup-update` — Preview the startup update dialog before opening the main window.
- `--screenshot-tour <dir>` — Capture screenshots of all pages, themes, dialogs, and target resolutions.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Current structure and future Prism Launcher / `hiko-core` integration strategy
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every planned feature
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, test, and visual inspection status
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for future sessions
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)) in preparation for future integration with **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and its **MultiMC** heritage (Apache-2.0). hikoLauncher does not reuse Prism Launcher branding, logos, or API keys.
