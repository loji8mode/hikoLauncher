# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Overview & Checkpoints

- **Repository:** `https://github.com/loji8mode/hikoLauncher` (official website maintained separately in `gh-pages`; **nothing pushed yet** pending user review)
- **Current Version & Tag:** **`v0.4.2`** — `milestone-4.2-networking-background-monitoring`
- **Milestone 4.2 Local Stage Checkpoints on `main`:**
  - `milestone-4.2a-server-monitoring` (`92cdb1e`) — Widget-free Linux `/proc` `ServerMetricsService` (PID-reuse `startTimeTicks` validation, Process Core CPU % vs Host CPU %, Process RSS vs `-Xmx`, uptime, threads, free disk space, non-intrusive log + SLP player tracking, explicit on-demand `/tick query` TPS/MSPT, debounced resource warnings, bounded 1-hour `3,600`-point ring buffers), upgraded native `QPainter` `ServerResourceGraphWidget` (zero hidden repaints), Monitoring tab in `LocalServersPage`, removal of fake sine-wave mock timer (`138` suites)
  - `milestone-4.2b-background-hosting` (`e71c42a`) — Independent headless C++20 `hikoServerSupervisor` executable (zero `Qt6::Widgets`/`Qt6::Gui`/`X11`), `ServerSupervisorProtocol` (`0700` dir, `0600` Unix socket, `SO_PEERCRED` UID auth, bounded `≤1 MiB` v1 JSON framing, command allowlist), single-supervisor lock, `ServerSupervisorClient`, `ServerProcessManager` delegation, `MainWindow` exit choices (`Keep Servers Running & Exit`, `Stop Servers & Exit`, `Cancel`), `AppState` auto-reconnection, `TrayManager` `[Background]` badges, and `Settings → Local Servers` controls (`144` suites)
  - `milestone-4.2c-zerotier-integration` (`a7bd890`) — Widget-free `ZeroTierService` (non-destructive multi-layer Linux discovery handling Arch `0600 authtoken.secret` cleanly without weakening permissions, read-only `identity.public` + `zt*` & LAN discovery, explicit user-confirmed `pkexec` Join/Leave), additive SQLite **Schema v9 → v10** migration (`network_mode`, `zerotier_network_id`, `zerotier_interface`), strict bind validation refusing silent `0.0.0.0` fallback, `ServerInvitationDialog` (secret-free), `ConnectToServerDialog` (Quick Play + advisory compatibility), 4-mode server network config in `LocalServersPage`, and real ZeroTier management in `Settings → Network & ZeroTier` (`150` suites)
  - `milestone-4.2-networking-background-monitoring` (`v0.4.2`) — Version bump to `0.4.2`, `MinecraftLauncherService::detachRunningGameForGuiExit()` so active Minecraft clients stay connected across GUI exit, minimized-window UI suspension, UI polish & privacy redaction caught via screenshot inspection, full two-process live verification (`--verify-m42-phase1` / `--verify-m42-phase2` across simultaneous Vanilla `1.21.4` + Fabric `26.3` + live client survival + fresh GUI #2 reconnection + `ps` cross-check + separate GUI/supervisor benchmarks), 9 visually inspected screenshots, independent source-archive clean build + test verification, updated docs, clean source archive, and full-history Gitleaks audit (`150` suites)
- **Isolated Data Directory:** `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v10**; `runtime/` (`0700`) for `supervisor.sock` & `supervisor.lock`; `servers/<uuid>/server/`; `profiles/<uuid>/{game,natives,logs}/`; `shared/{versions,libraries,assets,log_configs,java,loaders/}/`; `skins/`; `presets/`; `cache/`; `logs/`; overridable with `--data-dir <path>`)
- **Local Source Archives (`archives/`, gitignored):**
  - `archives/hikoLauncher-milestone4.2a-src.tar.gz`
  - `archives/hikoLauncher-milestone4.2b-src.tar.gz`
  - `archives/hikoLauncher-milestone4.2c-src.tar.gz`
  - `archives/hikoLauncher-milestone4.2-src.tar.gz` (Final `v0.4.2` clean source archive — audited zero JARs, DBs, proprietary textures, worlds, credentials, PNGs, or build artifacts, and independently extracted + built + tested cleanly)
- **Milestone 4.2 Verification Screenshots (`archives/screenshots-m4.2/`, gitignored):**
  - `m42_01_monitoring_running_dark.png`, `m42_02_settings_background_hosting.png`, `m42_03_settings_zerotier_network.png` *(privacy-redacted)*, `m42_04_server_config_network.png`, `m42_05_share_invitation_dialog.png`, `m42_06_connect_dialog.png`, `m42_07_local_servers_light.png`, `m42_08_local_servers_narrow_1024x640.png`, `m42_09_reconnected_after_gui_restart.png`

## 2. Exact Current State (`v0.4.2`)

- **Real-Time Server Monitoring, Persistent Background Hosting & ZeroTier Integration Complete:**
  - `hikoServerSupervisor` runs completely headless (`0.00%` idle / `≤0.11%` active host CPU, `~26.7 MB` RSS) and preserves running dedicated servers & live connected Minecraft clients across full `hikoLauncher` GUI exit and restart.
  - `ServerMetricsService` measures true Linux `/proc` metrics (`0.0%` RSS diff vs `ps`), separates Core % vs Host % and RSS vs `-Xmx`, tracks live players, supports explicit `/tick query` TPS/MSPT (never fabricating values), and performs `0` hidden GUI repaints.
  - `ZeroTierService` integrates non-destructively with Linux `zerotier-one` (respecting Arch `0600 authtoken.secret`), persists 4-mode server binding in SQLite Schema v10, refuses silent `0.0.0.0` fallback, and provides secret-free sharing & Quick Play connection dialogs.
- **Verification Complete:** `150/150` automated suites (`0` compiler warnings, `0` runtime warnings), live two-process persistent hosting & reconnection proof, independent source-archive clean build + test pass, and clean full-history `gitleaks` audit.
- **Explicitly Unverified Item:** Remote second-peer WAN multiplayer over an authorized test ZeroTier network was not tested because no authorized test ZeroTier network + remote second host was available without touching user memberships.

## 3. Quick Build, Test & Run Commands

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir build --output-on-failure -V
./build/hikoLauncher
```

Optional verification flags:
- `--data-dir <path>` — Completely isolated SQLite DB, supervisor runtime socket, servers, profiles, skins, caches, journals, secrets, and `settings.ini`.
- `--verify-m42-phase1 <dir>` / `--verify-m42-phase2 <dir>` — Stage 4.2D two-process live persistent hosting, monitoring, ZeroTier discovery & GUI reconnection verification runners.
- `--verify-m41 <dir>` / `--verify-m41-gui <dir>` — Milestone 4.1 real-mod classification & 4-loader server + client verification.
- `--verify-m40d <dir>` / `--verify-tray <dir>` / `--verify-tray-notray <dir>` — Milestone 4.0 dedicated server & native KohikoDE tray verification.

## 4. Next Milestones — Milestone 5.0+ (After User Review & Approval)

1. **Microsoft OAuth Device-Code Authentication:** Official Microsoft / Xbox Live / Minecraft Services sign-in enabling official online-mode multiplayer accounts without `online-mode=false`.
2. **Server Operations Expansion:** Player management UI (`ops.json`, `whitelist.json`, `banned-players.json`) and scheduled local world/server backups.
3. **CurseForge Live API Verification:** Once official API access / user API key is configured.
