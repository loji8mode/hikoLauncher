# hikoLauncher — Architecture Document

## 1. Current Milestone 2.0 Architecture (Real Persistent Profiles + Mojang Metadata)

Milestone 2.0 replaces mock profile management and hardcoded Minecraft version lists with real persistent SQLite storage, isolated Linux XDG profile directories, validated managed media copying, and real asynchronous Mojang Minecraft Java Edition version metadata retrieval — while preserving the approved 4-tab native Qt 6 Widgets GUI and keeping `hiko_core` strictly decoupled from `Qt6::Widgets`.

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                    # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg      # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                         # Entry point, --data-dir, --preview-startup-update, --screenshot-tour
│   ├── core/                            # hiko_core (Qt6::Core + Qt6::Sql + Qt6::Network; ZERO Qt6::Widgets)
│   │   ├── Models.h                     # Domain structs & enums (GameProfile/LaunchTarget, ProfileInstallState, MinecraftVersionEntry, MetadataFetchState, etc.)
│   │   ├── BackendBoundary.h            # Service contracts for future Prism / hiko-core integration
│   │   ├── DataPaths.h / .cpp           # XDG isolated directory layout, path containment, symlink-safe copy/delete
│   │   ├── Database.h / .cpp            # Versioned SQLite engine (schema v1), WAL, quick_check, safe preservation on error
│   │   ├── MinecraftVersionService.*    # Real async Mojang version_manifest_v2.json client, validation, SQLite + file cache, offline fallback
│   │   ├── ProfileRepository.h / .cpp   # Persistent unified profile CRUD, isolated game dirs, duplication, safe deletion, read-only disk scan
│   │   ├── MockData.h / .cpp            # Remaining prototype mock datasets (catalog, presets, servers, accounts) + read-only Linux system/JVM probes
│   │   └── AppState.h / .cpp            # Reactive central state coordinating real ProfileRepository + MinecraftVersionService + isolated QSettings
│   ├── theme/
│   │   └── ThemeManager.h / .cpp        # Centralized Dark (default), Light, and System themes + QSS
│   ├── widgets/                         # Reusable UI components
│   │   ├── ProfileMediaManager.*        # QImageReader validation, memory-safe downscaling, managed PNG copy into media/{icons,covers}/
│   │   ├── IconFactory.*                # High-DPI SVG & vector icons + custom/procedural profile icon & cover renderer
│   │   ├── Badge.*                      # Theme-aware status/tag pill widget
│   │   ├── EmptyErrorLoading.h          # Reusable Empty / Error / Loading state widget
│   │   ├── LogViewerWidget.*            # Reusable log viewer with search, severity filter, export, deterministic hints
│   │   ├── SettingsSection.*            # Reusable settings card + row layout
│   │   ├── ServerResourceGraphWidget.*  # Dual-series Minecraft-server-only CPU (green) + RAM (pink) graph
│   │   └── TrayManager.*                # QSystemTrayIcon background mode integration
│   ├── dialogs/                         # Contextual editors, wizards, and secondary managers
│   │   ├── CreateInstanceDialog.*       # Real Mojang version selector, loader selector, custom icon/cover import, Duplicate/Java overrides
│   │   ├── InstanceVersionEditorDialog.*# Shared persistent Profile Editor (General, real versions, custom media, Open Folder, Select on Home)
│   │   ├── ContentDetailDialog.*        # Browse details dialog (honest Milestone 2.0 planned notice)
│   │   ├── DependencyDialog.*           # Dependency preview dialog
│   │   ├── TemplateEditorDialog.*       # Preset editor + Apply Preset preview dialog
│   │   ├── CreateServerWizard.*         # 3-step server wizard populated from real profiles & real Mojang versions
│   │   ├── ServerModAnalysisDialog.*    # Server mod analysis dialog
│   │   ├── ServerManagerDialog.*        # Comprehensive Server Editor
│   │   ├── SecondaryManagerDialogs.*    # DownloadsManagerDialog, BackupManagerDialog, ServerModImportDialog, SelectContentVersionDialog
│   │   └── SystemDialogs.*              # UpdateDialog, CloseBehaviorDialog, ResourceRefusalDialog, DiagnosticsDialog
│   ├── pages/                           # ONLY 4 permanent top-level pages
│   │   ├── HomePlayPage.*               # Real profile library (left, search/filter/sort) + cover preview / empty state / safe delete (right)
│   │   ├── ContentBrowserPage.*         # Independent Browse target profile selector + catalog + right Installed Content panel
│   │   ├── LocalServersPage.*           # Creation controls + ServerResourceGraphWidget + compact server list
│   │   └── SettingsPage.*               # Two-pane 15-category Settings (real Storage & Offline Mode controls + inline Accounts)
│   └── mainwindow/
│       └── MainWindow.*                 # 4-tab permanent sidebar + content stack + persistent bottom launch panel
└── tests/
    └── test_models.cpp                  # 10-suite automated persistence, metadata, media, isolation, offline & safety test suite
