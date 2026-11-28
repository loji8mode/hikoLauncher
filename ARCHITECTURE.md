# hikoLauncher — Architecture Document

## 1. Current Milestone 1 Architecture (GUI-First Foundation)

Milestone 1 intentionally establishes a clean, lightweight, modular C++20 / Qt 6 architecture that keeps the GUI decoupled from future backend implementations without building empty speculative abstraction towers:

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc               # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                    # Entry point, CLI flags, startup update flow, screenshot tour
│   ├── core/
│   │   ├── Models.h                # Domain structs & enums (LaunchTarget, Account, ContentProject, LocalServer, etc.)
│   │   ├── BackendBoundary.h       # Clean service contracts for future Prism / hiko-core integration
│   │   ├── MockData.h / .cpp       # Realistic mock datasets + safe read-only Linux system & JVM probes
│   │   └── AppState.h / .cpp       # Reactive central state, mock CRUD, isolated QSettings persistence
│   ├── theme/
│   │   └── ThemeManager.h / .cpp   # Centralized Dark (default), Light, and System themes + QSS
│   ├── widgets/                    # Reusable UI components
│   │   ├── IconFactory.*           # High-DPI SVG & vector-drawn icons (logo, loaders, emblems, nav, avatars)
│   │   ├── Badge.*                 # Theme-aware status/tag pill widget
│   │   ├── EmptyErrorLoading.h     # Reusable Empty / Error / Loading state widget
│   │   ├── LogViewerWidget.*       # Reusable log viewer with search, severity filter, export, deterministic hints
│   │   ├── SettingsSection.*       # Reusable settings card + row layout
│   │   ├── VersionSelectorWidget.* # TLauncher-inspired visual version & instance selector popup
│   │   └── TrayManager.*           # QSystemTrayIcon background mode integration
│   ├── dialogs/                    # Complete secondary dialogs & multi-step wizards
│   │   ├── CreateInstanceDialog.*
│   │   ├── InstanceVersionEditorDialog.*   # Unified 12-section editor for Instances AND Ordinary MC Versions
│   │   ├── ContentDetailDialog.*
│   │   ├── DependencyDialog.*              # Dependency preview + BulkInstallDialog
│   │   ├── AccountManagerDialog.*
│   │   ├── CreateServerWizard.*
│   │   ├── ServerModAnalysisDialog.*
│   │   ├── ServerManagerDialog.*           # 10-tab dedicated local server manager
│   │   ├── TemplateEditorDialog.*          # Template editor + ApplyTemplatePreviewDialog
│   │   └── SystemDialogs.*                 # UpdateDialog, CloseBehaviorDialog, ResourceRefusalDialog, Backup dialogs, DiagnosticsDialog
│   ├── pages/                      # All 9 primary navigation pages
│   │   ├── HomePlayPage.*
│   │   ├── VersionsPage.*
│   │   ├── InstancesPage.*
│   │   ├── ContentBrowserPage.*
│   │   ├── TemplatesPage.*
│   │   ├── LocalServersPage.*
│   │   ├── DownloadsTasksPage.*
│   │   ├── BackupsPage.*
│   │   └── SettingsPage.*          # 14-category global settings view
│   └── mainwindow/
│       └── MainWindow.*            # Sidebar navigation, top utility bar, stacked pages, tray close flow
└── tests/
    └── test_models.cpp             # Core model, mock CRUD, and resource policy sanity tests
```

### Target Library Separation
- **`hiko_core` (static library):** Links only `Qt6::Core` and `Qt6::Sql` — **zero `Qt6::Widgets` dependency**. This establishes the exact boundary needed for a future headless CLI (`hiko-cli`), SQLite storage layer, and Prism Launcher backend integration.
- **`hikoLauncher` (GUI executable):** Links `hiko_core`, `Qt6::Widgets`, `Qt6::Gui`, and `Qt6::Svg`.

## 2. Planned Future Integration Strategy (Prism Launcher + New Subsystems)

Once the GUI foundation is approved, real backend functionality will be integrated incrementally behind `hiko_core` without rewriting the GUI:

1. **SQLite Structured Store (`Qt6::Sql`):** Persist instances, canonical content mappings, templates, backup metadata, local server definitions, and account bindings cleanly in `~/.local/share/hikoLauncher/hiko.db` (separate from existing Minecraft installs).
2. **Prism Launcher Backend Reuse (GPL-3.0-only):**
   - Version metadata (`MojangVersionFormat`, `Component*`, `PackProfile`)
   - Launch pipeline (`LaunchTask`, `LaunchStep` steps for assets, libraries, natives, JVM args)
   - Java discovery & Adoptium/Temurin installation (`java/*`)
   - Mod loader installation (Fabric, Forge, NeoForge)
   - Microsoft OAuth device-code auth (`minecraft/auth/*`) alongside new local offline profiles
   - Base `ResourceAPI` adapted into hikoLauncher's unified multi-provider `ResourceProvider` system (Modrinth, CurseForge with user-supplied key, GitHub, GitLab, Hangar, Local, Direct URLs) + canonical project matching
3. **New hikoLauncher-Native Subsystems:**
   - **Local Server Manager:** Real dedicated server process supervisor (`QProcess`), live console I/O, `server.properties` parser/writer, safe world copy creator, automatic Server Mod Analyzer (JAR + loader metadata + provider side checks), LAN/ZeroTier networking helper, and real memory/CPU resource protection enforcement.
   - **Deterministic Dependency Resolver:** Version/loader-preserving dependency solver and bulk installer.
   - **In-Place Startup Updater:** Pre-GUI check, checksum + detached signature verification, atomic swap, and seamless re-exec into the main window.
