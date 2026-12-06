# hikoLauncher — Architecture Document

## 1. Current Architecture Overview (`v0.3.3`, Milestone 3.3)

`hikoLauncher` separates all non-UI business logic, persistence, networking, archive inspection, dependency solving, modpack/preset engines, process launching, and skin management into a strictly widget-free **`hiko_core`** static library (`Qt6::Core + Qt6::Sql + Qt6::Network + zlib + minizip`; **zero `Qt6::Widgets` and zero `Qt6::Gui`**), consumed by a native **Qt 6 Widgets** frontend (`hikoLauncher`) with **4 permanent top-level tabs**, **zero web views**, and **zero AI heuristics**.

```text
hikoLauncher/
├── assets/
│   ├── resources.qrc                     # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg       # Scalable application logo
├── packaging/
│   └── linux/
│       └── org.hikolauncher.hikoLauncher.desktop.in  # Portable freedesktop .desktop template
├── scripts/
│   └── install-desktop-entry.sh          # No-sudo user-local desktop entry & icon installer
├── src/
│   ├── main.cpp                          # Early SIGCHLD normalization BEFORE QApplication, CLI verification flags
│   ├── VerifyM33.h / .cpp                # Milestone 3.3 live verification harness (--verify-m33)
│   ├── core/                             # hiko_core (ZERO Qt6::Widgets / Qt6::Gui)
│   │   ├── ProcessSignalGuard.h / .cpp   # POSIX SIGCHLD normalization (SIG_IGN/SA_NOCLDWAIT/blocked -> SIG_DFL unblocked) & QProcess failure diagnostics
│   │   ├── Models.h                      # Core domain models (profiles, local content, skins, accounts, tasks)
│   │   ├── LocalSkinService.h / .cpp     # Pure-zlib PNG validator, 64x32->64x64 Mojang UV converter, atomic skins/<id>.png storage, HTTPS import, CustomSkinLoader offline LocalSkin sync
│   │   ├── ContentArchiveReader.h / .cpp # Bounded minizip ZIP reader/writer + in-memory nested ZIP reader (unzOpen2_64) + zlib GZip + Minecraft level.dat NBT parser
│   │   ├── ContentMetadataParser.h/.cpp  # Local Fabric/Forge/NeoForge/mcmod.info/pack.mcmeta parser (parserVersion=2), nested jars/jarjar, Fabric provides, built-in loader libs, MC 26.x constraints
│   │   ├── DependencyModels.h            # ReleaseChannelFlag/Mask, ContentPinRecord, NormalizedDependencyEdge, PlannedContentAction, DependencyConflict, DependentModWarning
│   │   ├── DependencyResolver.h / .cpp   # Pure deterministic backtracking solver + SemVer/Maven/26.x constraint matcher + async BFS DependencyResolutionCoordinator
│   │   ├── ContentTransactionService.*   # Staged, QSaveFile-journaled multi-file install/update engine with backup-before-replace, .disabled preservation, rollback & startup crash recovery
│   │   ├── ContentUpdateService.h / .cpp # Compatible update evaluator, SQLite content_pins & content_update_cache, individual & bulk Update All graph builder
│   │   ├── ModpackModels.h / ModpackManifestParser.* / ModpackService.*  # .mrpack, CurseForge .zip, .hikoprofile.zip install/export, staging cleanup & journaled rollback
│   │   ├── PresetModels.h / PresetService.* / PresetApplicationCoordinator.*  # Persistent reusable presets, .hikopreset.zip, cross-version/cross-loader application
│   │   ├── ContentProviderModels.h / ContentProvider.* / ProviderCache.* / RemoteMediaCache.*
│   │   ├── ModrinthProvider.* / CurseForgeProvider.* / RepoDirectProvider.* / ContentInstallService.* / ContentBrowserManager.*
│   │   ├── InstalledContentService.*     # Unified async QThreadPool scanner, SQLite metadata cache, QFileSystemWatcher, live running-profile lock
│   │   ├── DownloadManager.h / .cpp      # Bounded-concurrency async downloader (streaming SHA-1 + SHA-512, custom headers, safe destructor cleanup)
│   │   ├── MinecraftVersionService / LoaderMetadataService / ForgeInstallerProcessor / MinecraftLaunchBuilder / MinecraftLauncherService
│   │   ├── JavaRuntimeService / JavaInstallerService / ArchiveExtractor / ProfileRepository / AccountRepository / LaunchConfig / DirectoryOpener
│   │   ├── DataPaths.h / .cpp            # Isolated XDG layout including skinsDir(), modpackStagingDir(), contentStagingDir(), contentJournalsDir()
│   │   ├── Database.h / .cpp             # Versioned SQLite engine (schema v7), WAL, PRAGMA quick_check, additive v1->v7 migrations
│   │   └── AppState.h / .cpp             # Reactive central state coordinator
│   ├── theme/                            # Dark (default), Light, System themes + QSS
│   ├── widgets/                          # SkinPreviewWidget (pure-QPainter 3D skin viewer + head avatar extractor), IconFactory, ProfileMediaManager, Badge, LogViewerWidget, etc.
│   ├── dialogs/                          # AccountSkinDialog, DependencyDialog, ContentUpdateDialog, ContentDetailDialog, ModpackInstallDialog, ProfileExportDialog, TemplateEditorDialog, ApplyTemplatePreviewDialog, InstanceVersionEditorDialog, etc.
│   ├── pages/                            # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage)
│   └── mainwindow/                       # 4-tab sidebar + persistent bottom launch panel (with active account skin avatar)
└── tests/
    └── test_models.cpp                   # 98-suite automated test suite + 180-file performance benchmark
```

