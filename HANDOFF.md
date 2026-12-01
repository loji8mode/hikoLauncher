# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoints:** `main` — tags `milestone-1-gui` (`aabbf2a`) and `milestone-1.1-gui` (latest)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Settings Namespace:** `QSettings("hikoLauncher-dev", "hikoLauncher-gui")`
- **Source Archives:**
  - Milestone 1: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1-gui-src.tar.gz`
  - Milestone 1.1: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1.1-gui-src.tar.gz`
- **Milestone 1.1 Verification Screenshots:** `/home/nelyvant/hikoLauncher/archives/screenshots-m1.1/`

## 2. Exact Current State

- **Milestone 1.1 (Complete GUI & UX Redesign) is finished, compiled with zero warnings, unit-tested, and visually verified on Arch Linux / KohikoDE.**
- The GUI uses **only four permanent main navigation tabs** (**Home / Play**, **Browse**, **Local Servers**, **Settings**) plus a persistent compact **Bottom Launch Panel** whose clickable account control navigates directly to **Settings → Accounts**.
- All previously planned features (versions, instances, modpacks, presets, downloads, backups, accounts, diagnostics, server mod analysis, server mod import) are integrated cleanly without extra top-level tabs.
- No real backend downloading, launching, authentication, API requests, or server processes have been started — wait for user review and approval before starting Milestone 2.

## 3. Quick Build & Test Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

## 4. Recommended Next Development Phases (After User Approves Milestone 1.1)

1. **Phase 2A — Core Persistence & Prism Launcher Foundation:**
   - Initialize SQLite schema in `hiko_core` (`Qt6::Sql`) inside `~/.local/share/hikoLauncher/`.
   - Integrate selected Prism Launcher backend modules (`GPL-3.0-only`) for Mojang metadata, shared immutable libraries/assets, Java discovery/Adoptium installation, mod loaders, and launching.
   - Wire Local offline launching first, then Microsoft OAuth device-code authentication.
2. **Phase 2B — Real Unified Profiles, Multi-Source Browse & Deterministic Updates:**
   - Bind unified profiles (`HomePlayPage` + `InstanceVersionEditorDialog`) to isolated per-profile mutable directories (`mods/`, `saves/`, `config/`, `resourcepacks/`, `shaderpacks/`).
   - Implement real `ResourceProvider` plugins (Modrinth, GitHub, GitLab, Hangar, optional user-key CurseForge), canonical matching, version/loader-preserving updates, and preset export/import.
3. **Phase 2C — Real Local Dedicated Server Hosting:**
   - Implement `QProcess` server supervisor, real per-server CPU/RAM metrics feeding `ServerResourceGraphWidget`, live console I/O, safe world copy, JAR-based Server Mod Analyzer, LAN/ZeroTier networking, and resource protection enforcement.
4. **Phase 2D — Backups, CLI (`hiko-cli`), and In-Place Updater:**
   - Real archive backups/restores with rollback snapshots, headless CLI subcommands, and signed atomic startup updates.
