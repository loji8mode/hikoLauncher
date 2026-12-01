# hikoLauncher — Feature Status Matrix (`FEATURE_MATRIX.md`)

Honest classification of every feature at the end of **Milestone 1.1 (Complete GUI & UX Redesign, `v0.1.1-gui`)**.

Legend:
- **Implemented and working** — Real functional behavior working today on Arch Linux / Qt 6.
- **Interactive mock** — Complete, interactive GUI + in-memory prototype model with clear mock labeling; no real Minecraft/network/process backend yet.
- **Visual placeholder** — Present visually as a placeholder awaiting real assets or backend data.
- **Planned backend functionality** — Scheduled for future milestones (Prism Launcher integration / SQLite / Local Server engine).
- **Deferred functionality** — Intentionally postponed past early backend milestones.

| Area | Feature | Status | Notes |
|---|---|---|---|
| Core App | Native C++20 / Qt 6 Widgets executable + CMake/Ninja build | **Implemented and working** | Zero errors, zero warnings (`-Wall -Wextra`); `hiko_core` widget-free |
| Core App | Isolated local settings persistence (`QSettings`) | **Implemented and working** | Persists theme, accent, scale, compact mode, selected profile, active account, server policy under `hikoLauncher-dev` |
| Core App | Read-only Linux system & JVM probing | **Implemented and working** | Reads `/proc/meminfo`, `/proc/cpuinfo`, `/usr/lib/jvm`, `gamemoderun`, `mangohud`, `zerotier-cli` |
| Visual System | Dark (default), Light, System themes; Mint Green primary + Sakura Pink accent | **Implemented and working** | Live switching in Settings → Appearance; verified in Dark & Light |
| Visual System | hikoLauncher Logo & Curated Procedural Profile Covers | **Visual placeholder** (logo & default covers) / **Implemented and working** (custom local cover image loading) | Replaceable SVG logo + custom image picker works on real local image files |
| Global Layout | 4-Tab permanent sidebar + persistent Bottom Launch Panel + Account → Settings→Accounts navigation | **Implemented and working** | Verified at `1280×720`, `1366×768`, `1600×900`, `1920×1080` on Arch Linux / KohikoDE |
| Home / Play | Unified Profile Library (All/Versions/Custom/Modpacks filters, search, context menu, cover preview, Edit) | **Interactive mock** | Profile selection, cover switching, renaming, duplicating, deleting, icon/cover edits all work live in memory |
| Launch Flow | Play / Install / Preparing / Launching / Running / Cancel states in Bottom Launch Panel | **Interactive mock** | Simulates full launch progression; real Minecraft launching is **Planned backend functionality** |
| Profile Creation & Editor | Unified Profile Creation (5 modes + Cover picker) & shared 12-section Profile Editor | **Interactive mock** | Edits name, icon, cover, MC version, loader, mods, packs, worlds, Java/RAM, args, backups, logs |
| Browse & Installed Panel | Top target profile selector, `+ New Profile`, 4 main categories + `More`, filters, simultaneous right Installed Content panel with independent categories | **Interactive mock** | Installing content updates target profile live; installing Modpacks creates a new independent Home profile |
| Compatible Updates | Individual & bulk compatible updates + version switcher strictly preserving MC version & loader | **Interactive mock** | Real deterministic dependency & update solver is **Planned backend functionality** |
| Presets | Integrated Browse Preset selector, Create, Create from Profile/Selection, Edit, Rename, Duplicate, Import, Export, Apply Preview, Delete | **Interactive mock** | Real portable preset file export/import is **Planned backend functionality** |
| Content Providers | 10-provider config table (Modrinth, CurseForge, GitHub, GitLab, Hangar, Local, Direct URLs, honest Not Implemented/Unavailable entries) & canonical identity UI | **Interactive mock** | Zero live API requests in Milestone 1.1; real provider plugins are **Planned backend functionality** |
| Local Servers | Creation controls, live **Minecraft Servers Usage** graph (green CPU, pink RAM), compact server list, Start/Stop/Restart/Edit/Context menu | **Interactive mock** | Graph shows simulated Minecraft server-only resource history; real `QProcess` hosting is **Planned backend functionality** |
| Server Creation & Mod Import | 3-step Wizard (explicit unchecked EULA), `ServerModImportDialog` (from profile all/individual, preset, local JARs), `ServerModAnalysisDialog`, comprehensive 10-tab Server Editor | **Interactive mock** | Preserves client profile safety and explicit EULA requirement |
| Settings | Two-pane 15-category Settings including Language & inline Accounts management | **Implemented and working** (UI/persistence) / **Interactive mock** (accounts, auto-install Java, backups, updates) | Clicking bottom account control navigates directly to Settings → Accounts |
| Downloads & Backups | Popup `DownloadsManagerDialog` + `BackupManagerDialog` + contextual controls | **Interactive mock** | Real downloader and backup archiver are **Planned backend functionality** |
| Background & Tray | Close-window dialog with running-server notice + `QSystemTrayIcon` menu | **Implemented and working** | Tray menu opens launcher/servers, stops mock servers, or exits cleanly |
| Updates & Diagnostics | Startup/manual `UpdateDialog`, `DiagnosticsDialog`, `LogViewerWidget` | **Implemented and working** (UI/log export) / **Interactive mock** (updater) | Real signed atomic self-updater is **Deferred functionality** |
