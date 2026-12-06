# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic automatic dependency resolution, safe compatible updates, modpack & preset management, accurate 3D Minecraft skin rendering, native Linux system tray integration, and integrated local dedicated Minecraft server hosting with evidence-based mod classification, real-time Linux resource monitoring, persistent headless background supervision, and optional ZeroTier private virtual networking — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Milestone — ZeroTier Networking, Persistent Background Hosting & Real-Time Resource Monitoring (`v0.4.2`, Milestone 4.2)

Milestone 4.2 transforms hikoLauncher's local dedicated servers into a complete, lightweight Linux self-hosting environment while preserving the approved **4-tab** Qt 6 Widgets GUI and all previously verified client and dedicated server features:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge, and Modpack profiles), live synced mod/world/resource-pack/shader counts, validated custom icons/covers, safe duplication & deletion, `Import` / `Export Profile...` (`.hikoprofile.zip` and `.mrpack`), **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with authentic default or custom skin head avatar, real **Install & Play / Play / Cancel / Stop Game**, live **Downloads** queue, and automatic hiding into the native Linux system tray once Minecraft starts.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, right-eliding **Preset** selector (`Apply` + `Presets ▾`), **Repo / URL...** button, debounced live online search across **Modrinth** (and **CurseForge** when configured with a personal API key), compatibility filtering, async thumbnails (`RemoteMediaCache`), native **Project Details**, **Automatic Dependency Resolution & Transactional Install Preview**, **Modpack Installation**, and the independent right-side **Installed Content** panel with **`Install Missing Dependencies (N)`**, **`Check Updates`**, **`Update All (N)`**, **`[Pinned]`**, and release-channel controls.
3. **Local Servers** — Real, independent local dedicated Minecraft server management with **Real-Time Monitoring, Persistent Background Hosting & ZeroTier Integration (`v0.4.2`)**:
   - **Native Real-Time Linux Resource Monitoring (`ServerMetricsService`, `ServerResourceGraphWidget`, Tab 7 `Monitoring`):**
     - Collects live Linux `/proc` process metrics (`PID`, PID-reuse-safe `startTimeTicks`, **Process Core CPU %** where `100% = 1 core` vs **Host Total CPU %**, **Process RSS** vs configured `-Xmx` — never falsely equating RSS or `-Xmx` with live JVM heap usage — uptime, thread count, and server filesystem free disk space).
     - Tracks connected players non-intrusively via server log parsing + local Minecraft Server List Ping (SLP) status probe (`127.0.0.1`/bound IP).
     - Displays `Unavailable` honestly for TPS/MSPT unless explicitly measured via user-initiated Minecraft `/tick query` (`Sample TPS/MSPT (/tick query)`) — zero synthetic or fabricated server metrics and zero console spam.
     - Renders 4 native `QPainter` graphs (**CPU Usage**, **Process RSS vs `-Xmx`**, **Server TPS**, **Tick Time (MSPT)**) backed by bounded 1-hour (`3,600`-sample) ring buffers with `1m / 5m / 15m / 1h` range selectors, debounced resource warnings, and **0 hidden repaints** when the GUI is hidden or suspended.
   - **Persistent Background Hosting (`hikoServerSupervisor`, `ServerSupervisorClient`, `ServerSupervisorProtocol`):**
     - Independent headless C++20 supervisor executable (`hikoServerSupervisor` — links **zero** `Qt6::Widgets`, `Qt6::Gui`, or `X11`) owns dedicated server processes directly so servers stay online even after completely exiting `hikoLauncher`.
     - Authenticated local Unix-domain socket inside a `0700` runtime directory (`0600` socket) with Linux `SO_PEERCRED` same-user UID verification, single-supervisor lock, versioned bounded (`≤1 MiB`) JSON framing, strict command allowlist, and zero root privileges required.
     - Exiting `hikoLauncher` with running servers presents clear choices (**Keep Servers Running & Exit**, **Stop Servers & Exit**, **Cancel**), preserves live Minecraft client sessions across GUI exit, and automatically reconnects when `hikoLauncher` launches again — restoring server PIDs, advancing uptime, live console history, graph history, and running-server locks.
     - Explicit lifecycle scope: closing/exiting the launcher GUI keeps servers running inside the current Linux user session; logging out of the OS session or rebooting terminates user-session processes (hikoLauncher never silently enables `loginctl enable-linger` or OS autostart).
   - **Optional ZeroTier Private Virtual Networking (`ZeroTierService`, `ServerInvitationDialog`, `ConnectToServerDialog`, SQLite Schema v10):**
     - Strictly optional — Localhost (`127.0.0.1`) and LAN remain fully usable without ZeroTier.
     - Non-destructive multi-layer Linux discovery respects `0600 zerotier-one` `authtoken.secret` permissions (never weakening permissions, never reading `authtoken.secret`, never running `sudo` automatically, and never modifying existing user ZeroTier memberships) while reading `0644 identity.public` and live `zt*` interfaces read-only.
     - Per-server 4-mode network binding (**Localhost**, **LAN**, **ZeroTier**, **Manual**) with strict bind validation (refuses silent `0.0.0.0` fallback if a configured ZeroTier/LAN IP disappears), explicit `online-mode=false` warnings when hosting beyond localhost, secret-free shareable connection invitations (`Share...`), and one-click Quick Play client launching with advisory compatibility checks (`Connect`).
   - **Evidence-Based Server Mod Classification & 3-Mode Creation (`ServerModClassifier`, `ServerCompatibilityService`, `CreateServerWizard`):**
     - Preserves all Milestone 4.0 & 4.1 capabilities across Vanilla, Fabric, Forge, and NeoForge dedicated servers: zero hardcoded mod lists, 8-outcome static JAR + batched cached Modrinth classification, environment-aware transitive server dependency planning, transactional install/repair with rollback, advisory client-server compatibility, and 9-category startup diagnostics.
