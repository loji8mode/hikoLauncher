# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic automatic dependency resolution, safe compatible updates, modpack & preset management, accurate 3D Minecraft skin rendering, native Linux system tray integration, and integrated local dedicated Minecraft server hosting with automatic evidence-based server mod classification — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Milestone — Automatic Server Mod Classification, Dependency Resolution & Compatibility Validation (`v0.4.1`, Milestone 4.1)

Milestone 4.1 upgrades local dedicated server creation and management so users can turn any modded client profile into a clean, working dedicated server without manually researching every installed mod — while preserving the approved **4-tab** Qt 6 Widgets GUI and all existing client functionality:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge, and Modpack profiles), live synced mod/world/resource-pack/shader counts, validated custom icons/covers, safe duplication & deletion, `Import` / `Export Profile...` (`.hikoprofile.zip` and `.mrpack`), **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with authentic default or custom skin head avatar, real **Install & Play / Play / Cancel / Stop Game**, live **Downloads** queue, and automatic hiding into the native Linux system tray once Minecraft starts.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, right-eliding **Preset** selector (`Apply` + `Presets ▾`), **Repo / URL...** button, debounced live online search across **Modrinth** (and **CurseForge** when configured with a personal API key), compatibility filtering, async thumbnails (`RemoteMediaCache`), native **Project Details**, **Automatic Dependency Resolution & Transactional Install Preview**, **Modpack Installation**, and the independent right-side **Installed Content** panel with **`Install Missing Dependencies (N)`**, **`Check Updates`**, **`Update All (N)`**, **`[Pinned]`**, and release-channel controls.
3. **Local Servers** — Real, independent local dedicated Minecraft server management with **Evidence-Based Mod Classification & Compatibility Validation (`v0.4.1`)**:
   - **Evidence-Based Server Mod Classification (`ServerModClassifier`):** Zero hardcoded mod lists. Statically inspects Fabric (`fabric.mod.json` `environment`, entrypoints, mixin configs, `depends`/`breaks`/`conflicts`, `provides`, nested `jars`) and Forge/NeoForge (`mods.toml`/`neoforge.mods.toml` `clientSideOnly`, advisory `displayTest`, dependency `side`/`type`, `jarjar`) JAR metadata combined with batched, hash-verified, cached **Modrinth** provider metadata (`POST /v2/version_files` + `GET /v2/projects?ids=[...]`, ≤100 per request, offline-capable). Classifies every mod into one of **8 explicit outcomes** (`ConfirmedClientOnly`, `ConfirmedServerOnly`, `ClientAndServerCompatible`, `ServerCompatibleClientOptional`, `EmbeddedDependency`, `UnknownEnvironment`, `Incompatible`, `Conflicting`) with confidence (`High`/`Medium`/`Low`), structured evidence audit trails, and conservative handling of contradictory or ambiguous evidence.
   - **3 Creation Modes (`CreateServerWizard`):**
     - **Create New Server from Scratch** (Vanilla, Fabric, Forge, NeoForge),
     - **Create from Existing Client Profile (Automatic Mod Analysis)** — 7-column analysis table, 7 filters (`All Mods`, `Included`, `Excluded`, `Client-Only`, `Unknown`, `Conflicts`, `Missing Dependencies`), quick actions (`Select Recommended`, `Exclude Client-Only`, `Review Unknown`, `Resolve Missing Deps`, `Re-Analyze`), environment-aware server dependency resolution (auto-downloading missing server dependencies like `Balm`/`Shogi` without modifying the source profile), safe mod-linked config recommendations, manual override warnings, full **Step 3 Installation Plan Confirmation** (copied files, provider downloads, excluded client-only mods, storage/download estimates), and journaled transactional execution with crash recovery,
     - **Create from Existing World** (from a hikoLauncher profile world, local folder, or `.zip` archive with NBT `level.dat` inspection, version/dimension detection, and explicit unsafe-downgrade warnings).
   - **Independent Server Audit, Advisory Client Compatibility & Startup Diagnostics (`ServerCompatibilityDialog`, `ClientServerCompatDialog`, `LocalServersPage`):**
     - **`Analyze Compatibility`** audits any existing dedicated server for accidentally installed client-only mods, missing/disabled dependencies, duplicates, version/loader mismatches, and unknown environments, proposing an explicit confirmed repair plan (blocked while server is running).
     - **`Client Compatibility...`** provides diagnostic, advisory comparison between a selected client profile and a dedicated server (distinguishing matching common mods, client-only mods OK on client only, server-only mods OK on server only, version differences, and missing required mods without ever mutating client content).
     - **Server Startup Failure Diagnostics:** Detects client-only mod crashes (`NoClassDefFoundError` / `InvalidEnvironmentException`), missing mods/dependencies, duplicate mod IDs, incompatible Java versions, port binding conflicts, memory errors, EULA rejections, and world/mod errors in server logs with one-click recovery actions.
   - **Official Dedicated Server Installation & Supervision (`ServerInstallerService`, `ServerProcessManager`):** Official Mojang `server.jar` (SHA-1 verified), official Fabric server launcher (`fabric-server-launch.jar`), and official Forge/NeoForge `--installServer` processors (`@unix_args.txt nogui`); explicit Minecraft EULA (`https://aka.ms/MinecraftEULA`); loopback-only `127.0.0.1` + `online-mode=true` defaults; `QTcpServer` port conflict checks; round-trip `server.properties` preserving comments/unknown keys; bounded `1,500`-line console ring buffer + disk logs; Worlds management; and independent Server Mods management.
