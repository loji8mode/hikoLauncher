# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoints:** `main` — tags `milestone-1-gui` (`aabbf2a`), `milestone-1.1-gui` (`1238d87`), `milestone-2.0-profiles` (`b152a21`), and `milestone-2.1-accounts-java` (latest)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Data Directory:** `~/.local/share/hikoLauncher-dev/` (SQLite DB at `database/hiko.sqlite`, schema v2; overridable with `--data-dir <path>` which also isolates `settings.ini`)
- **Isolated Dev Settings Namespace:** `QSettings("hikoLauncher-dev", "hikoLauncher-gui")`
- **Source Archives:**
  - Milestone 1.0: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1-gui-src.tar.gz`
  - Milestone 1.1: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone1.1-gui-src.tar.gz`
  - Milestone 2.0: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.0-src.tar.gz`
  - Milestone 2.1: `/home/nelyvant/hikoLauncher/archives/hikoLauncher-milestone2.1-src.tar.gz`
- **Milestone 2.1 Verification Screenshots:** `/home/nelyvant/hikoLauncher/archives/screenshots-m2.1/`

## 2. Exact Current State

- **Milestone 2.1 (Real Account and Java Management, `v0.2.1`) + KohikoDE Directory-Opening Fix is complete, compiled with zero warnings, verified with 17 automated test suites, live-verified on Arch Linux / KohikoDE, and visually inspected.**
- Real persistent local accounts (`AccountRepository`, SQLite schema v2) with MC username validation, default/active persistence, per-profile overrides, safe deleted-reference cleanup, and honest empty first-run state.
- Real asynchronous Linux Java discovery & executable probing (`JavaRuntimeService`), official Mojang per-version `javaVersion` caching (`mc_version_java_reqs`) + documented Prism-informed fallback rules, automatic & manual compatibility selection, and verified Eclipse Adoptium Temurin JRE installation (`JavaInstallerService`, SHA-256 + safe tar extraction into `shared/java/`).
- Real persistent global & per-profile launch configuration (`LaunchConfig`) with memory validation, structured JVM argument tokenization, and live `EffectiveLaunchConfig` summary ready for Milestone 2.2.
- Centralized KohikoDE-safe `DirectoryOpener` wired to all folder buttons across the app and live-verified opening PCManFM on KohikoDE X11.
- Real Minecraft binary/asset/library downloading, Vanilla launching, mod loader installation, Microsoft OAuth, live content providers, and local server `QProcess` hosting remain intentionally deferred until Milestone 2.1 is reviewed and approved.

## 3. Quick Build, Test & Run Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional flags:
- `--data-dir <path>` — Launch with completely isolated SQLite DB, profile directories, cache, media, and `settings.ini`.
- `--screenshot-tour <dir>` — Run the Milestone 2.1 automated visual verification tour.
- `--preview-startup-update` — Preview the startup update dialog.

## 4. Recommended Next Milestones (After User Approves Milestone 2.1)

1. **Milestone 2.2 — Real Vanilla Minecraft Installation & First Real Launch:**
   - Download official Mojang per-version package JSON, client JAR, shared immutable assets & libraries into `shared/{versions,assets,libraries}/`, extract LWJGL natives safely, verify SHA-1 checksums.
   - Construct structured launch arguments directly from `EffectiveLaunchConfig` (no shell concatenation) and launch real Vanilla Minecraft using local offline accounts, capturing live stdout/stderr into Profile Logs and updating `install_state` & `last_played_at`.
2. **Milestone 2.3 — Real Mod Loader Metadata & Installation (Fabric / Forge / NeoForge):**
   - Integrate real Fabric Meta, Forge, and NeoForge metadata & loader installation cleanly into the unified profile pipeline.
3. **Milestone 2.4+ — Microsoft OAuth, Real Multi-Source Content Providers & Real Local Dedicated Server Hosting.**
