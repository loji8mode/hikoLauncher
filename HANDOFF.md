# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Overview & Checkpoints

- **Repository:** `https://github.com/loji8mode/hikoLauncher` (official website maintained separately in `gh-pages`; **nothing pushed yet** pending user review)
- **Current Version & Tag:** **`v0.4.0`** — `milestone-4.0-local-servers`
- **Milestone 4.0 Local Stage Checkpoints on `main`:**
  - `milestone-4.0a-system-tray` (`9b18841`) — Native Qt 6 `QSystemTrayIcon` (`TrayManager`), widget-free `TrayVisibilityPolicy`, gameplay auto-hide strictly on `QProcess::started`, auto-restore on exit/failure/crash, multi-game tracking, manual restore respect, missing-tray fallback, 5 persistent tray settings in Settings → General, active-operation quit confirmation, hidden-UI suspension, real KohikoDE live verification + 5 screenshots (`112` suites)
  - `milestone-4.0b-server-core` (`f81db49`) — Additive SQLite **schema v9** (`dedicated_servers`), widget-free `ServerModels.h`, `ServerRepository`, `ServerConfigService`, `ServerInstallerService`, `ServerProcessManager`, isolated `<dataRoot>/servers/<uuid>/server/` storage, official Vanilla/Fabric/Forge/NeoForge installation & launch commands (`@unix_args.txt nogui`), explicit EULA enforcement, loopback-only default, port-conflict detection, round-trip `server.properties`, interactive console + disk logs, world import/export & profile copy analysis (`121` suites)
  - `milestone-4.0c-server-management-gui` (`07d9ea6`) — Complete master-detail `LocalServersPage` (Console, Configuration, Java & Memory, Worlds, Mods, Logs) and 3-mode `CreateServerWizard` (From Scratch, From Existing Profile, From Existing World) (`121` suites)
  - `milestone-4.0-local-servers` (`v0.4.0`) — Version bump to `0.4.0`, warm-cache async dispatch fix in `ServerInstallerService`, optional `--quickPlayMultiplayer` client launch support, UI polish fixes from visual inspection, full 6-part live verification (`--verify-m40d`) across Vanilla `1.21.4`, World Import & SHA-1 isolation, Fabric `26.3`, Fabric `1.21.1` (from profile), Forge `1.20.1` (managed Java 17), and NeoForge `1.21.1` with real multiplayer client connections, 18 visually inspected screenshots, updated docs, clean source archive, and Gitleaks audit (`121` suites)
- **Isolated Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v9**; `servers/<uuid>/server/`; `profiles/<uuid>/{game,natives,logs}/`; `shared/{versions,libraries,assets,log_configs,java,loaders/}/`; `skins/`; `presets/`; `cache/`; `logs/`; overridable with `--data-dir <path>`)
- **Local Source Archives (`archives/`, gitignored):**
  - `archives/hikoLauncher-milestone4.0a-src.tar.gz`
  - `archives/hikoLauncher-milestone4.0b-src.tar.gz`
  - `archives/hikoLauncher-milestone4.0c-src.tar.gz`
  - `archives/hikoLauncher-milestone4.0-src.tar.gz` (Final `v0.4.0` clean source archive — audited zero JARs, DBs, proprietary textures, worlds, credentials, or build artifacts)
- **Milestone 4.0 Verification Screenshots (`archives/screenshots-m4.0/`, gitignored):**
  - 5 real KohikoDE system tray screenshots (`tray_01..05.png`)
  - 11 Local Servers & CreateServerWizard GUI screenshots in Dark, Light, and Narrow `1024×640` layouts (`m40_01..11.png`)
  - 2 real in-game Minecraft F2 multiplayer screenshots connected to local dedicated servers (`m40_12_ingame_vanilla_multiplayer.png`, `m40_13_ingame_modded_multiplayer.png`)

## 2. Exact Current State (`v0.4.0`)

- **System Tray Integration Complete:** Native `QSystemTrayIcon` verified live on Arch Linux / KohikoDE under inherited `SIGCHLD=SIG_IGN` and in headless `Xvfb` (no-tray fallback).
- **Local Dedicated Server Management Complete:** Real independent Vanilla, Fabric, Forge, and NeoForge dedicated servers with 3 creation modes, explicit EULA acceptance, loopback-only defaults, port conflict checks, round-trip `server.properties`, Java/RAM configuration, interactive console & disk logs, worlds import/export/switch, and independent server mod management.
- **Verification Complete:** `121/121` automated suites (`0` compiler warnings, `0` runtime warnings), live KohikoDE tray verification, 6/6 live multi-loader server & real Minecraft multiplayer client connection tests, strict SHA-1 hash isolation proofs, 18 visually inspected screenshots, and clean full-history `gitleaks` audit.

## 3. Quick Build, Test & Run Commands

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir build --output-on-failure -V
./build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, servers, profiles, skins, caches, journals, secrets, and `settings.ini`.
- `--verify-tray <dir>` / `--verify-tray-notray <dir>` — Native KohikoDE tray & missing-tray fallback verification.
- `--verify-m40d <dir>` — Full Milestone 4.0 multi-loader dedicated server, real client multiplayer connection, isolation & GUI verification (run inside `xvfb-run` with an isolated `--data-dir`).

## 4. Next Milestones — Milestone 4.1+ (After User Review & Approval)

1. **Milestone 4.1 — Advanced Dedicated Server Features:**
   - Automatic client-only mod filtering via provider metadata & JAR side inspection.
   - ZeroTier / LAN remote-play integration & connection sharing helpers.
   - Real-time server-only CPU/RAM telemetry graphs & player management UI (`ops.json`, `whitelist.json`, `banned-players.json`).
   - Scheduled world/server backups and optional detached server hosting policy.
2. **Future Milestones:**
   - Microsoft OAuth device-code authentication (enabling official online-mode multiplayer accounts without `online-mode=false`).
   - CurseForge live API verification once official API access is approved.