4. **Settings** — Two-pane 15-category Settings featuring **General** (5 native Linux System Tray Integration preferences), **Accounts** (authentic 9-character default skins, perspective-correct Z-buffered 3D preview, custom PNG/HTTPS skins, optional `CustomSkinLoader` sync), **Java & Performance** (non-blocking Linux JVM discovery + verified Adoptium Temurin installer), and **Content Sources, Network & Storage** (`Schema v9 (Healthy)`, optional `0600` CurseForge API key, Offline Mode, staging cleanup, KohikoDE-safe `DirectoryOpener`).

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or desktop-environment configuration files are ever modified or deleted.**
- **Strict Client/Server Isolation:** Dedicated servers live independently under `<dataRoot>/servers/<server-uuid>/server/` (never sharing or symlinking client profile `mods/`, `config/`, or `saves/`). Source client profiles are never mutated during server creation, dependency resolution, or compatibility checks.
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

### Run Automated Tests (133 Suites + Large-Profile 50–500 Mod Benchmarks)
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
- `--verify-m41 <dir>` / `--verify-m41-gui <dir>` — Stage 4.1D real-mod classification, automatic server dependency resolution, 4-loader mixed-profile server + multiplayer client verification, visible-vs-hidden CPU % measurement & GUI screenshot runner (run inside `xvfb-run` with an isolated `--data-dir`).
- `--verify-m40d <dir>` / `--verify-tray <dir>` / `--verify-tray-notray <dir>` — Milestone 4.0 dedicated server & native KohikoDE tray verification runners.
- `--verify-sigchld [--test-managed-java25]` — Verify `SIGCHLD` normalization, Java discovery, and optional isolated managed Java 25 installation.
- `--verify-m34 <dir>` / `--verify-m33 <dir>` / `--verify-m32 <dir>` / `--verify-m31 <dir>` / `--verify-browser <dir>` / `--verify-content <dir>` — Earlier milestone verification runners.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Complete `v0.4.1` architecture (`ServerModClassifier`, `ServerCompatibilityService`, batched provider lookups, dedicated server services, `TrayVisibilityPolicy`, SQLite schema v9, skin renderer, dependency resolver)
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout + native system tray
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Unit-Tested vs Planned vs Deferred)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified `v0.4.1` build, 133-suite test results, real-mod 4-loader classification & live multiplayer matrix, 50–500 mod benchmarks, visible vs hidden CPU % metrics, and honest limitations
- [CHANGELOG.md](CHANGELOG.md) — Full milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 4.2+
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see full license text in [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local mod/pack/world metadata parsing, Modrinth v2 / CurseForge v1 API conventions, dependency/update metadata handling, and modpack manifests are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). Optional offline-capable local account in-game skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) as an explicitly user-confirmed optional runtime mod. hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
