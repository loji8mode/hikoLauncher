# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Overview & Checkpoints

- **Repository:** `https://github.com/loji8mode/hikoLauncher` (official website maintained separately in `gh-pages`)
- **Current Version & Tag:** **`v0.3.3`** — `milestone-3.3-client-stable`
- **Milestone 3.3 Local Stage Checkpoints on `main`:**
  - `milestone-3.3a-linux-java-fixes` (`c1895c8`) — Permanent `SIGCHLD` fix, Java 21/25/27 & managed Java 25 verification, freedesktop desktop integration (`89` suites)
  - `milestone-3.3b-client-stabilization` (`8f358d6`) — Nested Jar-in-Jar / `mixinextras` / `provides` / `26.x` dependency analysis, modpack staging cleanup, `ElidingComboBox` (`94` suites)
  - `milestone-3.3c-local-account-skins` (`c7b438a`) — SQLite schema v7, `LocalSkinService`, 3D `SkinPreviewWidget`, `AccountSkinDialog`, `CustomSkinLoader` offline integration (`98` suites)
  - `milestone-3.3-client-stable` (`v0.3.3`) — Full 8-launch live verification, loader-specific `CustomSkinLoader` version mapping, complete GPL-3.0 `LICENSE`, updated docs, and Gitleaks audit (`98` suites)
- **Isolated Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v7**; `skins/<accountId>.png`; `provider_secrets.ini` `0600` when CurseForge key configured; `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`; `profiles/<uuid>/{game,natives,logs}/`; `presets/<id>/files/`; `cache/{content_icons,remote_media,staging,modpack_staging,journals}/`; overridable with `--data-dir <path>`)
- **Local Source Archives (`archives/`, gitignored):**
  - `archives/hikoLauncher-milestone3.3a-src.tar.gz`
  - `archives/hikoLauncher-milestone3.3b-src.tar.gz`
  - `archives/hikoLauncher-milestone3.3c-src.tar.gz`
  - `archives/hikoLauncher-milestone3.3-src.tar.gz` (Final `v0.3.3` archive)
- **Milestone 3.3 Verification Screenshots (`archives/screenshots-m3.3/`, gitignored):**
  - 5 GUI screenshots (Dark & Light) + 2 real in-game third-person F5 screenshots (`in_game_01_skin_classic_fabric1211.png` and `in_game_02_skin_slim_shader_datapack_offline.png`).

## 2. Exact Current State (`v0.3.3`)

- **Client Stabilization Complete:** `hikoLauncher` launches directly on Arch Linux / KohikoDE without any Python signal-reset wrapper (`ProcessSignalGuard`), detects System Java 21/25/27, installs managed Eclipse Temurin Java 25 reliably, reports `0` false `Missing Dep` warnings across real MC `26.3` Fabric modpacks, cleans `cache/modpack_staging` reliably, and renders long preset names cleanly in both Dark and Light themes.
- **Custom Local Account Skins Complete:** Persistent managed PNG skins (`64×64` + legacy `64×32 → 64×64`), rotatable 3D `QPainter` preview, HTTPS URL import, account avatars, and real offline-capable in-game rendering via opt-in `CustomSkinLoader` across Fabric `1.21.1`/`26.3`, Forge `1.20.1`, and NeoForge `1.21.1`.
- **Verification Complete:** `98/98` automated suites (`0` compiler warnings, `0` runtime warnings), `8/8` real live Minecraft launches in `--verify-m33` closing all previous verification gaps, and clean full-history `gitleaks` audit.

## 3. Quick Build, Test & Run Commands

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir build --output-on-failure -V
./build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, skins, caches, journals, secrets, profiles, and `settings.ini`.
- `--verify-sigchld [--test-managed-java25]` — Verify `SIGCHLD` normalization, Java discovery, and optional isolated managed Java 25 install.
- `--verify-m33 <dir>` — Full Milestone 3.3 live verification (8 real Minecraft launches + GUI & in-game screenshots).

## 4. Next Milestone — Milestone 4.0 (After User Review & Approval)

1. **Milestone 4.0 — Local Dedicated Minecraft Server Management:**
   - Replace the prototype `LocalServersPage` backend with real widget-free `hiko_core` dedicated server management (`QProcess` server lifecycle, Vanilla/Fabric/Forge/NeoForge server setup, EULA explicit user acceptance, real server-only CPU/RAM telemetry, live server console & command input, profile-to-server mod synchronization, and world/server backups).
2. **Future Milestones:**
   - CurseForge live API verification once official API access is approved.
   - Microsoft OAuth device-code authentication.
