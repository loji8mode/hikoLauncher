# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic automatic dependency resolution, safe compatible updates, modpack & preset management, custom local account skins, and upcoming integrated local dedicated Minecraft server hosting — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Milestone — Accurate Minecraft Skin Rendering and Missing Dependency Installation (`v0.3.4`, Milestone 3.4)

Milestone 3.4 is a focused corrective milestone that replaces the earlier approximate skin renderer and synthetic fallback Steve with an **exact, Z-buffered Minecraft Java Edition player-model renderer** powered by **authentic official default Minecraft skins** (all 9 modern characters in Classic and Slim variants extracted locally from official Minecraft client JARs — never bundled in the repository), and adds one-click **`Install Missing Dependencies`** directly inside **Browse** — while preserving the approved **4-tab** native Qt 6 Widgets GUI:

1. **Home / Play** — Real SQLite-backed unified profile library (Vanilla, Fabric, Forge, NeoForge, and Modpack profiles), live synced mod (enabled/total), world, resource pack, and shader counts, validated custom icons/covers, safe duplication & deletion, `Import` / `Export Profile...` (`.hikoprofile.zip` and `.mrpack`), **Verify / Repair Minecraft Files**, **View Game Logs...**, and persistent Bottom Launch Panel with authentic default or custom skin head avatar, real **Install & Play / Play / Cancel / Stop Game**, and live **Downloads** queue.
2. **Browse** — Independent destination profile selector persisted separately from Home, `+ New Profile`, right-eliding **Preset** selector (`Apply` + `Presets ▾`), **Repo / URL...** button, debounced live online search across **Modrinth** (and **CurseForge** when configured with a personal user API key), compatibility filtering, async thumbnails (`RemoteMediaCache`), native **Project Details** (`ContentDetailDialog`), **Automatic Dependency Resolution & Transactional Install Preview** (`DependencyDialog`), **Modpack Installation** (`ModpackInstallDialog`), plus the independent right-side **Installed Content** panel featuring:
   - Profile-wide **`Install Missing Dependencies (N)`** button targeting the selected Browse profile (plus Bulk menu integration),
   - Per-mod **`Install Missing Dependencies...`** context-menu action and rich multi-line dependency tooltips on `Missing Dep` / `Disabled Dep` items,
   - **`MissingDependenciesDialog`** confirmation preview showing requirers, required version ranges, providers, sizes, disabled-mod re-enable actions, incompatible-version updates, transitive dependencies, optional dependencies (unchecked by default), conflicts, and honest unresolved items — executed atomically through `ContentTransactionService`,
   - **`Check Updates`**, **`Update All (N)`**, **`[Pinned]`**, per-item release channels, **`ContentUpdateDialog`**, and dependent-mod removal/disable warnings.
3. **Local Servers** — Minecraft server-only CPU/RAM resource usage graph, compact server list, and Server Wizard wired to real persistent profiles and live Mojang versions (prototype UI; real local server hosting is scheduled for Milestone 4.0).
4. **Settings** — Two-pane 15-category Settings featuring:
   - **Accounts** — Persistent local accounts with authentic 9-character default skin selection (`Steve`, `Alex`, `Ari`, `Efe`, `Kai`, `Makena`, `Noor`, `Sunny`, `Zuri` in Classic 4px & Slim 3px variants), exact Mojang `DefaultPlayerSkin` UUID hash automatic selection, local/official Mojang default-asset extraction (`Fetch Official Minecraft Default Skins`), custom PNG & HTTPS URL import (`64×64` modern + `64×32` legacy UV conversion), interactive perspective-correct Z-buffered 3D preview (`Front` / `3/4` / `Back` + `Show Outer Layers`), skin head avatars, and optional offline-capable in-game rendering via GPL-3.0 `CustomSkinLoader`.
   - **Java & Performance** — Non-blocking Linux JVM discovery (Java 8/17/21/25/27+), stale invalid-runtime recovery, and SHA-256-verified Eclipse Adoptium Temurin managed Java installation.
   - **Content Sources** — Provider enable/disable, priority reordering, live async `Test Connection`, owner-only `0600` optional personal CurseForge API key storage, and persistent default update release channels.
   - **Network & ZeroTier** — Real **Offline Mode** (serving cached API/update results honestly without falsely claiming "Up to date"; custom & cached default local skins remain fully usable offline).
   - **Storage** — Real XDG paths, `Schema v8 (Healthy)`, live `cache/modpack_staging` disk-usage reporting with **`Clean Temporary Staging`**, and KohikoDE-safe folder opening (`DirectoryOpener`).

