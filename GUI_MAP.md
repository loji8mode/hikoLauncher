# hikoLauncher — GUI Map (`GUI_MAP.md`)

Exact location of every feature in the approved **4-Tab** graphical interface (updated for **Milestone 2.0**, `v0.2.0`).

| Area | Feature | Exact Location in GUI |
|---|---|---|
| Global Layout | 4 Permanent Navigation Tabs | Left Sidebar: **Home / Play**, **Browse**, **Local Servers**, **Settings** |
| Global Layout | Persistent Bottom Launch Panel | Bottom bar across all 4 pages: **Active Account** (clicks directly to **Settings → Accounts**), **Selected Launch Profile** (or clean empty state), **Downloads** pill, and **Install (Planned)** / **Play (Planned)** button |
| Visual Identity | White / Mint Green / Sakura Pink, Dark (default), Light, System | **Settings → Appearance** (`ThemeManager`) |
| Unified Profiles | Real persistent Versions, Custom Profiles, and Modpacks in SQLite | **Home / Play** left pane — Search, Sort (**Updated / Name / Version**), filters (**All / Versions / Custom / Modpacks**), `+ New`, right-click context menu (Edit, Rename, Duplicate, Change Icon/Cover, Open Folder, Safe Delete) |
| Profile Preview & Empty State | Large cover image (custom or fallback), real specs, Edit button, or clean first-run Empty State + DB Error banner | **Home / Play** right pane (`HomePlayPage`) |
| Profile Creation | Real official Mojang version list (search, Releases/Snapshots/Historical, Refresh), Loader selector (honest pending loader version), Custom Icon/Cover import + Reset, Duplicate, Java/Memory overrides | **Home / Play → `+ New`** or **Browse → `+ New Profile`** (`CreateInstanceDialog`) |
| Profile Editor | Shared persistent editor (General/Name/Icon/Cover/Real MC Versions/Loader/Open Folder/Select on Home, plus Mods, Packs, Worlds, MP Servers, Java & Memory, Launch Args, Backups, Logs) | **Home / Play → `Edit`** or context menu → `Edit...` (`InstanceVersionEditorDialog`) |
| Safe Deletion | Explicit choice: delete launcher record only vs delete isolated profile directory | **Home / Play** context menu / `⋯` menu → `Delete Profile...` |
| Browse Top Bar | Independent Destination Profile selector (persisted separately from Home) + `+ New Profile` + Preset selector/Apply/Manage | **Browse** top control panel (`ContentBrowserPage`) |
| Browse Categories & Filters | Mods, Shaders, Resource Packs, Modpacks + `More ▾`, Search, Source, Sort, `Compatible` toggle, `Filters ▾` popup | **Browse** central catalog (`ContentBrowserPage`) |
| Installed Content | Simultaneous right-hand panel reflecting real scanned local files of the selected Browse destination profile | **Browse** right-hand **Installed Content** panel (`ContentBrowserPage`) |
| Local Servers | `+ Create Server` (populated from real profiles & real Mojang releases), `Import Server`, `Resource Limits`, `Stop All`, live usage graph, compact server list & Server Editor | **Local Servers** (`LocalServersPage`, `CreateServerWizard`, `ServerManagerDialog`) |
| Settings (15 Categories) | Two-pane settings: General, Appearance, Language, **Accounts** (inline), Minecraft, Java & Performance, Content Sources, Downloads, Local Servers, **Network & ZeroTier** (real Offline Mode toggle), **Storage** (real XDG paths, SQLite health/schema, `Open Data Folder`, live `Minecraft Metadata Cache` status + `Refresh Now`), Backups, Updates, Advanced & Diagnostics, About | **Settings** page (`SettingsPage`) |
| Downloads & Backups | Popup `DownloadsManagerDialog` + `BackupManagerDialog` + contextual controls | Bottom Launch Panel → **`Downloads`** button or **Settings → Downloads / Backups** |
| Logs & Diagnostics | Live Launcher Logs (including real DB, Profile, and Mojang Metadata events) with search, severity filter, and export | **Settings → Advanced & Diagnostics**, Profile Editor → Logs, Server Editor → Logs (`DiagnosticsDialog` & `LogViewerWidget`) |
| Background & Tray | Close-window prompt with running-server notice + `QSystemTrayIcon` menu | Window close (`CloseBehaviorDialog`), System Tray (`TrayManager`), **Settings → General** |
