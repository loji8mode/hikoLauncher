# hikoLauncher — Architecture Document

## 1. Current Milestone 2.2 Architecture (Real Vanilla Minecraft Installation & Launching)

Milestone 2.2 builds directly on Milestone 2.0's SQLite persistence + Mojang version manifest and Milestone 2.1's real local accounts, Java discovery/compatibility/managed installation, launch configuration, and KohikoDE `DirectoryOpener` to implement the complete real **Vanilla Minecraft Java Edition** installation, verification/repair, and launching pipeline — preserving the approved 4-tab native Qt 6 Widgets GUI and keeping `hiko_core` strictly decoupled from `Qt6::Widgets`.

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                    # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg      # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                         # Entry point, --data-dir, --preview-startup-update, --screenshot-tour, --verify-vanilla
│   ├── core/                            # hiko_core (Qt6::Core + Qt6::Sql + Qt6::Network; ZERO Qt6::Widgets)
│   │   ├── Models.h                     # Domain structs & enums (GameProfile, ProfileInstallState, Account, JavaRuntime, EffectiveLaunchConfig, etc.)
│   │   ├── BackendBoundary.h            # Service contracts for future mod loaders / providers / local servers
│   │   ├── DataPaths.h / .cpp           # XDG isolated directory layout (shared/{versions,libraries,assets,log_configs,java}, profiles/<uuid>/{game,natives,logs}), path containment, symlink-safe ops
│   │   ├── DirectoryOpener.h / .cpp     # KohikoDE-safe centralized Linux directory opener (XDG MIME + direct FM + xdg-open)
│   │   ├── Database.h / .cpp            # Versioned SQLite engine (schema v2), WAL, quick_check, corrupt-DB preservation
│   │   ├── AccountRepository.h / .cpp   # Persistent local offline accounts, MC username validation, safe delete/reference cleanup
│   │   ├── MinecraftVersionService.*    # Async Mojang version_manifest_v2 + per-version javaVersion caching + fallback rules
│   │   ├── MinecraftMetadata.h / .cpp   # Complete official Mojang per-version JSON parser (modern arguments + legacy minecraftArguments), Linux rule evaluation, Maven library & native selection, asset index parser
│   │   ├── DownloadManager.h / .cpp     # Reusable bounded-concurrency async downloader, canonical path deduplication, streaming SHA-1/size verification, atomic temp publish, retry, cancel, speed/ETA
│   │   ├── ArchiveExtractor.h / .cpp    # Safe native JAR extraction (pre-extraction path/symlink validation, META-INF exclusion) + legacy virtual/resources asset reconstruction
│   │   ├── MinecraftLaunchBuilder.*     # RFC 4122 UUIDv3 offline identity (OfflinePlayer:<user>), modern/legacy launch args, placeholder validation, token redaction, structured gamemoderun/mangohud wrapping
│   │   ├── MinecraftLauncherService.*   # End-to-end Vanilla install, verify/repair, QProcess launch/stop, Log4j2 XML decoder, readiness confirmation, latest.log persistence, deterministic crash analyzer
│   │   ├── JavaRuntimeService.h / .cpp  # Non-blocking Linux Java discovery, executable probing, deduplication, compatibility selection
│   │   ├── JavaInstallerService.*       # Verified Eclipse Adoptium Temurin API v3 downloader, SHA-256 verification, safe tar extraction
│   │   ├── LaunchConfig.h / .cpp        # Memory recommendations/validation, structured JVM arg tokenizer, effective launch config resolver
│   │   ├── ProfileRepository.h / .cpp   # Persistent unified profile CRUD, isolated game dirs, install_state & last_played_at updates, duplication, safe deletion, disk scan
│   │   ├── MockData.h / .cpp            # Remaining prototype mock datasets (catalog, presets, servers, backups) + read-only Linux probes
│   │   └── AppState.h / .cpp            # Reactive central state coordinating all real repositories/services + mirroring active downloads into Downloads UI + isolated QSettings
│   ├── theme/
│   │   └── ThemeManager.h / .cpp        # Centralized Dark (default), Light, and System themes + QSS
│   ├── widgets/                         # Reusable UI components
│   │   ├── ProfileMediaManager.*        # QImageReader validation, safe downscaling, managed PNG copy into media/{icons,covers}/
│   │   ├── IconFactory.*                # High-DPI SVG & vector icons + custom/procedural profile icon & cover renderer
│   │   ├── Badge.*                      # Theme-aware status/tag pill widget
│   │   ├── EmptyErrorLoading.h          # Reusable Empty / Error / Loading state widget
│   │   ├── LogViewerWidget.*            # Reusable log viewer with live append, search, severity filter, export, Open Logs Folder, deterministic crash hints
│   │   ├── SettingsSection.*            # Reusable settings card + row layout
│   │   ├── ServerResourceGraphWidget.*  # Dual-series Minecraft-server-only CPU (green) + RAM (pink) graph
│   │   └── TrayManager.*                # QSystemTrayIcon background mode integration
│   ├── dialogs/                         # Contextual editors, wizards, and secondary managers
│   │   ├── CreateInstanceDialog.*       # Real Mojang version selector, loader selector, custom icon/cover import, Duplicate/Java overrides
│   │   ├── JavaInstallDialog.*          # Confirmed Eclipse Adoptium Temurin JRE install dialog (version/size/SHA-256 preview + progress/cancel)
│   │   ├── InstanceVersionEditorDialog.*# Shared persistent Profile Editor (General + real Verify/Repair, Java & Memory, Launch Args, live Profile Logs)
│   │   ├── ContentDetailDialog.*        # Browse details dialog (honest planned notice)
│   │   ├── DependencyDialog.*           # Dependency preview dialog
│   │   ├── TemplateEditorDialog.*       # Preset editor + Apply Preset preview dialog
│   │   ├── CreateServerWizard.*         # 3-step server wizard populated from real profiles & real Mojang versions
│   │   ├── ServerModAnalysisDialog.*    # Server mod analysis dialog
│   │   ├── ServerManagerDialog.*        # Comprehensive Server Editor
│   │   ├── SecondaryManagerDialogs.*    # DownloadsManagerDialog (live real Minecraft download progress + real Cancel), BackupManagerDialog, ServerModImportDialog, SelectContentVersionDialog
│   │   └── SystemDialogs.*              # UpdateDialog, CloseBehaviorDialog, ResourceRefusalDialog, DiagnosticsDialog
│   ├── pages/                           # ONLY 4 permanent top-level pages
│   │   ├── HomePlayPage.*               # Real profile library (search/filter/sort) + cover preview, live install state, Verify/Repair & View Game Logs menu actions
│   │   ├── ContentBrowserPage.*         # Independent Browse target profile selector + catalog + right Installed Content panel
│   │   ├── LocalServersPage.*           # Creation controls + ServerResourceGraphWidget + compact server list
│   │   └── SettingsPage.*               # Two-pane 15-category Settings (real Accounts, real Java & Memory, real Minecraft & Storage)
│   └── mainwindow/
│       └── MainWindow.*                 # 4-tab permanent sidebar + content stack + persistent bottom launch panel (real Install/Play/Cancel/Stop Game + live progress)
└── tests/
    └── test_models.cpp                  # 23-suite automated persistence, migration, account, Java, metadata, downloader, launch builder, crash diagnostics & safety suite
