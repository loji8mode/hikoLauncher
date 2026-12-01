# hikoLauncher — GUI Map (`GUI_MAP.md`)

Exact location of every planned feature in the redesigned **Milestone 1.1 (4-Tab)** graphical interface.

| Area | Planned Feature | Exact Location in GUI |
|---|---|---|
| Global Layout | 4 Permanent Navigation Tabs | Left Sidebar: **Home / Play**, **Browse**, **Local Servers**, **Settings** |
| Global Layout | Persistent Bottom Launch Panel | Bottom bar across all 4 pages: **Active Account** (clicks directly to **Settings → Accounts**), **Selected Profile + Status/Progress/Cancel**, **Downloads** pill, and **Play / Install / Running** button |
| Visual Identity | White / Mint Green / Sakura Pink, Dark (default), Light, System | **Settings → Appearance** (`ThemeManager`) |
| Unified Profiles | Versions, Custom Profiles, and Modpacks in one library | **Home / Play** left pane — Search, filters (**All / Versions / Custom / Modpacks**), `+ New`, right-click context menu |
| Profile Preview | Large cover image, metadata, Edit button | **Home / Play** right pane — responsive cover preview (`IconFactory::profileCoverPixmap`), profile specs, **Edit** button, `⋯` menu |
| Profile Creation | Standard version, Custom, Duplicate, Import, From Preset + Cover | **Home / Play → `+ New`** or **Browse → `+ New Profile`** (`CreateInstanceDialog`) |
| Profile Editor | Unified editor (General/Name/Icon/Cover/MC/Loader, Mods, Resource/Shader/Data/Texture Packs, Worlds, MP Servers, Java & Memory, Launch Args, Backups, Logs) | **Home / Play → `Edit`** or context menu → `Edit...` (`InstanceVersionEditorDialog`) |
| Optional Worlds | Import, Export, Backup, Restore, Duplicate, Rename, Delete, Create Local Server (never required before Play) | **Profile Editor → Worlds** tab |
| Browse Top Bar | Destination profile selector + `+ New Profile` + Preset selector/Apply/Manage | **Browse** top control panel (`ContentBrowserPage`) |
| Browse Categories | Mods, Shaders, Resource Packs, Modpacks + `More ▾` (Data Packs, Worlds & Maps, Texture Packs, Server Plugins) | **Browse** top category tabs |
| Browse Search & Filters | Search, Source, Sort, `Compatible` toggle, `Filters ▾` popup (MC version, Loader, Category) | **Browse** filter bar directly below categories |
| Content Details | Full description, screenshots, releases, dependencies, canonical multi-source selector, Install | Click project title or **Details** in **Browse** (`ContentDetailDialog`) |
| Modpack Install | Ready-made modpacks automatically create a new independent Home profile | **Browse → Modpacks → `Install Pack`** (`DependencyDialog` → `AppState::installContentToProfile`) |
| Installed Content | Simultaneous right-hand panel with independent categories (`Mods / Shaders / Resources / More`), individual & bulk compatible updates preserving MC version & loader, version switcher, enable/disable, details, deps, remove | **Browse** right-hand **Installed Content** panel (`ContentBrowserPage` + `SelectContentVersionDialog`) |
| Presets | Create, create from profile/selection, edit, rename, duplicate, import, export, apply with compatibility preview, delete | **Browse** top panel (`Preset:` selector + `Apply` + `Presets ▾` menu + `TemplateEditorDialog` / `ApplyTemplatePreviewDialog`) |
| Local Servers Top | `+ Create Server`, `Import Server`, `Resource Limits`, `Stop All` + live **Minecraft Servers Usage** graph (green CPU, pink RAM, running count) | **Local Servers** top area (`LocalServersPage` + `ServerResourceGraphWidget`) |
| Local Servers List | Compact server rows (Name, MC version, Loader, Status, Players, Address:Port, RAM, CPU) + `Start/Stop`, `Restart`, `Edit`, `⋯` context menu (Console, Logs, Copy Address, Open Folder, Backup, Restore, Duplicate, Delete) | **Local Servers** main list (`LocalServersPage`) |
| Server Creation & Mod Import | Vanilla, Forge/Fabric/NeoForge, Profile/Modpack, World, Local JARs, Import Directory + `ServerModImportDialog` + `ServerModAnalysisDialog` + explicit unchecked EULA | **Local Servers → `+ Create Server`** / **`Import Server`** or **Profile Context Menu → `Create Local Server...`** (`CreateServerWizard`) |
| Server Editor | General, Console, Players (Whitelist & Ops), Mods/Plugins (Import from Profile / Preset / Local JARs / Mod Analysis), World, Server Properties, Java & RAM, Network (Localhost/LAN/ZeroTier), Backups, Logs | **Local Servers → `Edit`** (`ServerManagerDialog`) |
| Settings (15 Categories) | Two-pane settings: General, Appearance, Language, **Accounts** (inline), Minecraft, Java & Performance, Content Sources, Downloads, Local Servers, Network & ZeroTier, Storage, Backups, Updates, Advanced & Diagnostics, About | **Settings** page (`SettingsPage`) |
| Accounts | Local offline + Microsoft mock accounts, Add, Activate, Default, Rename, Refresh, Remove | Click **Active Account** in bottom launch panel → navigates directly to **Settings → Accounts** |
| Downloads & Tasks | Compact indicator button + expandable manager dialog (Progress, Speed, ETA, Pause/Resume, Cancel, Retry, Error details) | Bottom Launch Panel → **`Downloads`** button or **Settings → Downloads → `Open Downloads Manager...`** (`DownloadsManagerDialog`) |
| Backups | Global policy + full Backup Manager dialog + contextual controls in Profile Editor, Server Editor, and context menus | **Settings → Backups → `Open Backup Manager...`** (`BackupManagerDialog`), Profile/Server editors, and context menus |
| Updates | Startup update dialog (`--preview-startup-update`) + manual check & settings | **Settings → Updates → `Preview Update Dialog...`** (`UpdateDialog`) |
| Logs & Diagnostics | Launcher, Minecraft, Server, Downloader logs with deterministic hints | **Settings → Advanced & Diagnostics**, Profile Editor → Logs, Server Editor → Logs (`DiagnosticsDialog` & `LogViewerWidget`) |
| Background & Tray | Close-window prompt with running-server notice + `QSystemTrayIcon` menu | Window close (`CloseBehaviorDialog`), System Tray (`TrayManager`), **Settings → General** |
