# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic automatic dependency resolution, safe compatible updates, modpack & preset management, accurate 3D Minecraft skin rendering, native Linux system tray integration, and integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Milestone — Local Dedicated Server Management & Native System Tray Integration (`v0.4.0`, Milestone 4.0)

Milestone 4.0 delivers two major native Linux capabilities while preserving the approved **4-tab** Qt 6 Widgets GUI and all existing client functionality:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge, and Modpack profiles), live synced mod/world/resource-pack/shader counts, validated custom icons/covers, safe duplication & deletion, `Import` / `Export Profile...` (`.hikoprofile.zip` and `.mrpack`), **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with authentic default or custom skin head avatar, real **Install & Play / Play / Cancel / Stop Game**, live **Downloads** queue, and automatic hiding into the native Linux system tray once Minecraft starts.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, right-eliding **Preset** selector (`Apply` + `Presets ▾`), **Repo / URL...** button, debounced live online search across **Modrinth** (and **CurseForge** when configured with a personal API key), compatibility filtering, async thumbnails (`RemoteMediaCache`), native **Project Details**, **Automatic Dependency Resolution & Transactional Install Preview**, **Modpack Installation**, and the independent right-side **Installed Content** panel with **`Install Missing Dependencies (N)`**, **`Check Updates`**, **`Update All (N)`**, **`[Pinned]`**, and release-channel controls.
3. **Local Servers** — Real, independent local dedicated Minecraft server management (replacing the earlier prototype):
   - **3 Creation Modes (`CreateServerWizard`):**
     - **Create New Server from Scratch** (Vanilla, Fabric, Forge, NeoForge),
     - **Create from Existing Client Profile** (conservative mod/config inspection that flags client-only rendering mods such as Sodium unchecked by default and deep-copies only explicitly selected mods/configs without ever modifying the source profile),
     - **Create from Existing World** (from a hikoLauncher profile world, local folder, or `.zip` archive with NBT `level.dat` inspection, version/dimension detection, and explicit unsafe-downgrade warnings).
   - **Official Dedicated Server Installation (`ServerInstallerService`):** Official Mojang `server.jar` (SHA-1 verified), official Fabric server launcher (`fabric-server-launch.jar` + `fabric-server-launcher.properties`), and official Forge / NeoForge `--installServer` processor execution generating `unix_args.txt` (launched directly via `@unix_args.txt nogui` using the selected Java runtime without shell wrapper scripts).
   - **Explicit Minecraft EULA & Safe Networking:** Never silently writes `eula=true`; enforces explicit user agreement to `https://aka.ms/MinecraftEULA` before launch. Defaults to loopback-only `127.0.0.1` binding with `online-mode=true` and `QTcpServer` pre-launch port-conflict detection.
   - **Process Lifecycle, Interactive Console & Management (`ServerProcessManager`, `LocalServersPage`):** `Start`, graceful `Stop` (`stop` command on stdin), `Restart`, explicit single-PID `Force Stop`, `Done (...)! For help` readiness detection, bounded in-memory console ring buffer (`1,500` lines) + full disk log persistence, round-trip `server.properties` editor preserving comments and unknown keys, Java & RAM configuration with desktop headroom warnings, Worlds management (switch active world, create new world, import copy, export multi-dimension `.zip`, delete), and independent Server Mods management (local JAR, Modrinth search blocking `server_side=unsupported` mods, enable/disable, remove, and `Install Missing Dependencies`).