```

### Target Library Separation
- **`hiko_core` (static library):** Links only `Qt6::Core`, `Qt6::Sql`, and `Qt6::Network` — **zero `Qt6::Widgets` and zero `Qt6::Gui` dependency**. All persistence, metadata parsing, shared asset/library downloading, native extraction, launch argument building, `QProcess` execution, and directory opening remain headless-ready for future `hiko-cli`.
- **`hikoLauncher` (GUI executable):** Links `hiko_core`, `Qt6::Widgets`, `Qt6::Gui`, and `Qt6::Svg`.

---

## 2. Authoritative Storage Split & Shared Immutable Cache

| Data Category | Authoritative Store | Location | Notes |
|---|---|---|---|
| **Local Accounts** | **SQLite (`accounts` table)** | `<dataRoot>/database/hiko.sqlite` | Stable UUID primary key; never keyed by display name; zero fake accounts seeded |
| **Discovered, Manual & Managed Java Runtimes** | **SQLite (`java_runtimes` table)** | `<dataRoot>/database/hiko.sqlite` | Canonicalized & deduplicated; re-validated asynchronously off GUI thread |
| **Per-Version Minecraft Java Requirements** | **SQLite (`mc_version_java_reqs` table)** | `<dataRoot>/database/hiko.sqlite` | Official Mojang package `javaVersion` metadata cached for offline use |
| **Unified Minecraft Profiles & Launch Overrides** | **SQLite (`profiles` table)** | `<dataRoot>/database/hiko.sqlite` | Transactional CRUD via `ProfileRepository`; persists honest `install_state` & confirmed `last_played_at` |
| **Cached Official Mojang Version Manifest** | **SQLite (`mc_versions`, `metadata_state`)** | `<dataRoot>/database/hiko.sqlite` | Raw JSON fallback copy written atomically via `QSaveFile` to `<dataRoot>/cache/mojang_version_manifest_v2.json` |
| **Persistent Application Relations** | **SQLite (`app_relations` table)** | `<dataRoot>/database/hiko.sqlite` | Independent Home launch target vs Browse destination + active account |
| **Shared Immutable Minecraft Game Files** | **Filesystem (Shared Cache)** | `<dataRoot>/shared/versions/<id>/`<br>`<dataRoot>/shared/libraries/`<br>`<dataRoot>/shared/assets/{indexes,objects,virtual}/`<br>`<dataRoot>/shared/log_configs/` | Downloaded once, SHA-1 + size verified via atomic temp publish, and reused across all profiles sharing the same version/assets/libraries (0 duplicate bytes) |
| **Launcher-Managed Java Runtimes** | **Filesystem** | `<dataRoot>/shared/java/` | Verified Eclipse Adoptium Temurin JREs; system Java is never touched |
| **Per-Profile Mutable Game Files, Natives & Logs** | **Filesystem (Isolated per Profile)** | `<dataRoot>/profiles/<profile-uuid>/game/`<br>`<dataRoot>/profiles/<profile-uuid>/natives/<mcVer>/`<br>`<dataRoot>/profiles/<profile-uuid>/logs/latest.log` | Completely isolated per profile (`saves/`, `mods/`, `config/`, `options.txt`, `resourcepacks/`, `shaderpacks/`, `crash-reports/`). Targeted Verify / Repair never touches mutable profile files |
| **Managed Custom Profile Icons & Covers** | **Filesystem + relative path in SQLite** | `<dataRoot>/media/{icons,covers}/` | Validated downscaled PNG copies via `ProfileMediaManager` |
| **Global Application & Launch Preferences** | **`QSettings`** | `~/.config/hikoLauncher-dev/hikoLauncher-gui.conf` (or `<customDataRoot>/settings.ini` in isolated `--data-dir` / test runs) | Isolated `--data-dir` mode never modifies normal user preferences |

---

## 3. Vanilla Minecraft Installation & Launching Pipeline (`MinecraftLauncherService`)

1. **Pre-Flight Validation:** Rejects non-Vanilla loaders honestly (`Milestone 2.3`), verifies a valid local account is selected, and checks compatible Java via `LaunchConfig::resolveEffectiveConfig()`. If no compatible Java is installed, emits `javaInstallRequired` to prompt `JavaInstallDialog` (never auto-downloading silently and never launching with an incompatible JVM).
2. **Per-Version Metadata (`MinecraftMetadata`):** Loads cached `shared/versions/<id>/<id>.json` or downloads from Mojang's official package URL (SHA-1 verified, atomic `QSaveFile` write). Parses **both modern `arguments` (`jvm` + `game` + Linux/arch/feature rules)** and **legacy `minecraftArguments` + native classifier JARs** (`natives-linux` / `${arch}` substitution). Evaluates platform rules for Linux `x86_64` and rejects unsafe path traversal in version IDs or Maven/asset paths.
3. **Asset Index & Shared File Verification (`DownloadManager`):** Loads/fetches `shared/assets/indexes/<assetId>.json` (SHA-1 verified), collects all required files (client JAR, platform-filtered libraries, native classifier JARs, optional `logging.client` XML, and every asset object in `shared/assets/objects/<hh>/<hash>`), deduplicates by canonical destination path, pre-validates existing files via streaming SHA-1 + size (skipping valid cached files with 0 network I/O), and downloads only missing/corrupted files using bounded concurrency (`Settings -> Downloads` limit), retry, cancel, and atomic temp-file promotion.
4. **Honest Install State & Targeted Repair:** Transitions `ProfileInstallState` honestly (`CheckingFiles` → `WaitingForJava` → `Installing`/`Verifying` → `Installed`, or `Corrupted`/`Failed` on cancel/error). `Verify / Repair Files` re-validates only immutable shared files and never deletes or overwrites worlds, mods, configs, resource packs, or screenshots.
5. **Natives, Legacy Assets & Structured Launch (`ArchiveExtractor` + `MinecraftLaunchBuilder`):**
   - Extracts legacy native classifier JARs safely (validates archive entries via `unzip -Z` before extraction, blocking `/`, `..`, and symlinks, respecting `META-INF/` exclusions) into isolated `profiles/<uuid>/natives/<id>/`.
   - Reconstructs legacy `virtual` or `map_to_resources` asset layouts when indicated by the asset index.
   - Generates standard deterministic RFC 4122 UUIDv3 offline identity (`MD5("OfflinePlayer:" + username)` with version 3 & RFC 4122 variant bits).
   - Resolves placeholders (`${auth_player_name}`, `${version_name}`, `${game_directory}`, `${assets_root}`, `${assets_index_name}`, `${auth_uuid}`, `${auth_access_token}`, `${user_type}`, `${version_type}`, `${natives_directory}`, `${launcher_name}`, `${launcher_version}`, `${classpath}`, `${classpath_separator}`, `${library_directory}`, `${resolution_width}`, `${resolution_height}`), rejects any unresolved `${...}` placeholder, builds a structured `QStringList` (zero shell concatenation), wraps with `gamemoderun`/`mangohud` as structured argv prefixes if enabled, and produces a redacted log summary (`--accessToken [REDACTED]`).
6. **Execution, Live Logs, Readiness & Crash Diagnostics:**
   - Spawns `QProcess` inheriting full X11/Wayland/PulseAudio/PipeWire environment (`DISPLAY`, `XAUTHORITY`, etc.), sets working directory to `<profileRoot>/game/`, and decodes Mojang's Log4j2 XML output (`client-1.21.2.xml`) into clean `[Thread/LEVEL] message` lines streamed to `LogViewerWidget` and persisted to `profiles/<uuid>/logs/latest.log`.
   - Marks `Running` and updates `last_played_at` **only after observing real runtime initialization signals** (LWJGL/user + OpenAL/Sound engine/atlas creation).
   - `Stop Game` cleanly signals both the parent process and wrapped children (e.g. `gamemoderun` → `java`).
   - Deterministic `analyzeFailureOutput()` inspects exit codes, recent output, and `<gameDir>/crash-reports/` to classify Java version mismatches, invalid JVM args, OOM, missing natives/libraries, OpenGL/GLFW display failures, corrupted JARs, and network errors.

---

## 4. Prism Launcher Technical Reference & Attribution

During Milestone 2.2, the official upstream Prism Launcher repository (`https://github.com/PrismLauncher/PrismLauncher`) was inspected in a temporary separate read-only checkout at exact commit **`5c7ad67daa624687dc9a2e798f498af0082216fb`** (licensed under **GPL-3.0-only**, with **MultiMC Apache-2.0** heritage). No upstream source files were vendored verbatim into `hikoLauncher`, and zero Prism OAuth credentials, API secrets, or branding were reused.

