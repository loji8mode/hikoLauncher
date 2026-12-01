# hikoLauncher — Feature Status Matrix (`FEATURE_MATRIX.md`)

Honest classification of every feature at the end of **Milestone 2.1 — Real Account and Java Management (`v0.2.1`)**.

Legend:
- **Implemented and working** — Real persistent/networked/filesystem behavior verified on Arch Linux / Qt 6 / KohikoDE.
- **Interactive mock** — Interactive GUI prototype retained from Milestone 1.1; no real backend execution yet.
- **Visual placeholder** — Placeholder asset awaiting final art or provider media.
- **Planned backend functionality** — Scheduled for Milestone 2.2+ (Vanilla Minecraft install & launch, mod loaders, providers, local server engine).
- **Deferred functionality** — Intentionally postponed past early backend milestones.

| Area | Feature | Status | Notes |
|---|---|---|---|
| Core App | Native C++20 / Qt 6 Widgets executable + widget-free `hiko_core` (`Core`, `Sql`, `Network`) | **Implemented and working** | Zero errors, zero warnings (`-Wall -Wextra`); `--data-dir` isolates both SQLite and `settings.ini` |
| Persistent Storage | Versioned SQLite database (`hiko.sqlite`, schema v2, safe v1 → v2 migration, WAL, `PRAGMA quick_check`, corrupt-DB preservation) | **Implemented and working** | Authoritative for accounts, Java runtimes, per-version Java requirements, profiles, Mojang versions, and relations |
| Directory Opening (KohikoDE) | Centralized `DirectoryOpener` (respects XDG default FM, fixes KohikoDE portal `DISPLAY` loss, PCManFM + Linux FM + `xdg-open` fallbacks) | **Implemented and working** | Live-verified opening PCManFM on KohikoDE X11 including spaces & Unicode paths; wired to all folder buttons |
| Local Accounts | Real persistent local offline accounts (UUIDs, MC username validation, create/edit/rename/delete, default & active selection, per-profile overrides, safe reference cleanup) | **Implemented and working** | Starts honestly empty on first run; zero fake accounts; bottom dock displays real active account |
| Microsoft Authentication | Microsoft OAuth device-code sign-in | **Planned backend functionality** | Button visible and honestly labeled `(Planned)`; never fabricates credentials or tokens |
| Java Discovery & Validation | Non-blocking Linux Java discovery (`PATH`, `JAVA_HOME`, `/usr/lib/jvm`, `/opt`, SDKMAN, `~/.jdks`, `shared/java/`), real executable probing, canonical deduplication, manual add & test | **Implemented and working** | Live-verified detecting Arch Linux OpenJDK 21, 25, and 27 with zero duplicates; handles missing/broken/non-executable paths |
| Java Compatibility & Selection | Official Mojang per-version `javaVersion` caching (`mc_version_java_reqs`) + documented fallback rules + automatic & manual global/per-profile selection | **Implemented and working** | Never silently picks incompatible JVM; live-verified picking Java 25 for MC `26.3`, Java 21 for `1.21.4`, Java 8 for `1.12.2` |
| Managed Java Installation | Verified Eclipse Adoptium Temurin API v3 JRE download into `shared/java/` with explicit confirmation, SHA-256 verification, path-traversal/symlink-safe extraction, binary probing, and safe managed removal | **Implemented and working** | Live-verified end-to-end with Temurin Java 8 (`8.0.514+1`, 39.9 MB, SHA-256 verified); system Java is protected from removal |
| Global & Per-Profile Launch Config | Persistent memory recommendation & validation (`min <= max`, OS headroom warnings), structured JVM arg tokenization (no shell concatenation), window/fullscreen, GameMode/MangoHud detection & effective config summary | **Implemented and working** | Prepared directly for Milestone 2.2 Vanilla Minecraft launching |
| Minecraft Version Metadata | Real async Mojang `version_manifest_v2.json` fetch, validation, SQLite + JSON caching, offline fallback | **Implemented and working** | Live-verified 927 official Java Edition versions |
| Unified Profiles & Media | Real persistent CRUD, isolated `profiles/<uuid>/game/`, duplication, two-mode safe deletion, validated custom icons/covers, independent Home vs Browse selection | **Implemented and working** | Preserved 100% across v1 → v2 migration |
| Minecraft Installation & Launching | Shared asset/library download, LWJGL natives, real Vanilla Minecraft process launch | **Planned backend functionality** | Scheduled for **Milestone 2.2**; profiles honestly show `Not Installed` and `Install (Planned)` |
| Mod Loader Installation | Fabric / Forge / NeoForge loader version metadata & installation | **Planned backend functionality** | Scheduled for **Milestone 2.3** |
| Visual System | Dark (default), Light, System themes; White / Mint Green / Sakura Pink palette | **Implemented and working** | Live switching in Settings → Appearance; verified in Dark & Light |
| Visual Assets | Default SVG logo & procedural fallback covers | **Visual placeholder** | Replaceable SVG logo; custom local images fully supported |
| Browse Catalog & Presets | Multi-source content catalog UI, Presets UI, Installed Content panel | **Interactive mock** (catalog & presets) / **Implemented and working** (real target selector & local disk scan) | Real provider plugins scheduled for future milestone |
| Local Servers | Server list, live usage graph, 3-step Wizard (real profile & Mojang version list), Server Editor, Mod Analysis/Import dialogs | **Interactive mock** | Real `QProcess` hosting scheduled for future milestone |
| Downloads & Backups | Popup `DownloadsManagerDialog` + `BackupManagerDialog` | **Interactive mock** | Real download queue & backup archiver scheduled for future milestone |
| Background & Tray | Close-window dialog + `QSystemTrayIcon` menu | **Implemented and working** | Functional Qt tray integration |
| Updates & Diagnostics | `DiagnosticsDialog`, `LogViewerWidget` (real live DB/Account/Java/Metadata logs) / `UpdateDialog` | **Implemented and working** (logs/export) / **Deferred functionality** (self-updater) | Real events log directly into Launcher Logs |
