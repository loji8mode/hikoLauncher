# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Overview & Checkpoints

- **Repository:** `https://github.com/loji8mode/hikoLauncher` (official website maintained separately in `gh-pages`)
- **Current Version & Tag:** **`v0.3.4`** — `milestone-3.4-skins-dependency-installation`
- **Milestone 3.4 Local Stage Checkpoints on `main`:**
  - `milestone-3.4a-accurate-skins` (`76d8a9b`) — `SkinModelGeometry.h`, perspective-correct Z-buffered 3D `SkinPreviewWidget`, all 9 authentic official default characters extracted from official Minecraft client JARs, exact Mojang `DefaultPlayerSkin` UUID algorithm, SQLite schema v8, `AccountSkinDialog` default character selector (`102` suites)
  - `milestone-3.4b-missing-dependencies` (`0a5e12e`) — `MissingDependencyService`, `MissingDependenciesDialog`, Browse profile-wide + per-mod + Bulk `Install Missing Dependencies`, unified `DependencyResolver` + `ContentTransactionService` execution (`107` suites)
  - `milestone-3.4-skins-dependency-installation` (`v0.3.4`) — MC-prefixed/loader-suffixed Modrinth version normalization, `AccountSkinDialog` polish, full 4-loader live verification (`--verify-m34`), pixel-for-pixel preview vs in-game skin comparisons, updated docs, clean source archive, and Gitleaks audit (`107` suites)
- **Isolated Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v8**; `skins/<accountId>.png` and `skins/defaults/{wide,slim}/`; `provider_secrets.ini` `0600` when CurseForge key configured; `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`; `profiles/<uuid>/{game,natives,logs}/`; `presets/<id>/files/`; `cache/{content_icons,remote_media,staging,modpack_staging,journals}/`; overridable with `--data-dir <path>`)
- **Local Source Archive (`archives/`, gitignored):**
  - `archives/hikoLauncher-milestone3.4-src.tar.gz` (Final `v0.3.4` clean source archive — verified zero proprietary Minecraft textures, personal skins, DBs, JARs, credentials, or build artifacts)
- **Milestone 3.4 Verification Screenshots (`archives/screenshots-m3.4/`, gitignored):**
  - 5 authentic default & asymmetric Classic/Slim preview screenshots (`skin_01..05`), 3 Browse Missing Dependencies UI screenshots (`browse_01..03`), and 2 real Minecraft `1.21.1` in-game third-person F5/F2 comparison screenshots (`in_game_01_asymmetric_classic_comparison.png`, `in_game_02_asymmetric_slim_comparison.png`).

## 2. Exact Current State (`v0.3.4`)

- **Accurate 3D Minecraft Skin Rendering Complete:** Exact Minecraft Java Edition `PlayerModel` 32u geometry & `ModelPart$Cube` 6-face UVs rendered with a pure-C++20 perspective-correct Z-buffered software rasterizer (1:1 aspect ratio, nearest-neighbor sampling, double-sided outer layers); all 18 official default skin variants extracted locally from official Minecraft client JARs (never redistributed in GPL repo); exact Mojang UUID selection; pixel-for-pixel verified against real in-game rendering for both Classic (`4px`) and Slim (`3px`) asymmetric skins.
- **Browse `Install Missing Dependencies` Complete:** Profile-wide button, Bulk menu entry, per-mod context menu action, and rich dependency tooltips targeting the selected Browse profile, reusing `DependencyResolver` and `ContentTransactionService` with full confirmation preview, disabled-mod re-enabling, incompatible-version updates, pin respect, conflict safety, built-in/embedded skipping, and honest unresolved reporting.
- **Verification Complete:** `107/107` automated suites (`0` compiler warnings, `0` runtime warnings), `5/5` live verification parts across **Fabric `26.3`**, **Fabric `1.21.1`**, **Forge `1.20.1`**, and **NeoForge `1.21.1`**, 10 visually inspected screenshots, and clean full-history `gitleaks` audit.

## 3. Quick Build, Test & Run Commands

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir build --output-on-failure -V
./build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, skins, caches, journals, secrets, profiles, and `settings.ini`.
- `--verify-m34 <dir>` — Full Milestone 3.4 live verification (official default skins, 4-loader missing dependency installs, real launches, and preview vs in-game skin screenshots).
- `--verify-sigchld [--test-managed-java25]` — Verify `SIGCHLD` normalization, Java discovery, and optional isolated managed Java 25 install.

## 4. Next Milestone — Milestone 4.0 (After User Review & Approval)

1. **Milestone 4.0 — Local Dedicated Minecraft Server Management:**
   - Replace the prototype `LocalServersPage` backend with real widget-free `hiko_core` dedicated server management (`QProcess` server lifecycle, Vanilla/Fabric/Forge/NeoForge server setup, EULA explicit user acceptance, real server-only CPU/RAM telemetry, live server console & command input, profile-to-server mod synchronization, and world/server backups).
2. **Future Milestones:**
   - CurseForge live API verification once official API access is approved.
   - Microsoft OAuth device-code authentication.