- **Directly Studied Upstream Files & Adapted Patterns:**
  - `launcher/minecraft/Rule.cpp` — Mojang OS/arch/feature rule evaluation semantics (`allow`/`disallow` list evaluation for Linux `x86_64`, `has_custom_resolution`, `is_demo_user`).
  - `launcher/minecraft/launch/ExtractNatives.cpp` — Safe native JAR extraction respecting `extract.exclude` (`META-INF/`) and blocking path traversal / symlink escapes into per-instance native folders.
  - `launcher/minecraft/AssetsUtils.cpp` — Shared content-addressed `assets/objects/<2-char-prefix>/<sha1>` layout and legacy `virtual` / `map_to_resources` asset reconstruction.
  - `launcher/minecraft/MinecraftInstance.cpp` — Modern `arguments` vs legacy `minecraftArguments` handling, placeholder resolution, classpath deduplication, and Log4j2 config argument handling.
  - `launcher/minecraft/auth/MinecraftAccount.cpp` — Deterministic RFC 4122 UUIDv3 offline player UUID derivation (`OfflinePlayer:<username>`).

---

## 5. KohikoDE Directory-Opening Architecture (`DirectoryOpener`)

- **Root Cause Identified on Arch Linux / KohikoDE:** Under KohikoDE, `systemd --user` lacks `DISPLAY` / `XAUTHORITY`, so Qt 6's `QDesktopServices::openUrl()` via `org.freedesktop.portal.Desktop` spawns PCManFM without `DISPLAY` (`Cannot open display:`) while falsely returning `true`.
- **Centralized Solution (`src/core/DirectoryOpener.*`):** Resolves `inode/directory` via XDG `mimeapps.list` + `.desktop` `Exec=` structured parsing and launches via `QProcess::startDetached()` inheriting `hikoLauncher`'s real `DISPLAY`/`WAYLAND_DISPLAY`/`XAUTHORITY`, with direct Linux FM and `xdg-open` fallbacks. Wired to **every** folder button across the app (verified both directly and via real GUI button click in `--verify-vanilla`).

---

## 6. Planned Next Milestones

- **Milestone 2.3:** Real mod loader metadata & installation (**Fabric**, **Forge**, **NeoForge**) cleanly extending `MinecraftMetadata`, `DownloadManager`, and `MinecraftLaunchBuilder`.
- **Milestone 2.4+:** Real Microsoft OAuth authentication, live multi-source content providers (Modrinth / CurseForge), deterministic dependency resolution, and real local dedicated server `QProcess` hosting.
