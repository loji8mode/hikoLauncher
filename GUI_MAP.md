# hikoLauncher — GUI Map (`GUI_MAP.md`)

Exact location of every planned feature in the hikoLauncher graphical interface.

| Spec Section | Planned Feature | Exact Location in GUI |
|---|---|---|
| §7 | Visual Identity (White / Green / Pink, Dark/Light/System) | Top Bar (`Light Theme` / `Dark Theme` toggle) + **Settings → Appearance** (`ThemeManager`) |
| §8–9 | Main Navigation (9 Major Areas) | Left Navigation Rail: **Home / Play**, **Minecraft Versions**, **Instances**, **Content Browser**, **Templates**, **Local Servers**, **Downloads & Tasks**, **Backups**, **Settings** |
| §10 | Main Launch Interface (Account, Target, Play/Install, Progress, Cancel, Running, Logs, Launch Error) | **Home / Play** — Selected Target Hero Card + Launch Status Strip + Bottom Launch Control Dock |
| §11 | Visual Minecraft Version & Instance Selector (TLauncher-inspired) | **Home / Play → Bottom Launch Dock Selector Button** or **Switch Version / Instance** (`VersionSelectorPopup`) |
| §12 | Minecraft Version Management (Install, Select, Launch, Edit Ordinary Version, Repair, Delete, Folder, Info, Logs, Java/Mem/Args) | **Minecraft Versions** page — Toolbar, `More Actions ▾`, and Row Context Menu (`VersionsPage` → `InstanceVersionEditorDialog`) |
| §13 | Instance Management (Grid/List, Search/Filter/Sort/Group, Create, Import, Context Menu actions) | **Instances** page — Toolbar, Grid/List toggle, Instance Cards + `More ▾` / Right-Click Context Menu |
| §14 | Create Instance Dialog (Name, Icon, Version + filters, Loader + version, Template, Import, Java, Memory) | **Instances → `+ Create Instance`**, **Home / Play → `+ New Instance`**, or **Templates → `New Instance From Template`** (`CreateInstanceDialog`) |
| §15 | Unified Instance & Ordinary Version Editor (12 Sections) | **Edit** button on **Home / Play**, **Instances**, or **Minecraft Versions** (`InstanceVersionEditorDialog`: Overview, Mods, Worlds, Resource Packs, Shader Packs, Data Packs, Texture Packs, Multiplayer Servers, Java & Memory, Launch Settings, Backups, Logs) |
| §16 | Optional World Management (Import, Export, Backup, Restore, Duplicate, Rename, Delete, Folder, Create Local Server Safe Copy) | **Instance / Version Editor → Worlds** tab (also directly reachable from **Home / Play → Worlds** button) |
| §17 | Installed Mod Management (Search, Filter, Sort, Local JAR, Toggle, Update, Update All, Remove, Deps, Compat states, Multi-select bulk) | **Instance / Version Editor → Mods** tab (also directly reachable from **Home / Play → Mods** button) |
| §18 | Unified Content Browser (8 Content Types, Sources, MC/Loader/Compat filters, Sort, Refresh, Pagination, Freshness) | **Content Browser** page (`ContentBrowserPage`) |
| §19 | Content Project Details (Description, Gallery, Releases, Dependencies, Multi-Source Selector, Actions) | **Content Browser → `Details`** (`ContentDetailDialog`) |
| §20 | Resource Providers Configuration (10 Providers, Enable/Disable, Priority, API Key, Test Connection, Reset) | **Settings → Content Sources** (`SettingsPage`) |
| §21 | Canonical Project Identity (Multi-source badge, Source selector, Possible Duplicate Confirmation Banner) | **Content Browser** cards (`Modrinth (+2)`, `Possible Duplicate`) + **Content Details** (`ContentDetailDialog`) |
| §22 | Dependency Resolution & Compatibility Preview Dialog | **Content Browser → `Install`** or **Content Details → `Install`** (`DependencyDialog`) |
| §23 | Bulk Content Installation Dialog | **Content Browser → `Bulk Install...`** or **Content Details → `Install to Multiple Targets...`** (`BulkInstallDialog`) |
| §24 | Templates (Create, From Instance, Edit, Rename, Duplicate, Import, Export, Delete, Apply Preview, Create Instance) | **Templates** page (`TemplatesPage` + `TemplateEditorDialog` + `ApplyTemplatePreviewDialog`) |
| §25 | Account Management (Local offline + Microsoft mock, Add, Rename, Remove, Default, Switch, Refresh, Per-Instance Override) | Bottom-left Sidebar Account Card, **Home / Play → `Manage`**, **Settings → Accounts** (`AccountManagerDialog`) + **Editor → Launch Settings** (Per-instance override) |
| §26 | Java Management (Detected system JVMs + Managed runtimes, Scan, Add Manual, Auto-Install, Test, Default, Remove, Open Dir) | **Settings → Java & Performance** + **Editor → Java & Memory** |
| §27 | Memory & Performance Settings (Min/Max RAM, Auto RAM, JVM args, System memory warning, GameMode, MangoHud) | **Settings → Java & Performance** + **Editor → Java & Memory** |
| §28 | Local Server Manager (Running/Stopped cards, CPU/RAM/Players/Port/Mode, Start/Stop/Restart/Console/Manage/Copy IP/More) | **Local Servers** page (`LocalServersPage`) + Quick Snapshot on **Home / Play** |
| §29 | Server Creation Wizard (5 Sources, Config, Explicit Unchecked EULA Acceptance, Preparation Summary) | **Local Servers → `+ Create Local Server` / `From Instance` / `From World` / `Import Server`** or **Instance/World → Create Local Server** (`CreateServerWizard`) |
| §30 | Automatic Server Mod Analysis (Include/Exclude/Unknown/Deps/Conflict, Reasons, Manual Overrides, Re-Analyze) | **Local Servers → `Server Mod Analysis`**, **Server Creation Wizard Step 1**, or **Server Manager → Overview / Mods** (`ServerModAnalysisDialog`) |
| §31 | Dedicated Server Management Interface (10 Tabs: Overview, Console, Players, Mods/Plugins, World, Properties, Java/RAM, Network, Backups, Logs) | **Local Servers → `Manage` / `Console`** or **Tray → Running Servers** (`ServerManagerDialog`) |
| §32 | Server Networking (Localhost, LAN, Optional ZeroTier, Join/Leave, Copy Address, Diagnostics) | **Server Manager → Network** tab + **Settings → Network** |
| §33 | Multiple Servers & Resource Protection (Policy, Resource Meter, Refusal Dialog) | **Local Servers** top Resource Protection Strip + **Settings → Local Servers** + `ResourceRefusalDialog` |
| §34 | Background Mode & System Tray (Close Dialog with Server Notice, Tray Menu) | Window Close (`CloseBehaviorDialog`), Desktop System Tray (`TrayManager`), **Settings → General** |
| §35 | Downloads & Task Management (Active, Pending, Paused, Completed, Failed, Speed/ETA/Size, Controls, Error Details) | **Downloads & Tasks** page (`DownloadsTasksPage`) + Top Bar `Tasks` pill |
| §36 | Backup & Recovery (Create, Restore Preview + Confirmation, Delete, Export, Details, Open Folder, Retention Policy) | **Backups** page (`BackupsPage`), **Editor → Backups**, **Server Manager → Backups**, **Settings → Backups** |
| §37 | Update System (Startup & Manual Update Flow, Release Notes, Progress, Failure/Retry/Postpone) | Top Bar **`Update`** button, **Settings → Updates → `Preview Update Dialog`**, or CLI `--preview-startup-update` (`UpdateDialog`) |
| §38 | Logs & Deterministic Diagnostics (Launcher, Minecraft, Server, Download Failures, Diagnostic Report) | Sidebar **`Logs & Diagnostics`**, **Home / Play → `Logs`**, **Editor → Logs**, **Server Manager → Logs**, **Settings → Advanced** (`DiagnosticsDialog` & `LogViewerWidget`) |
| §39 | Global Settings (All 14 Categories) | **Settings** page (`SettingsPage`: General, Appearance, Minecraft, Java & Performance, Accounts, Content Sources, Downloads, Local Servers, Network, Backups, Updates, Storage, Advanced, About) |
| §40 | Offline-First Indicator & Freshness States | Top Bar **`● Online (Mock)` / `○ Offline Mode`** toggle + Freshness badges (`Online`, `Cached`, `Stale Cache`) on **Content Browser** |