```

### Target Library Separation
- **`hiko_core` (static library):** Links only `Qt6::Core`, `Qt6::Sql`, and `Qt6::Network` — **zero `Qt6::Widgets` and zero `Qt6::Gui` dependency**. Keeps all persistence, SQLite migrations, path safety, and Mojang metadata logic headless-ready for future `hiko-cli`.
- **`hikoLauncher` (GUI executable):** Links `hiko_core`, `Qt6::Widgets`, `Qt6::Gui`, and `Qt6::Svg`.

---

## 2. Authoritative Storage Split

To prevent conflicting sources of truth between SQLite, filesystem directories, and `QSettings`:

| Data Category | Authoritative Store | Location | Notes |
|---|---|---|---|
| **Unified Minecraft Profiles** (`id`, `name`, `mc_version`, `loader_type`, `origin`, custom media refs, overrides, timestamps, `install_state`) | **SQLite (`profiles` table)** | `<dataRoot>/database/hiko.sqlite` | Transactional CRUD via `ProfileRepository`; stable UUID primary key |
| **Cached Official Mojang Version Manifest** (`id`, `type`, `url`, `release_time`, `updated_time`, `sha1`, `compliance_level`, `sort_order`) | **SQLite (`mc_versions` & `metadata_state` tables)** | `<dataRoot>/database/hiko.sqlite` | Raw JSON fallback copy written atomically via `QSaveFile` to `<dataRoot>/cache/mojang_version_manifest_v2.json` |
| **Persistent Profile Selection Relations** (`selected_launch_profile_id`, `selected_browse_profile_id`) | **SQLite (`app_relations` table)** | `<dataRoot>/database/hiko.sqlite` | Independent Home launch target vs Browse destination |
| **Per-Profile Mutable Game Files** (`mods/`, `saves/`, `config/`, `resourcepacks/`, `shaderpacks/`) | **Filesystem** | `<dataRoot>/profiles/<profile-uuid>/game/` | Isolated per profile; read-only scanned by `ProfileRepository` |
| **Managed Custom Profile Icons & Covers** | **Filesystem + relative path in SQLite** | `<dataRoot>/media/icons/`, `<dataRoot>/media/covers/` | Validated and downscaled PNG copies via `ProfileMediaManager`; independent of original user image path |
| **Ordinary Application Preferences** (theme, accent, UI scale, compact mode, offline toggle, concurrency, retention, server resource policy) | **`QSettings`** | `~/.config/hikoLauncher-dev/hikoLauncher-gui.conf` | Isolated dev namespace `QSettings("hikoLauncher-dev", "hikoLauncher-gui")` |

---

## 3. Isolated Linux XDG Data Directory Layout

Default development data root:
`${XDG_DATA_HOME:-$HOME/.local/share}/hikoLauncher-dev` (overridable via `--data-dir <path>` for testing).

```text
~/.local/share/hikoLauncher-dev/
├── database/
│   └── hiko.sqlite                  # SQLite database (WAL mode, schema v1)
├── profiles/
│   └── <profile-uuid>/
│       └── game/
│           ├── mods/
│           ├── saves/
│           ├── config/
│           ├── resourcepacks/
│           └── shaderpacks/
├── shared/                          # Reserved for Milestone 2.1+ immutable shared game data
│   ├── versions/
│   ├── assets/
│   ├── libraries/
│   └── java/
├── media/
│   ├── icons/                       # Managed downscaled PNG profile icons (<= 256x256)
│   └── covers/                      # Managed downscaled PNG profile covers (<= 1280x720)
├── cache/
│   └── mojang_version_manifest_v2.json
├── logs/
├── servers/                         # Reserved for future local dedicated servers
└── backups/                         # Reserved for future backup archives
```

Existing `~/.minecraft`, `~/.tlauncher`, and Prism Launcher directories are **never read, modified, or deleted**.

---

## 4. SQLite Schema (`v1`) & Safety Guarantees

- **Initialization & Integrity:** `Database::open()` creates parent directories safely, opens with `QSQLITE`, runs `PRAGMA quick_check;`, enables `PRAGMA foreign_keys = ON;`, `PRAGMA journal_mode = WAL;`, and `PRAGMA busy_timeout = 3000;`.
- **Corruption & Future-Schema Safety:** If `PRAGMA quick_check` fails, or if the database has a schema version newer than `kCurrentSchemaVersion (1)`, `Database::open()` refuses to modify or delete the file, preserves it intact on disk, and surfaces a clear error banner in the GUI.
- **Tables (Schema v1):**
  - `schema_migrations(version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)`
  - `profiles(id TEXT PRIMARY KEY, name TEXT NOT NULL, mc_version TEXT NOT NULL, loader_type INTEGER NOT NULL, loader_version TEXT NOT NULL, origin INTEGER NOT NULL, version_category INTEGER NOT NULL, icon_key TEXT NOT NULL, custom_icon_path TEXT NOT NULL, cover_key TEXT NOT NULL, custom_cover_path TEXT NOT NULL, source_metadata TEXT NOT NULL, description TEXT NOT NULL, game_dir TEXT NOT NULL, install_state INTEGER NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL, last_played_at TEXT, use_global_java INTEGER NOT NULL, java_path TEXT NOT NULL, use_global_memory INTEGER NOT NULL, min_ram_mb INTEGER NOT NULL, max_ram_mb INTEGER NOT NULL, custom_jvm_args TEXT NOT NULL, account_override_id TEXT NOT NULL, enable_gamemode INTEGER NOT NULL, enable_mangohud INTEGER NOT NULL, window_width TEXT NOT NULL, window_height TEXT NOT NULL, start_maximized INTEGER NOT NULL)` + `idx_profiles_updated`
  - `mc_versions(id TEXT PRIMARY KEY, type TEXT NOT NULL, url TEXT NOT NULL, release_time TEXT NOT NULL, updated_time TEXT NOT NULL, sha1 TEXT NOT NULL, compliance_level INTEGER NOT NULL, sort_order INTEGER NOT NULL)` + `idx_mc_versions_order`
  - `metadata_state(key TEXT PRIMARY KEY, value TEXT NOT NULL)`
  - `app_relations(key TEXT PRIMARY KEY, value TEXT NOT NULL)`

---

## 5. Mojang Metadata Retrieval & Caching Strategy

- **Endpoint:** Official Mojang Java Edition manifest `https://piston-meta.mojang.com/mc/game/version_manifest_v2.json`.
- **Asynchronous Execution:** `MinecraftVersionService` uses `QNetworkAccessManager` with a 12-second transfer timeout, `FollowLessSafeRedirectPolicy`, and strict non-blocking UI behavior.
- **Validation & Atomic Cache Replacement:** Every downloaded payload is validated by `parseAndValidateManifest()` (must be valid JSON object with non-empty `versions` array containing valid `id`, `type`, `url`, `releaseTime`). Invalid/truncated responses are rejected and the previously valid SQLite/file cache is preserved untouched.
- **Offline & Error Fallback:** Startup immediately loads cached versions from SQLite (or falls back to `cache/mojang_version_manifest_v2.json` if DB is unavailable). When offline mode is enabled or a network error occurs, cached versions remain usable with explicit status (`Offline • N cached versions` or `Fetch failed (using N cached versions)`).

