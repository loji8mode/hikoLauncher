# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoint:** `main` (local repository initialized; no remote pushed)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Settings Namespace:** `QSettings("hikoLauncher-dev", "hikoLauncher-gui")`
- **Source Archive:** `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1-gui-src.tar.gz`

## 2. Exact Current State

- **Milestone 1 (Complete GUI Foundation) is finished, compiled, unit-tested, and visually verified.**
- All 9 primary pages, 14 settings categories, and all secondary editors/wizards/dialogs described in the master specification exist and are interactive against mock data in `src/core/AppState.cpp` and `src/core/MockData.cpp`.
- No real Minecraft downloading, launching, authentication, API requests, or local server processes have been started yet — per user instructions, **wait for user GUI inspection and feedback before starting Milestone 2**.

## 3. Quick Build & Test Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/hikoLauncher
```

## 4. Recommended Next Development Phases (After User Approves GUI)

1. **Phase 2A — Core Persistence & Prism Launcher Foundation:**
   - Initialize SQLite schema in `hiko_core` (`Qt6::Sql`) inside an isolated `~/.local/share/hikoLauncher/` data directory.
   - Clone/vendor or link the selected Prism Launcher backend modules (`GPL-3.0-only`) for Mojang version metadata, Java discovery/auto-install, asset/library downloading, and the step-based launch pipeline.
   - Wire real **Local Account** launching first, then **Microsoft OAuth device-code** authentication.
2. **Phase 2B — Real Instance & Version Management + Unified Content Providers:**
   - Bind `InstancesPage`, `VersionsPage`, and `InstanceVersionEditorDialog` to real filesystem folders (`saves/`, `mods/`, `resourcepacks/`, `shaderpacks/`, `datapacks/`, `servers.dat`).
   - Implement real `ResourceProvider` plugins starting with **Modrinth**, **GitHub**, **Hangar**, and optional user-key **CurseForge**, plus deterministic dependency resolution and canonical project matching.
3. **Phase 2C — Real Local Dedicated Server Hosting:**
   - Implement `QProcess`-backed dedicated server supervisor, live console I/O, `server.properties` management, safe world copying, real JAR/metadata **Server Mod Analyzer**, LAN/ZeroTier status integration, and real RAM/CPU resource protection enforcement.
4. **Phase 2D — Backups, CLI (`hiko-cli`), and In-Place Updater:**
   - Real archive backup/restore with rollback snapshots, headless CLI commands, and signed atomic startup updates.
