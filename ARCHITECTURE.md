# hikoLauncher — Architecture Document

## 1. Current Milestone 1.1 Architecture (Redesigned 4-Tab Native Qt 6 GUI)

Milestone 1.1 consolidates the GUI into **four permanent main pages** backed by a unified `GameProfile` (`LaunchTarget`) model, keeping `hiko_core` strictly decoupled from `Qt6::Widgets`:

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                  # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg    # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                       # Entry point, CLI flags, startup update flow, screenshot tour
│   ├── core/
│   │   ├── Models.h                   # Domain structs & enums (GameProfile/LaunchTarget, ProfileOrigin, Account, ContentProject, LocalServer, ServerResourceSample)
│   │   ├── BackendBoundary.h          # Clean service contracts for future Prism / hiko-core integration
│   │   ├── MockData.h / .cpp          # Realistic mock datasets + safe read-only Linux system & JVM probes
│   │   └── AppState.h / .cpp          # Reactive central state, profile/content/preset/server mock CRUD, server resource history, isolated QSettings
│   ├── theme/
│   │   └── ThemeManager.h / .cpp      # Centralized Dark (default), Light, and System themes + QSS
│   ├── widgets/                       # Reusable UI components
│   │   ├── IconFactory.*              # High-DPI SVG & vector icons + procedural/custom profile cover renderer
│   │   ├── Badge.*                    # Theme-aware status/tag pill widget
│   │   ├── EmptyErrorLoading.h        # Reusable Empty / Error / Loading state widget
│   │   ├── LogViewerWidget.*          # Reusable log viewer with search, severity filter, export, deterministic hints
│   │   ├── SettingsSection.*          # Reusable settings card + row layout
│   │   ├── ServerResourceGraphWidget.*# Live dual-series Minecraft-server-only CPU (green) + RAM (pink) graph
│   │   └── TrayManager.*              # QSystemTrayIcon background mode integration
│   ├── dialogs/                       # Contextual editors, wizards, and secondary managers
│   │   ├── CreateInstanceDialog.*     # Unified profile creation (Standard, Custom, Duplicate, Import, Preset + Cover picker)
│   │   ├── InstanceVersionEditorDialog.* # Shared Profile Editor (General + Cover, Mods, Packs, Worlds, MP, Java/RAM, Args, Backups, Logs)
│   │   ├── ContentDetailDialog.*      # Project details, gallery placeholders, versions, dependencies, multi-source selector
│   │   ├── DependencyDialog.*         # Dependency & compatibility preview + BulkInstallDialog
│   │   ├── TemplateEditorDialog.*     # Preset editor + Apply Preset Preview dialog
│   │   ├── CreateServerWizard.*       # 3-step server wizard with profile/preset/local JAR mod import & explicit unchecked EULA
│   │   ├── ServerModAnalysisDialog.*  # Automatic server mod analysis with manual override
│   │   ├── ServerManagerDialog.*      # Comprehensive Server Editor (Overview, Console, Players, Mods/Plugins + Import, World, Properties, Java/RAM, Network, Backups, Logs)
│   │   ├── SecondaryManagerDialogs.*  # DownloadsManagerDialog, BackupManagerDialog, ServerModImportDialog, SelectContentVersionDialog
│   │   └── SystemDialogs.*            # UpdateDialog, CloseBehaviorDialog, ResourceRefusalDialog, Backup dialogs, DiagnosticsDialog
│   ├── pages/                         # ONLY 4 permanent top-level pages
│   │   ├── HomePlayPage.*             # Unified profile library (left) + cover preview & Edit (right)
│   │   ├── ContentBrowserPage.*       # Top target/preset bar + central browser + simultaneous right Installed Content panel
│   │   ├── LocalServersPage.*         # Creation controls + ServerResourceGraphWidget + compact server list
│   │   └── SettingsPage.*             # Two-pane 15-category Settings with inline Accounts management
│   └── mainwindow/
│       └── MainWindow.*               # 4-tab permanent sidebar + content stack + persistent bottom launch panel
└── tests/
    └── test_models.cpp                # Core model, profile/modpack/update/preset/server policy tests
```

### Target Library Separation
- **`hiko_core` (static library):** Links only `Qt6::Core` and `Qt6::Sql` — **zero `Qt6::Widgets` dependency**. Establishes the clean boundary for future SQLite storage, Prism Launcher backend integration, and headless CLI (`hiko-cli`).
- **`hikoLauncher` (GUI executable):** Links `hiko_core`, `Qt6::Widgets`, `Qt6::Gui`, and `Qt6::Svg`.

## 2. Planned Future Integration Strategy (Prism Launcher + New Subsystems)

Once the redesigned Milestone 1.1 GUI is approved, real backend functionality will be integrated incrementally behind `hiko_core` without rewriting the UI:

1. **SQLite Structured Store (`Qt6::Sql`):** Persist unified profiles, canonical content mappings, presets, backup metadata, local server definitions, and account bindings in `~/.local/share/hikoLauncher/hiko.db`.
2. **Prism Launcher Backend Reuse (GPL-3.0-only):**
   - Version metadata, shared immutable libraries/assets/Java runtimes, isolated per-profile mutable files (`mods/`, `saves/`, `config/`, `resourcepacks/`, `shaderpacks/`, `options.txt`).
   - Launch pipeline, Java discovery & Adoptium/Temurin installation, Fabric/Forge/NeoForge loader installation, Microsoft OAuth device-code auth alongside local offline profiles.
   - Multi-provider `ResourceProvider` system (Modrinth, CurseForge with user key, GitHub, GitLab, Hangar, Local, Direct URLs) + canonical project matching.
3. **New hikoLauncher-Native Subsystems:**
   - **Local Server Manager:** Real `QProcess` dedicated server supervisor, live console I/O, `server.properties` management, safe world copies, automatic Server Mod Analyzer, LAN/ZeroTier helper, and real memory/CPU resource protection + real per-server process metrics feeding `ServerResourceGraphWidget`.
   - **Deterministic Dependency Resolver:** Version/loader-preserving dependency solver, compatible update verifier, and preset applier.
   - **In-Place Startup Updater:** Pre-GUI update check, signature verification, atomic replacement, and seamless relaunch.
