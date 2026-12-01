# hikoLauncher — Feature Status Matrix (`FEATURE_MATRIX.md`)

Honest classification of every feature at the end of **Milestone 2.0 — Real Profile Management & Minecraft Version Metadata (`v0.2.0`)**.

Legend:
- **Implemented and working** — Real persistent/networked/filesystem behavior verified on Arch Linux / Qt 6.
- **Interactive mock** — Interactive GUI prototype retained from Milestone 1.1; no real backend execution yet.
- **Visual placeholder** — Placeholder asset awaiting final art or provider media.
- **Planned backend functionality** — Scheduled for Milestone 2.1+ (Prism Launcher backend integration, real downloads, launching, providers, server engine).
- **Deferred functionality** — Intentionally postponed past early backend milestones.

| Area | Feature | Status | Notes |
|---|---|---|---|
| Core App | Native C++20 / Qt 6 Widgets executable + widget-free `hiko_core` (`Core`, `Sql`, `Network`) | **Implemented and working** | Zero errors, zero warnings (`-Wall -Wextra`); `--data-dir` override supported |
| Persistent Storage | Versioned SQLite database (`hiko.sqlite`, schema v1, WAL, `PRAGMA quick_check`, corrupt-DB preservation) | **Implemented and working** | Authoritative for profiles, cached Mojang versions, metadata state, and selection relations |
| Data Isolation | Linux XDG isolated data layout (`~/.local/share/hikoLauncher-dev/`) + path/symlink safety | **Implemented and working** | Never touches `~/.minecraft`, `~/.tlauncher`, or Prism Launcher data |
| App Preferences | Isolated `QSettings("hikoLauncher-dev", "hikoLauncher-gui")` | **Implemented and working** | Theme, accent, UI scale, compact mode, offline mode, download concurrency, retention, server policy |
| Minecraft Version Metadata | Real async Mojang `version_manifest_v2.json` fetch, validation, SQLite + JSON caching, offline fallback | **Implemented and working** | Live-verified 927 official Java Edition versions; preserves valid cache on network or malformed payload errors |
| Unified Profiles | Real persistent Create, Read, Edit, Rename, Duplicate (isolated file copy), Safe Delete (record-only vs local files), Open Folder, Search/Filter/Sort | **Implemented and working** | Stable UUIDs; supports multiple profiles on identical MC version; starts honestly empty on first run; read-only on-disk `mods/`/`saves/`/`resourcepacks/`/`shaderpacks/` scan |
| Custom Profile Media | Validated custom Icon & Cover image import, safe downscaling, managed PNG copy (`media/icons/`, `media/covers/`), reset to default | **Implemented and working** | Rejects corrupt/oversized files cleanly; survives deletion of original source file |
| Shared Selection | Independent Home launch target vs Browse destination persisted in SQLite (`app_relations`) | **Implemented and working** | Creating/selecting profiles in Browse does not overwrite Home's selected launch target |
| Loader Version Metadata | Fabric / Forge / NeoForge loader version retrieval & installation | **Planned backend functionality** | Loader choice persists per profile; loader version field honestly marked pending Milestone 2.1 (no fabricated versions) |
| Minecraft Installation & Launching | Shared asset/library download, Java runtime install, real Minecraft process launch | **Planned backend functionality** | Profiles honestly display `Not Installed` and `Install (Planned)`; zero fake install/launch completion |
| Visual System | Dark (default), Light, System themes; White / Mint Green / Sakura Pink palette | **Implemented and working** | Live switching in Settings → Appearance; verified in Dark & Light |
| Visual Assets | Default SVG logo & procedural fallback covers | **Visual placeholder** | Replaceable SVG logo; custom local images fully supported |
| Read-Only System Probes | Linux `/proc/meminfo`, `/proc/cpuinfo`, `/usr/lib/jvm`, `gamemoderun`, `mangohud`, `zerotier-cli` | **Implemented and working** | Read-only host inspection |
| Browse Catalog & Presets | Multi-source content catalog UI, Presets UI, Installed Content panel | **Interactive mock** (catalog & presets) / **Implemented and working** (real target profile selector & on-disk content scan) | Install/Update/Preset-Apply buttons show honest Milestone 2.0 planned notice without faking mutations on real profiles |
| Local Servers | Server list, live usage graph, 3-step Wizard (real profile & Mojang version list), Server Editor, Mod Analysis/Import dialogs | **Interactive mock** | Real `QProcess` hosting, real server metrics, and real mod JAR inspection are **Planned backend functionality** |
| Accounts | Inline Accounts UI in Settings → Accounts | **Interactive mock** | Real local/Microsoft OAuth device-code auth is **Planned backend functionality** |
| Downloads & Backups | Popup `DownloadsManagerDialog` + `BackupManagerDialog` | **Interactive mock** | Real download engine and backup archiver are **Planned backend functionality** |
| Background & Tray | Close-window dialog + `QSystemTrayIcon` menu | **Implemented and working** | Functional Qt tray integration |
| Updates & Diagnostics | `DiagnosticsDialog`, `LogViewerWidget` (real live metadata/profile logs) / `UpdateDialog` | **Implemented and working** (logs/export) / **Deferred functionality** (real signed atomic self-updater) | Real profile/DB/metadata operations log directly into Launcher Logs |
