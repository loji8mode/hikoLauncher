# Changelog

## [0.2.1] — 2026-12-01 — Milestone 2.1: Real Account & Java Management + KohikoDE Directory Fix

### Added
- **SQLite Schema Migration v1 → v2 (`src/core/Database.*`):** Added `accounts`, `java_runtimes`, and `mc_version_java_reqs` tables plus safe additive `profiles` columns (`java_override_mode`, `use_global_jvm_args`, `use_global_window`, `fullscreen`, `use_global_perf`), preserving 100% of existing v0.2.0 profiles and selections.
- **Real Local Account Management (`src/core/AccountRepository.*`):** Persistent local offline accounts with stable UUIDs, strict Minecraft username validation (`3–16` ASCII `[A-Za-z0-9_]`), create/edit/rename/delete, default & active account persistence, per-profile account overrides, safe cleanup of deleted account references, clean empty first-run state, and honest `Sign in with Microsoft (Planned)` notice (zero fictional accounts or fake tokens).
- **Real Asynchronous Java Discovery & Compatibility (`src/core/JavaRuntimeService.*`, `src/core/MinecraftVersionService.*`):** Non-blocking Linux JVM discovery (`PATH`, `JAVA_HOME`, `/usr/lib/jvm`, `/opt`, SDKMAN, `~/.jdks`, `shared/java/`), real executable probing (`-XshowSettings:properties -version`) with timeouts, canonical deduplication, manual add & test, official Mojang per-version `javaVersion` caching (`mc_version_java_reqs`) with documented Prism-informed fallback rules, and global/per-profile automatic & manual Java selection that never silently picks an incompatible JVM.
- **Verified Managed Java Installation (`src/core/JavaInstallerService.*`, `src/dialogs/JavaInstallDialog.*`):** Official Eclipse Adoptium Temurin API v3 JRE acquisition into `shared/java/` with architecture detection, explicit user confirmation showing version/size/SHA-256, live download progress & cancellation, SHA-256 verification, tar path-traversal & unsafe-symlink blocking, post-extract binary validation, and safe managed-only removal (system Java is strictly protected).
- **Real Memory Validation & Effective Launch Configuration (`src/core/LaunchConfig.*`):** System-aware memory recommendations, strict `min <= max` validation, OS headroom warnings, explicit heap vs OS memory notes, structured JVM argument tokenization (zero shell concatenation), global vs per-profile overrides for Java/Memory/JVM Args/Window/Fullscreen/GameMode/MangoHud, and live Effective Launch Configuration preview inside Profile Editor.
- **Centralized KohikoDE-Safe Directory Opener (`src/core/DirectoryOpener.*`):** Investigated and fixed PCManFM failing to open under KohikoDE (caused by `systemd --user` missing `DISPLAY` when Qt's `QDesktopServices::openUrl()` delegates to `xdg-desktop-portal`). Resolves configured `inode/directory` `.desktop` handlers and launches via `QProcess::startDetached()` inheriting `hikoLauncher`'s real display environment, with direct Linux file manager and `xdg-open` fallbacks. Applied to every directory-opening button across the app.
- **Expanded Automated Test Suite (`tests/test_models.cpp`):** Expanded from 10 to 17 suites covering v1 → v2 migration, account CRUD/validation/cleanup, Java parsing/discovery/deduplication/probing/compatibility, memory/launch config, Adoptium parsing & malicious tar blocking, and `DirectoryOpener`.

### Changed
- **Isolated Test Settings (`src/core/AppState.cpp`):** `--data-dir` / test runs now isolate `QSettings` into `<customDataRoot>/settings.ini` so tests never alter normal user preferences.
- **Settings → Accounts, Java & Performance, Minecraft, Storage, About (`src/pages/SettingsPage.cpp`) & Profile Editor (`src/dialogs/InstanceVersionEditorDialog.cpp`) & Bottom Dock (`src/mainwindow/MainWindow.cpp`):** Replaced remaining mock account and Java UI with real persistent repositories and live status controls; updated version to `0.2.1`.

## [0.2.0] — 2026-12-01 — Milestone 2.0: Real Profile Management & Minecraft Version Metadata

### Added
- Versioned SQLite persistence (`v1`), isolated XDG data layout, real async Mojang `version_manifest_v2.json` retrieval & caching, persistent unified `ProfileRepository`, validated managed custom profile icons/covers (`ProfileMediaManager`), independent Home vs Browse selection, safe two-mode deletion, and 10 automated test suites.

## [0.1.1-gui] — 2026-12-01 — Milestone 1.1: Complete GUI & UX Redesign

### Changed
- Consolidated GUI into 4 permanent tabs (**Home / Play**, **Browse**, **Local Servers**, **Settings**) plus persistent Bottom Launch Panel, unified profile library with cover preview, simultaneous Browse Installed Content panel, compact Local Servers list + live server usage graph, and two-pane 15-category Settings.

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Initial C++20 / Qt 6 Widgets desktop application foundation, `hiko_core` boundary, Dark/Light/System themes, dialogs, and mock models.