---

## 2. Linux Process Management, `SIGCHLD` Normalization & Desktop Integration

### Root Cause of Inherited `SIGCHLD` Bug & Separate KohikoDE Note
- When a parent desktop session or application menu spawns a process with `SIGCHLD` ignored (`SIG_IGN`) or `SA_NOCLDWAIT` (observed in Linux `/proc/<pid>/status` as `SigIgn` covering bit 16 / `SIGCHLD`), POSIX preserves `SIG_IGN` across `execve()`. The Linux kernel then automatically reaps terminated child processes before `waitpid()` can observe them (`ECHILD`), causing Qt 6 `QProcess` to report abnormal termination (`QProcess::CrashExit`) with `exitCode() == 0` and empty stderr.
- **Note on KohikoDE:** The underlying cause on KohikoDE systems appears to be KohikoDE's application-launcher child process spawning path leaving `SIGCHLD` ignored across `execve()`. `hikoLauncher` intentionally does **not** modify KohikoDE source code or system configuration; instead, it protects itself defensively at startup so direct execution works reliably across KohikoDE and any POSIX desktop environment.

### Permanent Application-Level Fix (`ProcessSignalGuard`)
- Called at the very start of `main()` **before** `QApplication` initialization, Qt platform plugin loading, worker-thread creation, or any `QProcess` spawn:
  - Inspects `SIGCHLD` via `sigaction(SIGCHLD, nullptr, &oldAction)` and `sigprocmask(SIG_SETMASK, nullptr, &oldMask)`.
  - If `SIGCHLD` is `SIG_IGN`, has `SA_NOCLDWAIT`, or has a non-default handler, restores `sa_handler = SIG_DFL` with `sa_flags = 0` via `sigaction()`.
  - If `SIGCHLD` is blocked in the thread signal mask, unblocks only `SIGCHLD` via `sigprocmask(SIG_UNBLOCK, ...)`.
  - Never modifies unrelated signals and never installs a competing global `SIGCHLD` reaping handler, preserving Qt's native child-process management.
- `ProcessSignalGuard::describeProcessFailure()` provides uniform diagnostics across `JavaRuntimeService`, `JavaInstallerService`, `ArchiveExtractor`, `ForgeInstallerProcessor`, and `DirectoryOpener`, distinguishing startup failures, timeouts (with guaranteed terminate/kill cleanup), crashes, non-zero exit codes, and stderr output.
- `JavaInstallerService` additionally verifies available disk space (`QStorageInfo`), expected download byte size, SHA-256 digest, RFC 1952 gzip header magic (`0x1f 0x8b`), path-traversal/symlink-free archive listing, and post-extraction JVM validation.

