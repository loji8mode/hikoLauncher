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
  - `milestone-2.4-local-content` (latest, `v0.2.4`)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v3**; `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`; `profiles/<uuid>/{game,natives,logs}/`; `cache/content_icons/`; overridable with `--data-dir <path>` which also isolates `settings.ini`)
- **Source Archives (`/home/nelyvant/hikoLauncher/archives/`):**
  - `hikoLauncher-milestone1-gui-src.tar.gz`
  - `hikoLauncher-milestone1.1-gui-src.tar.gz`
  - `hikoLauncher-milestone2.0-src.tar.gz`
  - `hikoLauncher-milestone2.1-src.tar.gz`
  - `hikoLauncher-milestone2.2-src.tar.gz`
  - `hikoLauncher-milestone2.3a-src.tar.gz`
  - `hikoLauncher-milestone2.3b-src.tar.gz`
  - `hikoLauncher-milestone2.3-src.tar.gz`
  - `hikoLauncher-milestone2.4-src.tar.gz` (Final Milestone 2.4 `v0.2.4`)
- **Milestone 2.4 Verification Screenshots:**
  - `/home/nelyvant/hikoLauncher/archives/screenshots-m2.4/` (7 visually inspected Dark & Light theme screenshots: Home real counts, Browse Installed Mods Dark & Light, Profile Editor Mods, Resource Packs, World-Specific Data Packs, Worlds)

## 2. Exact Current State (`v0.2.4`)

- **Milestone 2.4 (Real Installed Content Management, `v0.2.4`) is complete, compiled with zero warnings, verified with 44 automated test suites + 180-archive benchmark (`16 ms` cold / `14 ms` warm, `54.1 MB` peak RSS), live end-to-end verified on Arch Linux / KohikoDE, and visually inspected.**
- Unified widget-free `InstalledContentService`, `ContentMetadataParser`, and `ContentArchiveReader` (`zlib` + `minizip`) manage real local Mods, Resource Packs, Shader Packs, Legacy Texture Packs, Worlds (`saves/` + bounded GZip NBT `level.dat`), and World-Specific Data Packs (`<world>/datapacks/`) shared across **Browse**, **Profile Editor**, and **Home**.
- SQLite schema v3 `content_metadata_cache` stores parsed metadata, cached icons, SHA-1/SHA-512 fingerprints, and provider-ready fields (`provider_id`, `project_id`, `version_id`, `source_url`) prepared directly for Milestone 3.0 online providers.
- Live-verified real Fabric `1.21.1` launch cycle with official `Lithium 0.15.4+mc1.21.1` enabled → loaded → disabled (`.jar.disabled`) → not loaded → persisted across restart → re-enabled → loaded again, plus external PCManFM drop detection, Forge `FerriteCore 6.0.1` `${file.jarVersion}` parsing, NeoForge `FerriteCore 7.0.3` parsing, cross-loader incompatibility detection, non-destructive repair, and KohikoDE PCManFM folder opening.
- Online Modrinth/CurseForge browsing & downloads, online updates, dependency resolution, modpack installation, Microsoft OAuth, real local dedicated server `QProcess` hosting, and backup archiving remain intentionally deferred until Milestone 2.4 is reviewed and approved.

## 3. Quick Build, Test & Run Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure -V
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, shared cache, profiles, media, and `settings.ini`.
- `--verify-content <dir>` — Real Milestone 2.4 live installed-content & mod enable/disable launch verification.
- `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — Real end-to-end game launch verification suites.

## 4. Recommended Next Milestones (After User Approves Milestone 2.4)

1. **Milestone 3.0 — Real Online Content Providers (Modrinth & CurseForge), Deterministic Dependency Resolution & Safe Updates** (plugging directly into `InstalledContentService` + SQLite v3 `content_metadata_cache` SHA-1/SHA-512 hashes and provider fields).
2. **Milestone 3.1+ — Modpack Import/Install, Real Microsoft OAuth, and Local Dedicated Server `QProcess` Hosting.**