### Key Improvements in `v0.3.4`
- **Pixel-Perfect Minecraft Java Edition 3D Skin Renderer (`SkinModelGeometry.h`, `SkinPreviewWidget`):** Pure-C++20 perspective-correct software Z-buffered triangle rasterizer with exact Minecraft `PlayerModel` geometry (`Head 8×8×8`, `Torso 8×12×4`, `Classic arms 4×12×4`, `Slim arms 3×12×4`, `Legs 4×12×4`, total base height = `32` units, `Hat +0.5/side`, `Jacket/Sleeves/Pants +0.25/side`), exact `ModelPart$Cube` 6-face UV coordinates (including flipped Bottom V), 1:1 non-stretching projection, nearest-neighbor sampling, and double-sided outer layers. Visually verified pixel-for-pixel against real in-game Minecraft `1.21.1` third-person rendering for both Classic and Slim asymmetric skins.
- **Authentic Official Default Skins (Never Synthetic, Never Bundled in GPL Repo):** Extracts all 18 official default skin PNGs (`wide` & `slim` × 9 characters) directly from locally installed official Minecraft client JARs (or downloads an official Mojang client JAR via the existing `MinecraftVersionService` + `DownloadManager` when none is present locally) into `<dataRoot>/skins/defaults/`. Implements Mojang's exact `DefaultPlayerSkin` UUID selection (`Math.floorMod(UUID.hashCode(), 18)` for `1.19.3+`/`26.x`, `hashCode & 1` for `<=1.19.2`), SQLite **schema v8** persistence (`skin_source`, `default_skin_id`), and `CustomSkinLoader` sync for explicitly chosen default characters.
- **Browse `Install Missing Dependencies` (`MissingDependencyService`, `MissingDependenciesDialog`):** Reuses the existing `DependencyResolver`, `DependencyResolutionCoordinator`, `ContentMetadataParser`, and `ContentTransactionService` without creating a competing resolver. Automatically skips built-in components (`minecraft`, `java`, `fabricloader`, `forge`, `neoforge`, `mixinextras`, `fmlcore`, etc.), embedded JARs, Fabric `provides`, and already-satisfied deps; re-enables compatible disabled mods without re-downloading; respects version pins and MC-prefixed/loader-suffixed Modrinth version numbers (`mc26.3-0.9.3-fabric`, `mc1.21.1-0.8.13-fabric`); never guesses arbitrary mods by display name; and installs resolved dependencies transactionally with rollback safety.

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or desktop-environment configuration files are ever modified or deleted.**
- **Zero proprietary Minecraft textures in the GPL repository or source archives:** Default character PNGs are extracted locally at runtime from official Minecraft client JARs into launcher-managed storage (`skins/defaults/`).
- Default data is isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v8**, `provider_secrets.ini` with `0600` permissions when configured, managed custom skins under `skins/<accountId>.png` and extracted default skins under `skins/defaults/{wide,slim}/`, shared immutable `shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}}/`, isolated mutable `profiles/<uuid>/{game,natives,logs}/`, `presets/<id>/files/`, `cache/{content_icons,remote_media,staging,modpack_staging,journals}/`, `media/`, `logs/`, `servers/`, `backups/`).
- `--data-dir <path>` isolates SQLite, secrets, skins, caches, journals, game data, and `settings.ini` for safe testing.
- **Zero embedded or borrowed API keys:** CurseForge never embeds or extracts third-party keys; optional personal keys are stored exclusively in owner-only `0600` local files, never logged, never cached in SQLite, and never archived.
- **Zero web views & zero AI heuristics:** Dependency solving, update selection, and 3D skin preview rendering are 100% native Qt C++.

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

### Run Automated Tests (107 Suites + 180-File Benchmark)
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
- `--data-dir <path>` — Use a completely isolated data, cache, skins, journals, secrets, and settings directory.
- `--verify-m34 <dir>` — End-to-end Milestone 3.4 live verification (official 18-variant default skin extraction, authentic Steve/Alex/default showcase & asymmetric Classic/Slim preview sheets, Browse `Install Missing Dependencies` across Fabric `26.3`, Fabric `1.21.1` shared-dep & conflict safety, Forge `1.20.1`, NeoForge `1.21.1`, real Minecraft launches, and real in-game third-person F5/F2 skin comparisons).
- `--verify-sigchld [--test-managed-java25]` — Verify `SIGCHLD` normalization, system Java discovery, and optional isolated managed Java 25 installation.
- `--verify-m33 <dir>` / `--verify-m32 <dir>` / `--verify-m31 <dir>` / `--verify-browser <dir>` / `--verify-content <dir>` / `--verify-vanilla <dir>` / `--verify-fabric <dir>` / `--verify-forge <dir>` / `--verify-neoforge <dir>` — Earlier milestone verification runners.

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Complete `v0.3.4` architecture (`SkinModelGeometry`, Z-buffered 3D skin renderer, authentic default skins, `MissingDependencyService`, `MissingDependenciesDialog`, SQLite schema v8, and upstream references)
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix (Implemented vs Unit-Tested vs Interactive Mock vs Planned Backend)
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified `v0.3.4` build, 107-suite test results, live 4-loader verification matrix, and remaining honest limitations
- [CHANGELOG.md](CHANGELOG.md) — Full milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide for Milestone 4.0 (Local Server Management)
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries for coding agents

## License & Attribution

Licensed under **GPL-3.0-only** (see full license text in [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local mod/pack/world metadata parsing, Modrinth v2 / CurseForge v1 API conventions, dependency/update metadata handling, and modpack manifests are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). Optional offline-capable local account in-game skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) as an explicitly user-confirmed optional runtime mod. hikoLauncher uses its own independent identity, branding, UI, and never reuses upstream authentication credentials or API secrets.
