# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Location & Artifacts

- **Permanent Project Directory:** `/home/nelyvant/hikoLauncher`
- **Git Branch & Checkpoints:** `main` — tags:
  - `milestone-1-gui` (`aabbf2a`)
  - `milestone-1.1-gui` (`1238d87`)
  - `milestone-2.0-profiles` (`b152a21`)
  - `milestone-2.1-accounts-java` (`316fef1`)
  - `milestone-2.2-vanilla-launch` (`0dce5db`)
  - `milestone-2.3a-fabric` (`ee64cd9`)
  - `milestone-2.3b-forge` (`5a3351c`)
  - `milestone-2.3-modloaders` (latest, `v0.2.3`)
- **Executable Path:** `/home/nelyvant/hikoLauncher/build/hikoLauncher`
- **Isolated Dev Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` schema v2; `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`; `profiles/<uuid>/{game,natives,logs}/`; overridable with `--data-dir <path>` which also isolates `settings.ini`)
- **Source Archives (`/home/nelyvant/hikoLauncher/archives/`):**
  - `hikoLauncher-milestone1-gui-src.tar.gz`
  - `hikoLauncher-milestone1.1-gui-src.tar.gz`
  - `hikoLauncher-milestone2.0-src.tar.gz`
  - `hikoLauncher-milestone2.1-src.tar.gz`
  - `hikoLauncher-milestone2.2-src.tar.gz`
  - `hikoLauncher-milestone2.3a-src.tar.gz` (Fabric checkpoint)
  - `hikoLauncher-milestone2.3b-src.tar.gz` (Forge checkpoint)
  - `hikoLauncher-milestone2.3-src.tar.gz` (Final Milestone 2.3 `v0.2.3`)
- **Milestone 2.3 Verification Screenshots:**
  - `/home/nelyvant/hikoLauncher/archives/screenshots-m2.3a/` (Fabric `1.21.1` + `0.20.1` + Lithium)
  - `/home/nelyvant/hikoLauncher/archives/screenshots-m2.3b/` (Forge `1.20.1` + `47.4.28` + Managed Java 17 + FerriteCore)
  - `/home/nelyvant/hikoLauncher/archives/screenshots-m2.3c/` (NeoForge `1.21.1` + `21.1.268` + FerriteCore)

## 2. Exact Current State (`v0.2.3`)

- **Milestone 2.3 (Fabric, Forge & NeoForge Support, `v0.2.3`) is complete, compiled with zero warnings, verified with 32 automated test suites, live end-to-end verified on Arch Linux / KohikoDE across Fabric `1.21.1`, Forge `1.20.1`, NeoForge `1.21.1`, and Vanilla `1.21.4` regression, and visually inspected.**
- Official cached/offline metadata services for Fabric Meta, Forge promotions+Maven, and NeoForge Maven (`LoaderMetadataService`).
- Shared modern `spec >= 1` Forge & NeoForge client installer processor runner (`ForgeInstallerProcessor`) with structured `QProcess` execution (zero shell strings), SHA-1/ZIP output validation, and zero redundant processor runs on warm/offline launches.
- Prism-informed component overlay merging (`MinecraftMetadata::mergeLoaderOverlay`) with Maven `group:artifact[:classifier]` library conflict replacement and loader-aware Java compatibility enforcement (strict Java 17 for Forge `1.20.1`, strict Java 21 for Forge/NeoForge `1.21.1`).
- Manual mod JAR support (`+ Local JAR`, `Refresh`, `Open Mods Folder` via KohikoDE-safe `DirectoryOpener`, non-destructive Verify / Repair).
- Microsoft OAuth, live Modrinth/CurseForge browsing & automatic downloads, dependency resolution, modpack installation, local dedicated server `QProcess` hosting, backup archiving, and self-updating remain intentionally deferred until Milestone 2.3 is reviewed and approved.

## 3. Quick Build, Test & Run Commands

```bash
cd /home/nelyvant/hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure
/home/nelyvant/hikoLauncher/build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, shared cache, profiles, media, and `settings.ini`.
- `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — Real end-to-end game launch & screenshot verification suites.

## 4. Recommended Next Milestones (After User Approves Milestone 2.3)

1. **Milestone 2.4 — Real Content Providers (Modrinth / CurseForge) & Deterministic Mod Dependency Resolution** (or Microsoft OAuth per user priority).
2. **Milestone 2.5+ — Modpack Import/Install, Preset Application & Real Local Dedicated Server `QProcess` Hosting.**
