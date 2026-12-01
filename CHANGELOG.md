# Changelog

## [0.2.0] — 2026-12-01 — Milestone 2.0: Real Profile Management & Minecraft Version Metadata

### Added
- **Versioned SQLite Persistence (`src/core/Database.*`):** Added `Qt6::Sql` storage engine (`schema_migrations`, `profiles`, `mc_versions`, `metadata_state`, `app_relations`) with WAL mode, `PRAGMA quick_check`, schema version v1, transactional helpers, and strict preservation of corrupt or newer-schema database files.
- **Isolated XDG Data Layout & Path Safety (`src/core/DataPaths.*`):** Established `${XDG_DATA_HOME:-~/.local/share}/hikoLauncher-dev/` (`database/`, `profiles/<uuid>/game/`, `shared/`, `media/{icons,covers}/`, `cache/`, `logs/`, `servers/`, `backups/`), `--data-dir` CLI override, profile ID validation, containment checks, and symlink-safe directory copy/delete helpers.
- **Real Mojang Version Metadata Service (`src/core/MinecraftVersionService.*`):** Added asynchronous `Qt6::Network` retrieval of official `https://piston-meta.mojang.com/mc/game/version_manifest_v2.json` with strict JSON validation, SQLite + atomic `QSaveFile` JSON caching, offline fallback, and cache preservation on network or parse errors.
- **Real Persistent Profile Repository (`src/core/ProfileRepository.*`):** Replaced mock profile arrays with real persistent unified profiles supporting stable UUIDs, multiple profiles on identical Minecraft versions, isolated per-profile mutable game directories, creation, editing, renaming, safe duplication, safe deletion (record-only vs local files), managed media cleanup, and read-only on-disk content scanning.
- **Validated Custom Profile Media (`src/widgets/ProfileMediaManager.*`):** Added `QImageReader`-based validation, safe downscaling during decode (icons ≤ 256×256, covers ≤ 1280×720), and managed PNG storage under `media/icons/` and `media/covers/`.
- **Automated Persistence & Safety Suite (`tests/test_models.cpp`):** Added 10 comprehensive automated tests covering empty startup, manifest validation/caching/error preservation, multi-profile same-version creation, independent Home/Browse selection, rename, isolated duplication, media import & corrupt image rejection, restart persistence & offline/network-failure fallback, safe deletion & symlink/path-traversal refusal, and corrupt SQLite DB preservation.

### Changed
- **Honest First-Run & Status Representation:** Removed fictional demo profile seeding; newly configured profiles honestly report `Not Installed` and `Install (Planned)`; loader version selectors honestly indicate pending Milestone 2.1 loader metadata instead of fabricating versions; Browse install/update/preset actions no longer fake mutations onto real profiles.
- **Independent Profile Selection:** Separated Home launch target (`selected_launch_profile_id`) from Browse destination (`selected_browse_profile_id`) in SQLite `app_relations`.
- **Settings → Network & Storage:** Added real Offline Mode toggle, real isolated XDG directory paths, live SQLite health/schema status, `Open Data Folder`, and live `Minecraft Metadata Cache` status with manual `Refresh Now`.
- **Home, Profile Editor & Server Wizard:** Added Home clean empty state, profile sorting (`Updated`, `Name`, `Version`), real `QDesktopServices::openUrl` folder opening, explicit two-mode delete confirmation dialog, custom icon/cover import & restore default, and Server Wizard integration with real profiles and real Mojang releases.

## [0.1.1-gui] — 2026-12-01 — Milestone 1.1: Complete GUI & UX Redesign

### Changed
- **Simplified 4-Tab Navigation:** Reduced permanent left sidebar strictly to **Home / Play**, **Browse**, **Local Servers**, and **Settings** — removing redundant top-level pages while preserving all functionality contextually.
- **Persistent Bottom Launch Panel:** Added compact bottom launch bar visible across all pages featuring clickable **Active Account** (navigates directly to **Settings → Accounts**), selected profile summary, live launch progress/cancel/stop states, compact **Downloads** manager button, and main **Play / Install** action.
- **Unified Profile Model & Home / Play Redesign:** Unified ordinary Minecraft versions, custom profiles, and installed modpacks into one profile library (`All`, `Versions`, `Custom`, `Modpacks` filters, search, `+ New`, full context menu) paired with a prominent responsive **Cover Image Preview** and **Edit** button.
- **Browse Redesign:** Added top destination profile selector (with `+ New Profile` creation directly from Browse), integrated **Presets** controls, prominent category tabs, compact filter popup, and a **simultaneous right-hand Installed Content panel**.
- **Local Servers Redesign:** Replaced oversized server cards with a compact server list paired with a live **Minecraft Servers Usage** dual-series graph (`ServerResourceGraphWidget`).
- **Server Mod Import & Editor:** Added `ServerModImportDialog` wired into both `CreateServerWizard` and `ServerManagerDialog`.
- **Two-Pane 15-Category Settings:** Added dedicated **Language** category and full **inline Accounts management** directly inside **Settings → Accounts**.

### Removed
- Superseded top-level page files (`VersionsPage`, `InstancesPage`, `TemplatesPage`, `DownloadsTasksPage`, `BackupsPage`), `VersionSelectorWidget`, and standalone `AccountManagerDialog` (preserved in Git tag `milestone-1-gui`).

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Native C++20 / Qt 6 Widgets desktop application (`hikoLauncher`) and widget-free static core library (`hiko_core`) with CMake + Ninja build system.
- Centralized `ThemeManager` with Dark (default), Light, and System themes using the White / Mint Green (`#72D6A0`) / Sakura Pink (`#E99ABB`) visual identity.
- Initial 9-page GUI foundation, reusable components, dialogs, mock datasets, isolated `QSettings`, read-only Linux system & JVM probes, tray integration, unit tests, and automated visual verification.