4. **Settings** — Two-pane 15-category Settings featuring:
   - **General** — Native **System Tray Integration** preferences (`Enable system tray integration` [default ON], `Hide launcher to tray when Minecraft starts` [default ON], `Restore launcher when Minecraft exits` [default ON], `Minimize to tray` [default OFF], `Close window to tray` [default OFF]) with live desktop tray availability diagnostics.
   - **Accounts** — Persistent local accounts with authentic 9-character default skins, exact Mojang `DefaultPlayerSkin` UUID hash selection, custom PNG/HTTPS import, perspective-correct Z-buffered 3D preview (`Front`/`3/4`/`Back` + `Show Outer Layers`), and optional offline-capable `CustomSkinLoader` sync.
   - **Java & Performance** — Non-blocking Linux JVM discovery (Java 8/17/21/25/27+) and SHA-256-verified Eclipse Adoptium Temurin managed Java installation.
   - **Content Sources, Network & Storage** — Provider management, owner-only `0600` optional CurseForge API key, Offline Mode, `Schema v9 (Healthy)`, live staging cleanup, and KohikoDE-safe `DirectoryOpener`.

### Native Linux System Tray Integration (`v0.4.0`)
- Uses native Qt 6 `QSystemTrayIcon` with the existing hikoLauncher logo — verified live in Arch Linux / KohikoDE's top bar under X11 (never a fake in-window tray).
- **Gameplay Auto-Hide (`TrayVisibilityPolicy`):** Hides the main launcher window *only* after the actual Minecraft `QProcess::started` event fires (never during downloads, mod installs, Java downloads, or dialogs); keeps game/server supervision, downloads, and logging active while suspending idle UI refreshes; automatically restores on normal exit, launch failure, or crash; tracks multiple running games; respects manual restore/hide actions; falls back safely to window minimization when no desktop system tray is present; and requires explicit confirmation before quitting while any game, dedicated server, or active transaction is running (never silently terminating a dedicated server).

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or desktop-environment configuration files are ever modified or deleted.**
- **Strict Client/Server Isolation:** Dedicated servers live independently under `<dataRoot>/servers/<server-uuid>/server/` (never sharing or symlinking client profile `mods/`, `config/`, or `saves/`). Server display names can be renamed without moving directories.
- **Zero proprietary Minecraft textures or embedded API keys in the GPL repository or source archives.**
- Default data is isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v9**, `servers/<uuid>/server/`, `profiles/<uuid>/`, `shared/`, `skins/`, `presets/`, `cache/`, `logs/`; overridable with `--data-dir <path>`).
- **Zero web views & zero AI heuristics.**

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21, Ninja, and `pkg-config`
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- `zlib` and `minizip`
- `tar` and `unzip`

### Build
```bash
git clone https://github.com/loji8mode/hikoLauncher.git
cd hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (121 Suites + 180-File Benchmark)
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
- `--data-dir <path>` — Use a completely isolated data, database, servers, profiles, cache, skins, secrets, and settings directory.
- `--verify-tray <dir>` / `--verify-tray-notray <dir>` — Stage 4.0A native KohikoDE system tray & missing-tray fallback verification.
- `--verify-m40d <dir>` — Stage 4.0D full multi-loader dedicated server, real multiplayer client connection, world/profile SHA-1 isolation & GUI verification (run inside `xvfb-run` with an isolated `--data-dir`).
- `--verify-sigchld [--test-managed-java25]` — Verify `SIGCHLD` normalization, Java discovery, and optional isolated managed Java 25 installation.
- `--verify-m34 <dir>` / `--verify-m33 <dir>` / `--verify-m32 <dir>` / `--verify-m31 <dir>` / `--verify-browser <dir>` / `--verify-content <dir>` — Earlier milestone verification runners.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Complete `v0.4.0` architecture (dedicated server core services, `TrayVisibilityPolicy`, SQLite schema v9, skin renderer, dependency resolver)
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout + native system tray
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Unit-Tested vs Planned vs Deferred)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified `v0.4.0` build, 121-suite test results, KohikoDE tray verification, 4-loader server + client multiplayer matrix, performance metrics, and honest limitations
- [CHANGELOG.md](CHANGELOG.md) — Full milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 4.1+
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see full license text in [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local mod/pack/world metadata parsing, Modrinth v2 / CurseForge v1 API conventions, dependency/update metadata handling, and modpack manifests are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). Optional offline-capable local account in-game skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) as an explicitly user-confirmed optional runtime mod. hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
