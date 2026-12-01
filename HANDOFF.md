# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoints:** `main` — tags `milestone-1-gui` (`aabbf2a`), `milestone-1.1-gui` (`1238d87`), and `milestone-2.0-profiles` (latest)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Data Directory:** `~/.local/share/hikoLauncher-dev/` (SQLite DB at `database/hiko.sqlite`, schema v1; overridable with `--data-dir <path>`)
- **Isolated Dev Settings Namespace:** `QSettings("hikoLauncher-dev", "hikoLauncher-gui")`
- **Source Archives:**
  - Milestone 1.0: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1-gui-src.tar.gz`
  - Milestone 1.1: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1.1-gui-src.tar.gz`
  - Milestone 2.0: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.0-src.tar.gz`
- **Milestone 2.0 Verification Screenshots:** `/home/nelyvant/hikoLauncher/archives/screenshots-m2.0/`

## 2. Exact Current State

- **Milestone 2.0 (Real Profile Management & Minecraft Version Metadata, `v0.2.0`) is complete, compiled with zero warnings, automated-tested (10 suites), live-network-verified (927 real Mojang versions), and visually verified on Arch Linux / KohikoDE.**
- Real persistent unified profiles live in SQLite (`database/hiko.sqlite`, schema v1) with isolated per-profile mutable directories (`profiles/<uuid>/game/`) and validated managed custom icons/covers (`media/{icons,covers}/`).
- Official Mojang Java Edition version metadata (`version_manifest_v2.json`) is fetched asynchronously via `Qt6::Network`, validated, cached in SQLite + `cache/mojang_version_manifest_v2.json`, and supports offline fallback and cache preservation on network/parse error.
- Home launch target (`selected_launch_profile_id`) and Browse destination (`selected_browse_profile_id`) persist independently in SQLite `app_relations`.
- Real Minecraft installation/downloading, mod loader version metadata, real launching, authentication, live content provider APIs, and real local server processes remain intentionally deferred until Milestone 2.0 is reviewed and approved.

## 3. Quick Build, Test & Run Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional test flags:
- `--data-dir <path>` — Launch against an isolated custom data directory.
- `--screenshot-tour <dir>` — Run the automated Milestone 2.0 visual verification tour.
- `--preview-startup-update` — Preview the startup update dialog.

## 4. Recommended Next Milestone (After User Approves Milestone 2.0)

1. **Milestone 2.1 — Real Vanilla & Loader Installation, Shared Assets/Libraries & Launching (Prism Launcher Backend Integration):**
   - Integrate selected GPL-3.0-only Prism Launcher backend modules/patterns cleanly behind `hiko_core`.
   - Download per-version package metadata (`mc_versions.url` + SHA-1 verification), shared assets, shared libraries, and native LWJGL libraries into `<dataRoot>/shared/`.
   - Add real Fabric Meta / Forge / NeoForge loader metadata services (replacing Milestone 2.0's pending placeholder).
   - Transition profile `install_state` honestly (`NotInstalled` → `Installing` → `Installed` / `NeedsRepair` / `Error`) and implement real Minecraft process launching (local offline accounts first, then Microsoft OAuth device-code auth without reusing Prism branding or secrets) + real `last_played_at` persistence and live Minecraft stdout/stderr log capture.
2. **Milestone 2.2 — Real Multi-Source Content Providers & Deterministic Updates:**
   - Implement real Modrinth, GitHub, GitLab, Hangar, and optional user-key CurseForge providers targeting `browseTargetProfileId`, plus real preset export/import.
3. **Milestone 2.3 — Real Local Dedicated Server Hosting:**
   - Implement `QProcess` server supervisor, real per-server CPU/RAM sampling feeding `ServerResourceGraphWidget`, JAR-based Server Mod Analyzer, safe world copies, and resource protection enforcement.