4. **Settings** — Two-pane 15-category Settings featuring **General** (native Linux System Tray preferences), **Accounts** (authentic 9-character default skins, perspective-correct Z-buffered 3D preview, custom PNG/HTTPS skins, optional `CustomSkinLoader` sync), **Java & Performance**, **Local Servers** (Multi-Server Resource Policy + **Persistent Background Hosting** supervisor controls & live status), **Network & ZeroTier** (Offline Mode, real LAN interface discovery, non-destructive ZeroTier status/table, explicit user-confirmed `pkexec` Join/Leave actions, official ZeroTier Central link), and **Storage** (`Schema v10 (Healthy)`, staging cleanup, KohikoDE-safe `DirectoryOpener`).

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, desktop-environment configuration, or existing ZeroTier network memberships are ever modified or deleted.**
- **Strict Client/Server Isolation:** Dedicated servers live independently under `<dataRoot>/servers/<server-uuid>/server/` (never sharing or symlinking client profile `mods/`, `config/`, or `saves/`).
- **Zero proprietary Minecraft textures or embedded API keys in the GPL repository or source archives.**
- Default data is isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v10**, `servers/<uuid>/server/`, `profiles/<uuid>/`, `shared/`, `skins/`, `presets/`, `cache/`, `logs/`; overridable with `--data-dir <path>`).
- **Zero web views & zero AI heuristics.**

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21, Ninja, and `pkg-config`
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `zlib` and `minizip`
- `tar` and `unzip`
- *(Optional)* `zerotier-one` if you want ZeroTier private virtual networking

### Build (Builds both `hikoLauncher` and headless `hikoServerSupervisor`)
```bash
git clone https://github.com/loji8mode/hikoLauncher.git
cd hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (150 Suites + Large-Profile 50–500 Mod Benchmarks)
```bash
ctest --test-dir build --output-on-failure -V
```

### Launch Application Directly
```bash
./build/hikoLauncher
```

### Optional User-Local Desktop Entry Installation (No `sudo` Required)
```bash
./scripts/install-desktop-entry.sh --exec "$(pwd)/build/hikoLauncher"
# Add --replace-legacy if replacing an older ~/.local/share/applications/hikoLauncher.desktop entry
```

### Optional CLI Flags
- `--data-dir <path>` — Use a completely isolated data, database, servers, supervisor runtime socket, profiles, cache, skins, secrets, and settings directory.
- `--verify-m42-phase1 <dir>` / `--verify-m42-phase2 <dir>` — Stage 4.2D two-process live persistent background hosting, monitoring, ZeroTier discovery, live client survival, and GUI reconnection verification runners (run with an isolated `--data-dir`).
- `--verify-m41 <dir>` / `--verify-m41-gui <dir>` — Milestone 4.1 real-mod classification, 4-loader server + client verification runner.
- `--verify-m40d <dir>` / `--verify-tray <dir>` / `--verify-tray-notray <dir>` — Milestone 4.0 dedicated server & native KohikoDE tray verification runners.
- `--verify-sigchld [--test-managed-java25]` — Verify `SIGCHLD` normalization, Java discovery, and optional isolated managed Java 25 installation.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Complete `v0.4.2` architecture (`ServerMetricsService`, `hikoServerSupervisor` IPC & security, `ZeroTierService`, SQLite schema v10, `ServerModClassifier`, `ServerCompatibilityService`, `TrayVisibilityPolicy`, skin renderer, dependency resolver)
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout + native system tray
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Unit-Tested vs Planned vs Deferred)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified `v0.4.2` build, 150-suite test results, separate GUI vs supervisor CPU/RSS metrics, real two-process persistent hosting & reconnection proof, ZeroTier discovery findings, and honest unverified limitations
- [CHANGELOG.md](CHANGELOG.md) — Full milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 5.0+
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see full license text in [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local mod/pack/world metadata parsing, Modrinth v2 / CurseForge v1 API conventions, dependency/update metadata handling, and modpack manifests are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). Optional offline-capable local account in-game skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) as an explicitly user-confirmed optional runtime mod. hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
