# hikoLauncher — Feature Status Matrix (`FEATURE_MATRIX.md`)

Honest classification of every specification item at the end of **Milestone 1 (GUI Foundation)**.

Legend:
- **Implemented and working** — Real functional behavior working today on Arch Linux / Qt 6.
- **Interactive mock** — Complete, interactive GUI + in-memory prototype model with clear mock labeling; no real Minecraft/network/process backend yet.
- **Visual placeholder** — Present visually as a placeholder awaiting real assets or backend data.
- **Planned backend functionality** — Scheduled for future milestones (Prism Launcher integration / SQLite / Local Server engine).
- **Deferred functionality** — Intentionally postponed past early backend milestones.

| Area | Feature | Status | Notes |
|---|---|---|---|
| Core App | Native C++20 / Qt 6 Widgets executable + CMake/Ninja build | **Implemented and working** | Zero warnings (`-Wall -Wextra`), `hiko_core` separated from Widgets |
| Core App | Isolated local settings persistence (`QSettings`) | **Implemented and working** | Persists theme, accent, scale, compact mode, last target, account, policy under `hikoLauncher-dev` |
| Core App | Read-only Linux system & JVM probing | **Implemented and working** | Reads `/proc/meminfo`, `/proc/cpuinfo`, `/usr/lib/jvm`, `gamemoderun`, `mangohud`, `zerotier-cli` |
| Visual System | Dark theme (default), Light theme, System theme, Accent balance, Scale, Compact mode | **Implemented and working** | Live switching via Top Bar or Settings → Appearance |
| Visual System | hikoLauncher Logo | **Visual placeholder** | Replaceable vector SVG in `assets/icons/hikolauncher-logo.svg` |
| Navigation | All 9 main pages + Top utility bar + System tray integration | **Implemented and working** | Responsive verified at 1280×720, 1366×768, 1600×900, 1920×1080 |
| Launch (§10) | Account selector, target selector, Play/Install/Cancel/Running/Error flow | **Interactive mock** | Simulates preparation progress, running state, and error state; does not launch real Minecraft |
| Launch (§10) | Real Minecraft launch pipeline (assets, libraries, natives, JVM process) | **Planned backend functionality** | Planned via Prism Launcher backend reuse |
| Versions (§11–12) | Visual Version & Instance Selector popup + Versions management page | **Interactive mock** | Working search, loader/category/installed filters, mock install/uninstall, unified Edit dialog |
| Instances (§13–14) | Grid & List views, Create Instance dialog, CRUD, grouping, sorting, context menus | **Interactive mock** | Creating, renaming, duplicating, changing icons, and deleting work on prototype data |
| Editor (§15) | Unified 12-section Editor for both Instances AND Ordinary Installed Versions | **Interactive mock** | Shared `InstanceVersionEditorDialog` covers Overview, Mods, Worlds, Packs, MP Servers, Java/RAM, Launch, Backups, Logs |
| Worlds (§16) | Optional World Management (Import, Export, Backup, Restore, Rename, Duplicate, Delete, Create Server) | **Interactive mock** | Never requires world selection before Play; never touches real saves |
| Mods (§17) | Installed Mod Management (Search, filter, sort, toggle, multi-select bulk, updates, states, local JAR) | **Interactive mock** | Unknown compatibility distinctly represented; real JAR/Modrinth syncing planned |
| Content Browser (§18–19) | Unified 8-type Content Browser + Project Details dialog + Screenshot gallery | **Interactive mock** | Gallery cards are **Visual placeholder**; live multi-provider APIs are **Planned backend functionality** |
| Providers (§20–21) | Content Sources Settings (10 providers, priority, enable/disable, API key field) & Canonical Multi-Source UI | **Interactive mock** | Unsupported providers honestly marked `Not Implemented` / `Unavailable`; zero live network requests |
| Dependencies (§22–23) | Dependency Preview dialog (required/optional/conflicts) & Bulk Install dialog | **Interactive mock** | Real deterministic dependency solver is **Planned backend functionality** |
| Templates (§24) | Templates page, Create/From Instance/Edit/Duplicate/Delete, Apply Template Preview | **Interactive mock** | Real template file export/import format is **Planned backend functionality** |
| Accounts (§25) | Local offline profiles + Microsoft account preview UI + Per-instance override | **Interactive mock** | No real OAuth tokens or credentials stored; real MSA auth is **Planned backend functionality** |
| Java & Perf (§26–27) | Real `/usr/lib/jvm` scan + Managed runtime UI + RAM sliders + memory warnings + GameMode/MangoHud detection | **Implemented and working** (detection) / **Interactive mock** (auto-install) | Does not download Java runtimes in Milestone 1 |
| Local Servers (§28–33) | Local Servers page, 3-step Wizard (explicit EULA), Server Mod Analysis, 10-tab Server Manager, Resource Protection & Refusal dialog | **Interactive mock** | Live mock console, players, properties, LAN/ZeroTier UI, policy enforcement; real server `QProcess` hosting is **Planned backend functionality** |
| Background & Tray (§34) | Close-window dialog with running-server notice + `QSystemTrayIcon` menu | **Implemented and working** | Tray menu opens launcher/servers, stops mock servers, or exits cleanly |
| Downloads (§35) | Unified Downloads & Tasks queue (Pause/Resume/Cancel/Retry/Clear/Error details) | **Interactive mock** | Real concurrent downloader is **Planned backend functionality** |
| Backups (§36) | Backups page, Create Backup dialog, Restoration Preview with mandatory confirmation checkbox | **Interactive mock** | Real archive creation & rollback snapshots are **Planned backend functionality** |
| Updates (§37) | Startup & manual Update Dialog visual flow (Download/Verify/Install/Failure/Retry/Skip) | **Interactive mock** | Real signed atomic self-updater is **Deferred functionality** (after core backend) |
| Diagnostics (§38) | Reusable `LogViewerWidget` (search, severity, copy, file export, deterministic hints) & Global Diagnostics window | **Implemented and working** (UI/export) / **Interactive mock** (MC/Server logs) | Zero AI diagnostics; strictly deterministic error pattern matching |
| Offline-First (§40) | Online/Offline mode toggle & Freshness badges (`Online`, `Cached`, `Stale Cache`) | **Interactive mock** | Real HTTP ETag/SQLite cache is **Planned backend functionality** |
| SQLite Database (§4, §6) | `Qt6::Sql` linked in `hiko_core` | **Planned backend functionality** | Schema & persistence to be added when wiring real backend |
| CLI (`hiko-cli`) (§6) | CLI flags (`--help`, `--version`, `--preview-startup-update`, `--screenshot-tour`) | **Implemented and working** (basic) / **Deferred functionality** (full CLI subcommands) | Full headless CLI commands planned after `hiko_core` backend |
