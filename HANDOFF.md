# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoints:** `main` (local only; never pushed remotely) — tags:
  - `milestone-1-gui` (`aabbf2a`)
  - `milestone-1.1-gui` (`1238d87`)
  - `milestone-2.0-profiles` (`b152a21`)
  - `milestone-2.1-accounts-java` (`316fef1`)
  - `milestone-2.2-vanilla-launch` (`0dce5db`)
  - `milestone-2.3a-fabric` (`ee64cd9`)
  - `milestone-2.3b-forge` (`5a3351c`)
  - `milestone-2.3-modloaders` (`933b695`, `v0.2.3`)
  - `milestone-2.4-local-content` (`3f2696c`, `v0.2.4`)
  - `milestone-3.0a-provider-core` (`4013f14`)
  - `milestone-3.0b-modrinth` (`6da07b2`)
  - `milestone-3.0c-curseforge` (`6afca7d`)
  - `milestone-3.0d-repo-direct` (`6f497d0`)
  - `milestone-3.0-content-browser` (latest, `v0.3.0`)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v4**; `provider_secrets.ini` `0600` when CurseForge key configured; `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`; `profiles/<uuid>/{game,natives,logs}/`; `cache/{content_icons,remote_media,staging}/`; overridable with `--data-dir <path>` which also isolates `settings.ini`)
- **Source Archives (`/home/nelyvant/hikoLauncher/archives/`):**
  - `hikoLauncher-milestone1-gui-src.tar.gz` … `hikoLauncher-milestone2.4-src.tar.gz`
  - `hikoLauncher-milestone3.0a-src.tar.gz` … `hikoLauncher-milestone3.0d-src.tar.gz`
  - `hikoLauncher-milestone3.0-src.tar.gz` (Final Milestone 3.0 `v0.3.0`)
- **Milestone 3.0 Verification Screenshots:**
  - `/home/nelyvant/hikoLauncher/archives/screenshots-m3.0/` (6 visually inspected Dark & Light theme screenshots: Browse Modrinth Dark & Light, Modrinth Project Details, GitHub Releases Details, Settings → Content Sources, Home all 4 profiles synced)

## 2. Exact Current State (`v0.3.0`)

- **Milestone 3.0 (Real Unified Content Browser, `v0.3.0`) is complete, compiled with zero warnings, verified with 53 automated test suites + 180-archive benchmark, live end-to-end verified on Arch Linux / KohikoDE, and visually inspected.**
- Live **Modrinth API v2** browsing, details, gallery, versions, declared dependency inspection, SHA-512 staged downloads/installation, `POST /v2/version_files` hash identification, offline cache fallback, and live `Test Connection` are fully operational.
- Legitimate **CurseForge Core API v1** integration is implemented and unit-tested (Suite 49) with user-configured `x-api-key` stored in `0600` `provider_secrets.ini`, HTML→plain sanitization, strict `allowModDistribution == false` enforcement, and MurmurHash2 fingerprinting (live CurseForge API verification requires a personal user API key in Settings → Content Sources).
- **GitHub Releases**, **GitLab Releases**, and **Direct HTTPS URL** workflows are integrated via Browse's `Repo / URL...` button (live-verified on `CaffeineMC/lithium` with 24 releases).
- Live Minecraft launches verified across **Fabric `1.21.1`** (Modrinth Lithium), **Forge `1.20.1`** (Modrinth FerriteCore enabled → disabled → re-enabled, closing M2.4 gap), **NeoForge `1.21.1`** (`21.1.219`, Modrinth FerriteCore enabled → disabled → re-enabled, closing M2.4 gap), and **Vanilla `1.21.4`** regression.
- Intentionally deferred to upcoming milestones: automatic dependency solver & automatic content updates (**Milestone 3.1**), modpack installation & preset application (**Milestone 3.2**), Microsoft OAuth, real local dedicated server `QProcess` hosting, and backup archiving.

## 3. Quick Build, Test & Run Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure -V
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, caches, secrets, profiles, media, and `settings.ini`.
- `--verify-browser <dir>` — Real Milestone 3.0 live browser, Modrinth/GitHub downloads, Fabric/Forge/NeoForge/Vanilla launches, and screenshots.
- `--verify-content <dir>` / `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>`.

## 4. Recommended Next Milestones (After User Approves Milestone 3.0)

1. **Milestone 3.1 — Deterministic Dependency Solver & Safe Content Updates** (building directly on `ContentBrowserManager`, `RemoteDependency`, `InstalledContentService`, and SQLite v4 `content_metadata_cache` provider/version attribution).
2. **Milestone 3.2 — Ready-Made Modpack Installation (`.mrpack` / CurseForge) & Preset Application.**
3. **Future — Microsoft OAuth, Real Local Dedicated Server `QProcess` Hosting, and Automated Backups.**
