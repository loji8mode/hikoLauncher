# hikoLauncher — Architecture Document

## 1. Current Milestone 2.1 Architecture (Real Accounts, Java Management, Launch Config & KohikoDE Fix)

Milestone 2.1 builds directly on Milestone 2.0's SQLite persistence and Mojang version metadata to add real local account management, real asynchronous Linux Java discovery/probing/compatibility selection, verified Eclipse Adoptium Temurin managed runtime installation, persistent global & per-profile launch configuration, and a centralized KohikoDE-safe directory opener — preserving the approved 4-tab native Qt 6 Widgets GUI and keeping `hiko_core` strictly decoupled from `Qt6::Widgets`.

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                    # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg      # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                         # Entry point, --data-dir, --preview-startup-update, --screenshot-tour
│   ├── core/                            # hiko_core (Qt6::Core + Qt6::Sql + Qt6::Network; ZERO Qt6::Widgets)
│   │   ├── Models.h                     # Domain structs & enums (GameProfile, Account, JavaRuntime, MinecraftJavaRequirement, EffectiveLaunchConfig, etc.)
│   │   ├── BackendBoundary.h            # Service contracts for future Minecraft launch / server backend
│   │   ├── DataPaths.h / .cpp           # XDG isolated directory layout, path containment, symlink-safe copy/delete
│   │   ├── DirectoryOpener.h / .cpp     # KohikoDE-safe centralized Linux directory opener (XDG MIME + direct FM + xdg-open)
│   │   ├── Database.h / .cpp            # Versioned SQLite engine (schema v1 -> v2 migration), WAL, quick_check, corrupt-DB preservation
│   │   ├── AccountRepository.h / .cpp   # Persistent local offline accounts, MC username validation, safe delete/reference cleanup
│   │   ├── MinecraftVersionService.*    # Async Mojang version_manifest_v2 + per-version javaVersion caching + Prism-informed fallback rules
│   │   ├── JavaRuntimeService.h / .cpp  # Non-blocking Linux Java discovery, executable probing, deduplication, compatibility selection
│   │   ├── JavaInstallerService.*       # Verified Eclipse Adoptium Temurin API v3 downloader, SHA-256 verification, safe tar extraction
│   │   ├── LaunchConfig.h / .cpp        # Memory recommendations/validation, structured JVM arg tokenizer, effective launch config resolver
│   │   ├── ProfileRepository.h / .cpp   # Persistent unified profile CRUD, isolated game dirs, duplication, safe deletion, disk scan
│   │   ├── MockData.h / .cpp            # Remaining prototype mock datasets (catalog, presets, servers, downloads, backups) + read-only Linux probes
│   │   └── AppState.h / .cpp            # Reactive central state coordinating all real repositories/services + isolated QSettings
│   ├── theme/
│   │   └── ThemeManager.h / .cpp        # Centralized Dark (default), Light, and System themes + QSS
│   ├── widgets/                         # Reusable UI components
│   │   ├── ProfileMediaManager.*        # QImageReader validation, safe downscaling, managed PNG copy into media/{icons,covers}/
│   │   ├── IconFactory.*                # High-DPI SVG & vector icons + custom/procedural profile icon & cover renderer
│   │   ├── Badge.*                      # Theme-aware status/tag pill widget
│   │   ├── EmptyErrorLoading.h          # Reusable Empty / Error / Loading state widget
│   │   ├── LogViewerWidget.*            # Reusable log viewer with search, severity filter, export, deterministic hints
│   │   ├── SettingsSection.*            # Reusable settings card + row layout
│   │   ├── ServerResourceGraphWidget.*  # Dual-series Minecraft-server-only CPU (green) + RAM (pink) graph
│   │   └── TrayManager.*                # QSystemTrayIcon background mode integration
│   ├── dialogs/                         # Contextual editors, wizards, and secondary managers
│   │   ├── CreateInstanceDialog.*       # Real Mojang version selector, loader selector, custom icon/cover import, Duplicate/Java overrides
│   │   ├── JavaInstallDialog.*          # Confirmed Eclipse Adoptium Temurin JRE install dialog (version/size/SHA-256 preview + progress/cancel)
│   │   ├── InstanceVersionEditorDialog.*# Shared persistent Profile Editor (General, real Java & Memory, Launch Args + Effective Config Summary)
│   │   ├── ContentDetailDialog.*        # Browse details dialog (honest planned notice)
│   │   ├── DependencyDialog.*           # Dependency preview dialog
│   │   ├── TemplateEditorDialog.*       # Preset editor + Apply Preset preview dialog
│   │   ├── CreateServerWizard.*         # 3-step server wizard populated from real profiles & real Mojang versions
│   │   ├── ServerModAnalysisDialog.*    # Server mod analysis dialog
│   │   ├── ServerManagerDialog.*        # Comprehensive Server Editor
│   │   ├── SecondaryManagerDialogs.*    # DownloadsManagerDialog, BackupManagerDialog, ServerModImportDialog, SelectContentVersionDialog
│   │   └── SystemDialogs.*              # UpdateDialog, CloseBehaviorDialog, ResourceRefusalDialog, DiagnosticsDialog
│   ├── pages/                           # ONLY 4 permanent top-level pages
│   │   ├── HomePlayPage.*               # Real profile library (search/filter/sort) + cover preview / empty state / safe delete
│   │   ├── ContentBrowserPage.*         # Independent Browse target profile selector + catalog + right Installed Content panel
│   │   ├── LocalServersPage.*           # Creation controls + ServerResourceGraphWidget + compact server list
│   │   └── SettingsPage.*               # Two-pane 15-category Settings (real Accounts, real Java & Memory, real Minecraft & Storage)
│   └── mainwindow/
│       └── MainWindow.*                 # 4-tab permanent sidebar + content stack + persistent bottom launch panel (real active account)
└── tests/
    └── test_models.cpp                  # 17-suite automated persistence, migration, account, Java, launch config & directory safety suite
