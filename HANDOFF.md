# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoints:** `main` — tags `milestone-1-gui` (`aabbf2a`), `milestone-1.1-gui` (`1238d87`), `milestone-2.0-profiles` (`b152a21`), `milestone-2.1-accounts-java` (`316fef1`), `milestone-2.2-vanilla-launch` (`0dce5db`), `milestone-2.3a-fabric` (`ee64cd9`), and `milestone-2.3b-forge` (latest)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Data Directory:** `~/.local/share/hikoLauncher-dev/` (SQLite DB at `database/hiko.sqlite`, schema v2; shared immutable game files in `shared/{versions,libraries,assets,log_configs,java}/`; per-profile data in `profiles/<uuid>/{game,natives,logs}/`; overridable with `--data-dir <path>` which also isolates `settings.ini`)
- **Isolated Dev Settings Namespace:** `QSettings("hikoLauncher-dev", "hikoLauncher-gui")`
- **Source Archives:**
  - Milestone 1.0: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1-gui-src.tar.gz`
  - Milestone 1.1: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1.1-gui-src.tar.gz`
  - Milestone 2.0: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.0-src.tar.gz`
  - Milestone 2.1: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.1-src.tar.gz`
  - Milestone 2.2: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.2-src.tar.gz`
  - Milestone 2.3A (Fabric): `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.3a-src.tar.gz`
  - Milestone 2.3B (Forge): `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.3b-src.tar.gz`
- **Milestone 2.3A/2.3B Verification Screenshots:** `/home/nelyvant/hikoLauncher/archives/screenshots-m2.3a/`, `/home/nelyvant/hikoLauncher/archives/screenshots-m2.3b/`

## 2. Exact Current State

- **Milestone 2.2 (Real Vanilla Minecraft Installation and Launching, `v0.2.2`) is complete, compiled with zero warnings, verified with 23 automated test suites, live end-to-end verified on Arch Linux / KohikoDE reaching the real Vanilla Minecraft `1.21.4` Main Menu, and visually inspected.**
- Complete official Mojang per-version metadata parser (`MinecraftMetadata`) supporting modern `arguments` + legacy `minecraftArguments`, Linux platform/feature rules, libraries, natives, and asset indexes.
- Reusable bounded-concurrency async `DownloadManager` with canonical deduplication, streaming SHA-1/size verification, atomic temp publish, retry, cancel, and live integration into the compact Downloads UI (zero fake tasks).
- Shared immutable Minecraft cache (`shared/{versions,libraries,assets,log_configs}/`) reused across profiles (`0 B` duplicate downloads), isolated per-profile mutable `game/` + `natives/` + `logs/latest.log`, non-destructive targeted `Verify / Repair Files`, safe native JAR extraction, and legacy virtual/resources asset reconstruction (`ArchiveExtractor`).
- Structured `MinecraftLaunchBuilder` (RFC 4122 UUIDv3 offline identity, placeholder validation, token redaction, `gamemoderun`/`mangohud` wrappers) + `MinecraftLauncherService` (`QProcess` execution, Log4j2 XML log decoding, confirmed readiness before `Running`/`last_played_at`, child-safe `Stop Game`, verified Offline Mode relaunch, deterministic crash diagnostics).
- Mod loaders (Fabric/Forge/NeoForge), Microsoft OAuth, live content provider downloads, dependency resolution, and real local server hosting remain intentionally deferred until Milestone 2.2 is reviewed and approved.

## 3. Quick Build, Test & Run Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional flags:
- `--data-dir <path>` — Launch with completely isolated SQLite DB, shared cache, profiles, media, and `settings.ini`.
- `--verify-vanilla <dir>` — Run the full real Vanilla Minecraft `1.21.4` end-to-end verification & screenshot suite.
- `--screenshot-tour <dir>` — Run the UI verification screenshot tour.
- `--preview-startup-update` — Preview the startup update dialog.

## 4. Recommended Next Milestones (After User Approves Milestone 2.2)

1. **Milestone 2.3 — Real Mod Loader Metadata & Installation (Fabric / Forge / NeoForge):**
   - Integrate real Fabric Meta, Forge, and NeoForge metadata & loader installation cleanly into `MinecraftMetadata`, `DownloadManager`, `MinecraftLaunchBuilder`, and `MinecraftLauncherService`.
2. **Milestone 2.4+ — Microsoft OAuth, Real Multi-Source Content Providers (Modrinth / CurseForge), Deterministic Dependency Resolution & Real Local Dedicated Server Hosting.**
