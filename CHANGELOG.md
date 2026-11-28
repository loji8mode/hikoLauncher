# Changelog

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Native C++20 / Qt 6 Widgets desktop application (`hikoLauncher`) and widget-free static core library (`hiko_core`) with CMake + Ninja build system.
- Centralized `ThemeManager` with Dark (default), Light, and System themes using the White / Mint Green (`#72D6A0`) / Sakura Pink (`#E99ABB`) visual identity, accent presets, UI scale, and compact mode.
- Replaceable vector SVG placeholder logo (`assets/icons/hikolauncher-logo.svg`) and programmatic high-DPI `IconFactory` for Vanilla, Fabric, Forge, NeoForge, custom instance emblems, avatars, and navigation icons.
- Complete Main Window with 9-page sidebar navigation, top utility bar (Online/Offline toggle, Active Servers pill, Active Tasks pill, Update preview, Quick Theme toggle), and `QSystemTrayIcon` background mode (`TrayManager`).
- All 9 primary pages:
  - `HomePlayPage` (selected target hero, launch progress/cancel/running/error strip, quick launch targets, local servers & system snapshot, TLauncher-inspired bottom launch dock — zero ads/news).
  - `VersionsPage` (installed + available vanilla/loader/snapshot/historical versions with unified Edit support for ordinary versions).
  - `InstancesPage` (Grid & List views, search/filter/sort/group, context menus for all instance actions).
  - `ContentBrowserPage` (8 content types, multi-source canonical badges, freshness pills, compatibility filtering, details & bulk install).
  - `TemplatesPage` (create, capture from instance, edit, duplicate, delete, apply preview, create instance from template).
  - `LocalServersPage` (multi-server resource protection meter & policy, running/stopped server cards, start/stop/restart/console/manage/copy IP/network/backup).
  - `DownloadsTasksPage` (active/pending/paused/completed/failed tasks with pause/resume/cancel/retry/clear/error details).
  - `BackupsPage` (category filtering, create backup, restoration preview with mandatory overwrite confirmation).
  - `SettingsPage` (all 14 settings categories including real `/usr/lib/jvm` detection, RAM warnings, 10-provider Content Sources table, Local Server Resource Policy, Network/ZeroTier, Storage, and GPL-3.0-only About/Attribution).
- Complete set of secondary dialogs and wizards: `VersionSelectorPopup`, `CreateInstanceDialog`, unified 12-section `InstanceVersionEditorDialog`, `ContentDetailDialog`, `DependencyDialog`, `BulkInstallDialog`, `AccountManagerDialog`, 3-step `CreateServerWizard` (with explicit unchecked EULA), `ServerModAnalysisDialog`, 10-tab `ServerManagerDialog`, `TemplateEditorDialog`, `ApplyTemplatePreviewDialog`, `UpdateDialog`, `CloseBehaviorDialog`, `ResourceRefusalDialog`, `BackupRestoreDialog`, `CreateBackupDialog`, and `DiagnosticsDialog`.
- Isolated `QSettings("hikoLauncher-dev", "hikoLauncher-gui")` persistence and read-only Linux system probing (`/proc/meminfo`, `/proc/cpuinfo`, `/usr/lib/jvm`, GameMode, MangoHud, ZeroTier).
- Unit test suite (`hiko_models_test`) and automated visual verification (`--screenshot-tour`).