### Freedesktop Desktop Integration
- Qt sets `QGuiApplication::setDesktopFileName("org.hikolauncher.hikoLauncher")`, which `xdg-desktop-portal` matches against `org.hikolauncher.hikoLauncher.desktop`.
- `packaging/linux/org.hikolauncher.hikoLauncher.desktop.in` provides a portable freedesktop template (`Icon=org.hikolauncher.hikoLauncher`, `StartupWMClass=org.hikolauncher.hikoLauncher`, `Exec=@HIKO_DESKTOP_EXEC@`) with zero hardcoded personal paths.
- `CMakeLists.txt` installs the binary, desktop entry, and scalable SVG icon via `GNUInstallDirs`; `scripts/install-desktop-entry.sh` provides a no-sudo user-local installation path into `$XDG_DATA_HOME/applications` and `$XDG_DATA_HOME/icons/hicolor/scalable/apps`.

---

## 3. Accurate Local Dependency Analysis & Nested Jar-in-Jar Support

- **`ContentArchiveReader::readZipEntriesFromMemory()`:** Reads nested `.jar` archives directly from memory using `minizip`'s `unzOpen2_64` custom memory stream (strict entry/byte bounds; zero temporary disk files).
- **`ContentMetadataParser` (`parserVersion = 2`):**
  - Parses Fabric `"jars"` arrays (`META-INF/jars/*.jar`, e.g., Sodium's 9 bundled Fabric API submodules, Fabric API's 45 submodules, Balm's `kuma-api`, PresenceFootsteps' `kirin`) and Forge/NeoForge `META-INF/jarjar/metadata.json`.
  - Records Fabric `"provides"` aliases (e.g., `indium`, `balm-fabric`).
  - Sanitizes unescaped control characters inside malformed mod JSON strings (e.g., `bclib`) before `QJsonDocument::fromJson`.
  - Recognizes built-in loader libraries automatically (`mixinextras` on Fabric `>= 0.15` & NeoForge; `fmlcore`, `javafmllanguage`, `lowcodelanguage`, `mclanguage` on Forge/NeoForge) and supports trailing `-` pre-release bounds (`~26.3-`) and modern Minecraft `26.x` version ranges.
  - Bumping `parserVersion` from `1` to `2` automatically invalidates stale v0.3.2 SQLite `content_metadata_cache` rows on next scan without deleting user data.
  - Emits structured per-dependency diagnostics (declaring mod, missing dep ID, required range, installed version, reason).

---

## 4. Custom Local Account Skins Architecture (`LocalSkinService`, Schema v7)

### Persistence & Managed Storage
- Additive transactional SQLite migration **`v6 → v7`**:
  - `accounts`: adds `skin_path TEXT NOT NULL DEFAULT ''`, `skin_model TEXT NOT NULL DEFAULT 'classic'`, `skin_sha256 TEXT NOT NULL DEFAULT ''`, `skin_updated_at INTEGER NOT NULL DEFAULT 0`.
  - `profiles`: adds `custom_skin_mode TEXT NOT NULL DEFAULT 'inherit'` (`inherit` | `enabled` | `disabled`).
- Validated skins are stored atomically (`QSaveFile`) under `<dataRoot>/skins/<accountId>.png` (never referencing fragile external paths; renaming an account preserves its skin; deleting an account removes its managed skin file; DB errors roll back the written PNG file).

### Widget-Free PNG Validation & Legacy `64×32 → 64×64` Conversion
- `LocalSkinService::validateAndNormalizePng()` decodes PNG chunks (`IHDR`, `IDAT`, `IEND`) and zlib scanlines (`zlib`, supporting all 5 PNG filter types, RGB/RGBA/Indexed/Grayscale/GrayAlpha, up to 2 MiB) directly inside `hiko_core` without `Qt6::Gui`:
  - Accepts `64×64` modern skins directly.
  - Automatically converts legacy `64×32` skins to `64×64` using Mojang's exact mirrored leg/arm UV coordinates.
  - Rejects corrupt files, non-PNG formats, invalid dimensions, oversized files, and non-HTTPS URLs.
- `importSkinFromUrl()` validates `https://` URLs with strict size limits (`2 MiB`), timeout protection, and full PNG validation before saving.

### Lightweight Pure-`QPainter` 3D Preview (`SkinPreviewWidget`)
- Renders an interactive, mouse-draggable rotatable 3D Minecraft player model (Head, Torso, Right/Left Arms in both **Classic 4px** and **Slim 3px** geometry, Right/Left Legs, plus outer Hat/Jacket/Sleeve/Pants overlay layers) using pure software `QPainter` polygon rasterization with depth sorting — zero `QtWebEngine` and zero OpenGL driver fragility.
- Provides `extractSkinHeadAvatar(path, size)` for crisp nearest-neighbor pixel-art head+hat avatars in Settings → Accounts and the persistent Bottom Launch Panel.

