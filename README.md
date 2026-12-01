# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its long-term goal is to combine streamlined Minecraft launching with unified profile management, simultaneous multi-source content browsing and installed-content management, deterministic dependency resolution, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, or AI assistants.

## Current Milestone — GUI & UX Redesign (`v0.1.1-gui`, Milestone 1.1)

This repository currently implements **Milestone 1.1: Complete GUI & UX Redesign**, simplifying top-level navigation to **four permanent pages** while keeping every planned feature cleanly accessible:

1. **Home / Play** — Unified profile library (Versions, Custom profiles, and Modpacks together) + large cover preview + Edit button.
2. **Browse** — Unified content browser and simultaneous right-hand Installed Content manager, destination profile selector, and integrated Presets.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph + compact server list + server creation/editing with profile, preset, and local JAR mod import.
4. **Settings** — Conventional two-pane settings layout (15 categories) with inline Accounts management directly reachable from the bottom launch bar.

- **No existing Minecraft, Prism Launcher, or TLauncher data is touched.**
- Settings persist in an isolated `hikoLauncher-dev` QSettings namespace.
- Real Minecraft downloading, launching, Microsoft authentication, provider API queries, and dedicated server processes remain deferred until the redesigned GUI is reviewed and approved.

## Visual Identity

- **Palette:** Dark neutral default (`#15171A`, `#1C1F23`, `#25292E`) with **White** (`#F0F2F4`), **Mint Green** (`#72D6A0`) for primary actions & active states, and **Sakura Pink** (`#E99ABB`) as a complementary accent.
- **Themes:** Dark (default), Light, and System theme support with live switching in **Settings → Appearance**.
- **Logo:** Replaceable isometric SVG placeholder in `assets/icons/hikolauncher-logo.svg`.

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
- `--screenshot-tour <dir>` — Capture screenshots of all four main pages, light theme, dialogs, and target resolutions.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Current structure and future Prism Launcher / `hiko-core` integration strategy
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every planned feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified build, test, and visual inspection status
- [CHANGELOG.md](CHANGELOG.md) — Milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for future sessions
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)) in preparation for future integration with **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and its **MultiMC** heritage (Apache-2.0). hikoLauncher does not reuse Prism Launcher branding, logos, or API keys.