```

### Target Library Separation
- **`hiko_core` (static library):** Links only `Qt6::Core`, `Qt6::Sql`, and `Qt6::Network` — **zero `Qt6::Widgets` and zero `Qt6::Gui` dependency**. All persistence, migrations, account validation, Java discovery/compatibility/installation, launch config resolution, and directory opening remain headless-ready for future `hiko-cli`.
- **`hikoLauncher` (GUI executable):** Links `hiko_core`, `Qt6::Widgets`, `Qt6::Gui`, and `Qt6::Svg`.

---

## 2. Authoritative Storage Split

| Data Category | Authoritative Store | Location | Notes |
|---|---|---|---|
| **Local Accounts** (`id`, `username`, `account_type`, `is_default`, `avatar_color`, `avatar_path`, timestamps) | **SQLite (`accounts` table)** | `<dataRoot>/database/hiko.sqlite` | Stable UUID primary key; never keyed by display name; zero fake accounts seeded |
| **Discovered, Manual & Managed Java Runtimes** | **SQLite (`java_runtimes` table)** | `<dataRoot>/database/hiko.sqlite` | Canonicalized & deduplicated; re-validated asynchronously off GUI thread |
| **Per-Version Minecraft Java Requirements** | **SQLite (`mc_version_java_reqs` table)** | `<dataRoot>/database/hiko.sqlite` | Official Mojang package `javaVersion` metadata cached for offline use |
| **Unified Minecraft Profiles & Per-Profile Overrides** (Java mode/path, memory, JVM args, window, fullscreen, GameMode/MangoHud, account override) | **SQLite (`profiles` table)** | `<dataRoot>/database/hiko.sqlite` | Transactional CRUD via `ProfileRepository`; v1 → v2 additive migration preserves all v0.2.0 profiles |
| **Cached Official Mojang Version Manifest** | **SQLite (`mc_versions` & `metadata_state`)** | `<dataRoot>/database/hiko.sqlite` | Raw JSON fallback copy written atomically via `QSaveFile` to `<dataRoot>/cache/mojang_version_manifest_v2.json` |
| **Persistent Application Relations** (`active_account_id`, `selected_launch_profile_id`, `selected_browse_profile_id`) | **SQLite (`app_relations` table)** | `<dataRoot>/database/hiko.sqlite` | Independent Home launch target vs Browse destination + active account |
| **Launcher-Managed Java Runtimes** | **Filesystem** | `<dataRoot>/shared/java/` | Verified Eclipse Adoptium Temurin JREs; system Java is never touched |
| **Per-Profile Mutable Game Files** | **Filesystem** | `<dataRoot>/profiles/<profile-uuid>/game/` | Isolated `mods/`, `saves/`, `config/`, `resourcepacks/`, `shaderpacks/` |
| **Managed Custom Profile Icons & Covers** | **Filesystem + relative path in SQLite** | `<dataRoot>/media/{icons,covers}/` | Validated downscaled PNG copies via `ProfileMediaManager` |
| **Global Application & Launch Preferences** (theme, accent, scale, language, offline toggle, `autoSelectJava`, `defaultJavaPath`, `autoRamAllocation`, `globalMinRamMb`, `globalMaxRamMb`, `globalJvmArgs`, `defaultGameWidth/Height/Maximized/Fullscreen`, `useGameMode`, `useMangoHud`, concurrency, retention, server policy) | **`QSettings`** | `~/.config/hikoLauncher-dev/hikoLauncher-gui.conf` (or `<customDataRoot>/settings.ini` in isolated `--data-dir` / test runs) | Isolated `--data-dir` mode never modifies normal user preferences |

---

## 3. SQLite Schema (`v2`) & Safe Migrations

- **Schema v1 (Milestone 2.0):** `schema_migrations`, `profiles`, `mc_versions`, `metadata_state`, `app_relations`.
- **Schema v2 Migration (Milestone 2.1 — Transactional & Additive):**
  - Adds `accounts` (`idx_accounts_created`), `java_runtimes` (`idx_java_major`), and `mc_version_java_reqs`.
  - Safely adds `java_override_mode`, `use_global_jvm_args`, `use_global_window`, `fullscreen`, and `use_global_perf` columns to `profiles` via idempotent `PRAGMA table_info` + `ALTER TABLE` checks, backfilling existing v1 manual Java/JVM overrides without altering or losing any existing v0.2.0 profile records.
- **Corruption & Future-Schema Safety:** `PRAGMA quick_check;` runs on open; corrupt or newer-schema DB files are never deleted or overwritten.

---

## 4. Prism Launcher Technical Reference & Attribution

No local Prism Launcher source checkout was present on this host during Milestone 2.1; therefore, no upstream Prism C++ source files were directly vendored yet. Instead, hikoLauncher's Milestone 2.1 design explicitly references Prism Launcher's proven GPL-3.0-only architectural patterns (and MultiMC's Apache-2.0 heritage) while implementing clean native Qt 6 / C++20 services behind `hiko_core`:

- **Referenced Patterns:**
  - Separating stable internal account UUIDs from mutable usernames and distinguishing offline/local accounts from Microsoft OAuth accounts (no Prism OAuth client IDs, branding, or secrets reused).
  - Multi-source Linux JVM discovery (`PATH`, `JAVA_HOME`, `/usr/lib/jvm`, `/opt`, SDKMAN, `~/.jdks`, launcher-managed directory) with canonical-path deduplication and non-blocking executable probing (`-XshowSettings:properties -version`).
  - Preferring official Mojang per-version `javaVersion.majorVersion` package metadata over hardcoded assumptions, paired with explicit compatibility fallback rules for historical/offline versions (not assuming the newest installed JVM works for older Minecraft releases).
  - Using Eclipse Adoptium Temurin official API v3 with SHA-256 verification and isolated per-launcher runtime storage (`shared/java/`).
  - Structured executable + `QStringList` launch configuration (no shell string concatenation) with clear global vs per-profile override separation.

---

## 5. KohikoDE Directory-Opening Architecture (`DirectoryOpener`)

- **Root Cause Identified on Arch Linux / KohikoDE:**
  - Under KohikoDE, `systemd --user` does not have `DISPLAY` or `XAUTHORITY` in its activation environment (`systemctl --user show-environment` contains only `XDG_DATA_DIRS` and `XDG_RUNTIME_DIR`).
  - Qt 6's `QDesktopServices::openUrl()` detects `org.freedesktop.portal.Desktop` on the session D-Bus and invokes `org.freedesktop.portal.OpenURI.OpenDirectory`. The portal spawns `pcmanfm.desktop` inside `systemd --user` without `DISPLAY`, causing PCManFM to immediately abort with `Cannot open display:` while `QDesktopServices::openUrl()` falsely returns `true`.
- **Implemented Centralized Solution (`src/core/DirectoryOpener.h` / `.cpp`):**
  1. Validates the target directory exists (creating managed directories if requested) and resolves its canonical path.
  2. **Tier 1 (Configured Default File Manager):** Reads the user's configured `inode/directory` handler from XDG `mimeapps.list` (with `xdg-mime` fallback), locates the `.desktop` entry (e.g., `pcmanfm.desktop`), safely parses `Exec=` tokens with structured `QStringList` arguments (preserving spaces, Unicode, and special characters without shell concatenation), and launches it via `QProcess::startDetached()` explicitly inheriting `hikoLauncher`'s real `DISPLAY`/`WAYLAND_DISPLAY`/`XAUTHORITY` environment.
  3. **Tier 2 (Direct Linux File Manager Fallback):** Probes `pcmanfm`, `pcmanfm-qt`, `thunar`, `dolphin`, `nautilus`, `nemo`, `caja`, `spacefm`, `krusader`.
  4. **Tier 3 (`xdg-open` Fallback):** Launches `xdg-open` with inherited display environment.
  5. **Tier 4 (Explicit Error):** Surfaces a clear diagnostic error message if no method succeeds.
- Wired into **every** directory-opening action across hikoLauncher (Profile Game, Mods, Worlds, Resource/Shader/Data/Texture Packs, Managed Java, Data Root, Logs, Downloads/Cache, Local Servers, Backups).

---

## 6. Planned Next Milestone (Milestone 2.2)

- Real Vanilla Minecraft installation (downloading Mojang per-version package JSONs, shared immutable assets & libraries into `shared/{versions,assets,libraries}/`, LWJGL native extraction, SHA-1 integrity verification).
- Real launch argument construction from `EffectiveLaunchConfig` + real Vanilla Minecraft process launch (using local offline accounts first), live stdout/stderr capture into Profile Logs, and real `last_played_at` / `install_state` persistence.