### Real Offline-Capable In-Game Rendering (`CustomSkinLoader` Integration)
- Uses **CustomSkinLoader** (Modrinth `idMHQ4n2`, **GPL-3.0-only**, zero external dependencies) configured exclusively with a local offline `LocalSkin` entry in `<profile>/game/CustomSkinLoader/CustomSkinLoader.json`:
  - Copies the active local account's managed PNG before launch into `<profile>/game/CustomSkinLoader/LocalSkin/skins/classic/{USERNAME}.png` (`model: "default"`) or `slim/{USERNAME}.png` (`model: "slim"`), removing any stale opposite-model file for that username so Classic ↔ Slim switches work reliably.
  - Works completely **offline** with zero network calls during gameplay.
  - **Explicit Opt-In:** Never silently installs mods without user approval; prompts the user on first launch when an active local account has a custom skin on a modded profile and `CustomSkinLoader` is not yet installed.
  - **Loader-Verified Version Selection (`recommendedCustomSkinLoaderVersionId`):**
    - Fabric `1.21.1` / `26.3`+: latest `15.1-Universal`
    - Forge `1.20.x`: `14.28-ForgeV2` (`Rcbx2QhV`) — avoids upstream `15.1-Universal` Java module split-package crash on Forge 1.20.1
    - NeoForge `1.21.x`: `14.27-ForgeV3` (`w01oabna`) — avoids upstream `15.1-Universal` `skin-manager-patch` bytecode crash on NeoForge 1.21.1
  - **Honest Limitations:** Vanilla profiles without a mod loader cannot render custom local skins (clearly communicated in UI and Profile Editor). Custom local skins are rendered locally by the client and are not guaranteed to be visible to other players on external multiplayer servers.

---

## 5. Dependency Solver, Transactions, Updates, Modpacks & Presets

- **Deterministic Backtracking Dependency Resolver (`DependencyResolver` / `DependencyResolutionCoordinator`):** Handles transitive chains, diamond deduplication, consistent cycles, SemVer/Maven/`26.x` constraints, pins, incompatibilities, already-installed reuse, explicit disabled-dependency confirmation, topological ordering, and dependent-mod removal/disable warnings.
- **Journaled Multi-File Transaction Engine (`ContentTransactionService`):** Per-profile lock + live running-profile lock, staging under `cache/staging/`, SHA-512/SHA-1 & ZIP/JAR checks, `QSaveFile` journals (`cache/journals/txn-*.json`), backup-before-replace preserving `.jar.disabled`, full rollback, startup crash recovery, and post-commit verified SQLite attribution.
- **Safe Compatible Updates (`ContentUpdateService`):** Respects profile MC version, loader, and global/per-item Release/Beta/Alpha channels, orders by ISO-8601 `publishedAt`, honors persistent version pins, and honestly classifies `UnknownSource`/`ManualOnly`/`DistributionRestricted`/`UnavailableOffline`.
- **Modpacks (`ModpackManifestParser` / `ModpackService`):** Supports `.mrpack`, CurseForge `.zip` (requires user API key), and `.hikoprofile.zip`, with `modpack_provenance`, staged install/export, journaled rollback, and automatic + on-demand `cache/modpack_staging` cleanup (`purgeAbandonedStaging`).
- **Presets (`PresetService` / `PresetApplicationCoordinator`):** Persistent `presets`/`preset_entries`, managed local files under `presets/<id>/files/`, `.hikopreset.zip` import/export, cross-version/cross-loader deterministic resolution, and live running-profile lock enforcement.

---

## 6. Upstream Technical References & Attribution

Official **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only, with MultiMC Apache-2.0 heritage) commits `5c7ad67daa624687dc9a2e798f498af0082216fb`, `19b7e82232d4993633a6075bd77506efec4cf298`, and `da6a4bb22b831e35ef7290f608e6a38c40039c4c` were studied in read-only checkouts (removed after study). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`. Optional in-game local skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only).

---

## 7. Next Milestone (Milestone 4.0)

- **Milestone 4.0 — Local Dedicated Minecraft Server Management:** Real `QProcess` server lifecycle, server-only CPU/RAM telemetry, console/RCON/log viewing, server profile/mod synchronization, and backup archiving.
- **Future:** Microsoft OAuth authentication and CurseForge live API verification once official API access is granted.
