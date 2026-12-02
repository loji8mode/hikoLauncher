# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoints:** `main` (local only; never pushed remotely) — tags:
  - `milestone-1-gui` (`aabbf2a`) … `milestone-2.4-local-content` (`3f2696c`, `v0.2.4`)
  - `milestone-3.0a-provider-core` (`4013f14`) … `milestone-3.0-content-browser` (`b7a8199`, `v0.3.0`)
  - `milestone-3.1a-dependency-resolver` (`8b01c88`)
  - `milestone-3.1b-dependency-install` (`5f3e61f`)
  - `milestone-3.1c-content-updates` (`64ad3fc`)
  - `milestone-3.1-dependencies-updates` (latest, `v0.3.1`)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v5**; `provider_secrets.ini` `0600` when CurseForge key configured; `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`; `profiles/<uuid>/{game,natives,logs}/`; `cache/{content_icons,remote_media,staging,journals}/`; overridable with `--data-dir <path>` which also isolates `settings.ini`)
- **Source Archives (`/home/nelyvant/hikoLauncher/archives/`):**
  - `hikoLauncher-milestone1-gui-src.tar.gz` … `hikoLauncher-milestone3.0-src.tar.gz`
  - `hikoLauncher-milestone3.1a-src.tar.gz`, `hikoLauncher-milestone3.1b-src.tar.gz`, `hikoLauncher-milestone3.1c-src.tar.gz`
  - `hikoLauncher-milestone3.1-src.tar.gz` (Final Milestone 3.1 `v0.3.1`)
- **Milestone 3.1 Verification Screenshots:**
  - `/home/nelyvant/hikoLauncher/archives/screenshots-m3.1/` (6 visually inspected Dark & Light theme screenshots: `DependencyDialog` Iris+Sodium preview, Browse Dark & Light with updates & `[Pinned]`, `ContentUpdateDialog` Bulk preview + Markdown changelog, Profile Editor Mods tab, and Settings → Content Sources release-channel selector)

## 2. Exact Current State (`v0.3.1`)

- **Milestone 3.1 (Automatic Dependency Resolution & Safe Content Updates, `v0.3.1`) is complete, compiled with zero warnings, verified with 69 automated test suites + 180-archive benchmark, live end-to-end verified on Arch Linux / KohikoDE, and visually inspected.**
- Deterministic backtracking **Dependency Resolver** (`DependencyResolver` + async `DependencyResolutionCoordinator`) and grouped **`DependencyDialog`** automatically resolve and install required dependencies (plus checkable optional dependencies) across Fabric, Forge, and NeoForge.
- Journaled **Transactional Multi-File Engine** (`ContentTransactionService`) handles staging, SHA-512/SHA-1/ZIP validation, backup-before-replace preserving `.jar.disabled` state, automatic full rollback on failure, and startup crash recovery (`cache/journals/txn-*.json`).
- **Safe Compatible Content Updates** (`ContentUpdateService` + `ContentUpdateDialog`, SQLite **schema v5** `content_pins` & `content_update_cache`) support individual & bulk `Update All` resolved together as one graph, persistent version pinning (`[Pinned]`), global & per-item Release/Beta/Alpha channel preferences, rendered Markdown changelogs, offline cached reload, honest `UnknownSource`/`ManualOnly`/`DistributionRestricted`/`UnavailableOffline` reporting, and dependent-mod disable/remove warnings in both Browse and Profile Editor.
- Live verification passed 5 real Minecraft launches (Fabric `1.21.1` Iris+Sodium auto-dep, Forge `1.20.1` Waystones+Balm auto-dep with managed Java 17, NeoForge `1.21.1` Waystones+Balm auto-dep, Fabric `1.21.1` post-update after bulk+pinned+individual Lithium/FerriteCore updates, and Vanilla `1.21.4` regression), mid-commit rollback + world/config preservation, actual GitHub & Direct HTTPS JAR downloads + local inspection, disposable world Export/Delete/Re-Import, and KohikoDE `DirectoryOpener`.
- Intentionally deferred to upcoming milestones: ready-made modpack installation (`.mrpack` / CurseForge) & preset application (**Milestone 3.2**), Microsoft OAuth, real local dedicated server `QProcess` hosting, and automated backup archiving.

## 3. Quick Build, Test & Run Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure -V
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, caches, journals, secrets, profiles, media, and `settings.ini`.
- `--verify-m31 <dir>` — Real Milestone 3.1 live auto-dependency install, compatible updates, pinning, bulk updates, rollback, GitHub/Direct HTTPS JAR downloads, Fabric/Forge/NeoForge/Vanilla launches, and Dark/Light screenshots.
- `--verify-browser <dir>` / `--verify-content <dir>` / `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>`.

## 4. Recommended Next Milestones (After User Approves Milestone 3.1)

1. **Milestone 3.2 — Ready-Made Modpack Installation (`.mrpack` / CurseForge Manifests) & Preset Application** (building directly on `ContentTransactionService`, `DependencyResolver`, `ContentBrowserManager`, and `InstalledContentService`).
2. **Future — Microsoft OAuth Authentication, Real Local Dedicated Server `QProcess` Hosting, and Automated Backups.**

## Current State: v0.3.2 (supersedes section 2 above)
Tag `milestone-3.2-modpacks-presets`; checkpoints `milestone-3.2a-modpack-core`, `3.2b-modpack-install`, `3.2c-presets`; schema v6; 84 suites; archive `archives/hikoLauncher-milestone3.2-src.tar.gz`. Run live verification: `build/hikoLauncher --data-dir /tmp/hiko-m32-live --verify-m32 <dir>` (needs network, KohikoDE workspace 3). Next: Milestone 4.0 (local server management) after user review. See DEVELOPMENT_STATUS.md for open issues.