---

## 6. Prism Launcher Integration Strategy (Planned for Milestone 2.1+)

No local Prism Launcher source checkout is present in this environment yet; Milestone 2.1 will cleanly integrate selected GPL-3.0-only Prism Launcher backend concepts/modules behind `hiko_core` while preserving hikoLauncher's independent UI, SQLite schema, and branding:

1. **Milestone 2.1 — Version Component Resolution, Shared Assets/Libraries & Vanilla/Loader Installation:**
   - Fetch per-version package JSONs (`url` + `sha1` already persisted in `mc_versions`), resolve asset indexes, libraries, native LWJGL extraction, and shared storage under `<dataRoot>/shared/{versions,assets,libraries,java}/`.
   - Add real Fabric Meta / Forge / NeoForge loader version metadata services (replacing Milestone 2.0's honest `Pending real loader metadata` placeholder).
   - Transition profile `install_state` honestly (`NotInstalled` → `Installing` → `Installed` / `NeedsRepair` / `Error`).
   - Implement real Minecraft process launching (Java runtime selection, JVM args, classpath, live stdout/stderr capture into Profile Logs, updating `last_played_at`) starting with Local offline accounts and adding Microsoft OAuth device-code auth without reusing Prism's client IDs or branding.
2. **Milestone 2.2 — Multi-Source Content Providers & Deterministic Dependency/Update Engine:**
   - Implement real `ResourceProvider` plugins (Modrinth, GitHub, GitLab, Hangar, optional user-key CurseForge) targeting the independent `browseTargetProfileId`, plus real preset export/import.
3. **Milestone 2.3 — Real Local Dedicated Server Hosting:**
   - Implement `QProcess` server supervisor, real per-server CPU/RAM sampling feeding `ServerResourceGraphWidget`, JAR-based Server Mod Analyzer, safe world copy, and resource limit enforcement.
