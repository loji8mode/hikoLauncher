# hikoLauncher — Architecture Document

## 1. Current Architecture Overview (`v0.4.1`, Milestone 4.1)

`hikoLauncher` separates all non-UI business logic, persistence, networking, archive inspection, dependency solving, evidence-based server mod classification, server compatibility planning & startup failure diagnostics, modpack/preset engines, process launching, skin geometry/management, tray visibility policy, and dedicated server management into a strictly widget-free **`hiko_core`** static library (`Qt6::Core + Qt6::Sql + Qt6::Network + zlib + minizip`; **zero `Qt6::Widgets` and zero `Qt6::Gui`**), consumed by a native **Qt 6 Widgets** frontend (`hikoLauncher`) with **4 permanent top-level tabs**, **native Linux system tray integration**, **zero web views**, and **zero AI heuristics**.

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
│   ├── VerifyM41.h / .cpp                # Stage 4.1D real-mod classification, 4-loader server/client, CPU % & GUI harness (--verify-m41 / --verify-m41-gui)
│   ├── VerifyM40D.h / .cpp               # Stage 4.0D multi-loader dedicated server, real multiplayer & isolation harness (--verify-m40d)
│   ├── VerifyM40A.h / .cpp               # Stage 4.0A native KohikoDE system tray & no-tray fallback harness (--verify-tray / --verify-tray-notray)
│   ├── VerifyM34.h / .cpp                # Milestone 3.4 live verification harness (--verify-m34)
│   ├── VerifyM33.h / .cpp                # Milestone 3.3 live verification harness (--verify-m33)
│   ├── core/                             # hiko_core (ZERO Qt6::Widgets / Qt6::Gui)
│   │   ├── ServerModClassifier.h / .cpp  # Evidence-based server mod classifier (8 outcomes, 3 confidence levels, contradiction exposure, zero hardcoded lists) + async batched ServerModClassificationCoordinator
│   │   ├── ServerCompatibilityService.*  # Environment-aware server dependency planner, safe config recommender, existing server audit/repair, advisory client-server compatibility, 9-category startup diagnostics, journaled transactional executor & startup recovery
│   │   ├── TrayVisibilityPolicy.h        # Pure widget-free state machine for gameplay auto-hide, multi-game tracking, manual restore respect, no-tray fallback & active-op close protection
│   │   ├── ServerModels.h                # DedicatedServerRecord (Schema v9), ServerPropertiesDocument, ServerWorldInspection, ProfileModCopyCandidate, ServerConsoleLine, ServerLaunchCommand
│   │   ├── ServerRepository.h / .cpp     # SQLite dedicated_servers CRUD, rename without moving dir, deep duplicate, metadata-only vs delete-files removal, interrupted-install recovery
│   │   ├── ServerConfigService.h / .cpp  # Round-trip server.properties (comments + unknown keys), explicit EULA read/write, QTcpServer port check, world inspect/downgrade guard/copy/ZIP export, safe profile config listing, server mod management
│   │   ├── ServerInstallerService.*      # Official Vanilla server.jar, Fabric server launcher, Forge & NeoForge --installServer processor runner + unix_args.txt verification, rollback preserving worlds/configs
│   │   ├── ServerProcessManager.*        # Multi-server QProcess lifecycle, structured @unix_args.txt launch, Done! readiness detection, stdin console (1,500-line ring buffer + full disk logs), graceful stop & single-PID force-kill
│   │   ├── ProcessSignalGuard.h / .cpp   # POSIX SIGCHLD normalization (SIG_IGN/SA_NOCLDWAIT/blocked -> SIG_DFL unblocked) & QProcess failure diagnostics
│   │   ├── Models.h                      # Core domain models (profiles, local content + LocalModEnvironmentMetadata, skins/SkinSource, accounts, tasks)
│   │   ├── SkinModelGeometry.h           # Widget-free exact Minecraft Java Edition PlayerModel geometry (32u tall) & ModelPart$Cube 6-face UV mapping
│   │   ├── LocalSkinService.h / .cpp     # Pure-zlib PNG validator, 64x32->64x64 Mojang UV converter, 9-character official default skin extraction from local/Mojang client JARs, Mojang DefaultPlayerSkin UUID hash, atomic skins/ storage, CustomSkinLoader sync
│   │   ├── ContentArchiveReader.h / .cpp # Bounded minizip ZIP reader/writer + in-memory nested ZIP reader (unzOpen2_64) + zlib GZip + Minecraft level.dat NBT parser
│   │   ├── ContentMetadataParser.h/.cpp  # Local Fabric/Forge/NeoForge/mcmod.info/pack.mcmeta parser (parserVersion=3): environment, entrypoints, mixin configs, clientSideOnly, displayTest, dependency sides, nested jars/jarjar, Fabric provides, built-in loader libs, MC 26.x constraints
│   │   ├── DependencyModels.h            # ReleaseChannelFlag/Mask, ContentPinRecord, NormalizedDependencyEdge, PlannedContentAction, DependencyConflict, DependentModWarning
│   │   ├── DependencyResolver.h / .cpp   # Pure deterministic backtracking solver + SemVer/Maven/26.x/MC-prefixed constraint matcher + async BFS DependencyResolutionCoordinator
│   │   ├── MissingDependencyService.*    # Profile-wide & per-mod missing dependency analyzer, authoritative 3-tier provider identity resolver, and MissingDependencyCoordinator delegating to DependencyResolver
│   │   ├── ContentTransactionService.*   # Staged, QSaveFile-journaled multi-file install/update engine with EnableDisabledDependency, backup-before-replace, .disabled preservation, rollback & crash recovery
│   │   ├── ContentUpdateService.h / .cpp # Compatible update evaluator, SQLite content_pins & content_update_cache, individual & bulk Update All graph builder
│   │   ├── ModpackModels.h / ModpackManifestParser.* / ModpackService.*  # .mrpack, CurseForge .zip, .hikoprofile.zip install/export, staging cleanup & journaled rollback
│   │   ├── PresetModels.h / PresetService.* / PresetApplicationCoordinator.*  # Persistent reusable presets, .hikopreset.zip, cross-version/cross-loader application
│   │   ├── ContentProviderModels.h / ContentProvider.* / ProviderCache.* / RemoteMediaCache.*
│   │   ├── ModrinthProvider.* / CurseForgeProvider.* / RepoDirectProvider.* / ContentInstallService.* / ContentBrowserManager.*
│   │   ├── InstalledContentService.*     # Unified async QThreadPool scanner, SQLite metadata cache (parserVersion=3), QFileSystemWatcher, live running-profile lock
│   │   ├── DownloadManager.h / .cpp      # Bounded-concurrency async downloader (streaming SHA-1 + SHA-512, custom headers, safe destructor cleanup)
│   │   ├── MinecraftVersionService / LoaderMetadataService / ForgeInstallerProcessor / MinecraftLaunchBuilder / MinecraftLauncherService
│   │   ├── JavaRuntimeService / JavaInstallerService / ArchiveExtractor / ProfileRepository / AccountRepository / LaunchConfig / DirectoryOpener
│   │   ├── DataPaths.h / .cpp            # Isolated XDG layout including serversDir(), serverRootDir(), serverRuntimeDir(), serverStagingDir(), sharedVersionServerJarPath(), skinsDir(), defaultSkinsDir(), modpackStagingDir(), contentStagingDir(), contentJournalsDir()
│   │   ├── Database.h / .cpp             # Versioned SQLite engine (schema v9), WAL, PRAGMA quick_check, additive v1->v9 migrations
│   │   └── AppState.h / .cpp             # Reactive central state coordinator (clients + servers + ServerCompatibilityService + startup journal recovery + UI tray suspension)
│   ├── theme/                            # Dark (default), Light, System themes + QSS
│   ├── widgets/                          # TrayManager (native QSystemTrayIcon), SkinPreviewWidget, IconFactory, ProfileMediaManager, Badge, LogViewerWidget, etc.
│   ├── dialogs/                          # CreateServerWizard (3-mode + auto mod classification & plan confirmation), ServerCompatibilityDialog, ClientServerCompatDialog, AccountSkinDialog, MissingDependenciesDialog, DependencyDialog, ContentUpdateDialog, ContentDetailDialog, ModpackInstallDialog, ProfileExportDialog, TemplateEditorDialog, InstanceVersionEditorDialog, etc.
│   ├── pages/                            # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage)
│   └── mainwindow/                       # 4-tab sidebar + persistent bottom launch panel + native tray lifecycle wiring
└── tests/
    └── test_models.cpp                   # 133-suite automated test suite + 180-file & 50/100/250/500-mod benchmarks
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

## 4. Accurate Minecraft Skin Rendering & Authentic Default Skins (`SkinModelGeometry`, `LocalSkinService`, Schema v8)

### Persistence & Managed Storage
- Additive transactional SQLite migrations **`v6 → v7 → v8`**:
  - `accounts`: adds `skin_path`, `skin_model`, `skin_sha256`, `skin_updated_at`, `skin_source` (`auto_default` | `standard_default` | `custom`), and `default_skin_id` (`steve`, `alex`, `ari`, `efe`, `kai`, `makena`, `noor`, `sunny`, `zuri`). Existing accounts with custom skins migrate cleanly to `custom`; accounts without custom skins migrate to `auto_default`.
  - `profiles`: adds `custom_skin_mode TEXT NOT NULL DEFAULT 'inherit'` (`inherit` | `enabled` | `disabled`).
- Validated custom skins are stored atomically (`QSaveFile`) under `<dataRoot>/skins/<accountId>.png`. Authentic official Minecraft default textures extracted from official client JARs are stored under `<dataRoot>/skins/defaults/{wide,slim}/{character}.png` and are **never redistributed inside the public GPL repository or source archives**.

### Authentic Default Minecraft Skin Acquisition & Selection
- Supports all **9 official modern Minecraft default characters** (`Steve`, `Alex`, `Ari`, `Efe`, `Kai`, `Makena`, `Noor`, `Sunny`, `Zuri`) in both `wide` (Classic 4px) and `slim` (Slim 3px) variants (18 textures total).
- `LocalSkinService::extractDefaultSkinsFromClientJar()` and `ensureDefaultSkinsCachedFromLocalJars()` extract authentic PNGs (`assets/minecraft/textures/entity/player/{wide,slim}/*.png`) directly in memory from locally installed official Minecraft client JARs (`shared/versions/<ver>/<ver>.jar`).
- If no local Minecraft client JAR contains the 18 default skins yet, `acquireDefaultSkinsFromOfficialMinecraft()` downloads an official modern Minecraft release JAR via the existing `MinecraftVersionService` + `DownloadManager` (with SHA-1 verification) and extracts the textures locally.
- Implements Mojang's exact `DefaultPlayerSkin` selection algorithm (`selectAutomaticDefaultSkin(username, mcVersion)`):
  - Computes Java's exact offline `UUID.nameUUIDFromBytes("OfflinePlayer:" + username)` (UUIDv3) and Java's exact `UUID.hashCode()` (`(int)((msb ^ lsb) >> 32) ^ (int)(msb ^ lsb)`).
  - For Minecraft `1.19.3+` and `26.x+`: indexes Mojang's exact 18-entry `DEFAULT_SKINS` table (`0..8` slim `alex..zuri`, `9..17` wide `alex..zuri`) using `Math.floorMod(hashCode, 18)`.
  - For Minecraft `<= 1.19.2`: selects `Alex (Slim)` when `(hashCode & 1) != 0` and `Steve (Classic)` otherwise.

### Exact Minecraft Java Edition Player Geometry & Perspective-Correct Z-Buffered 3D Renderer (`SkinModelGeometry.h`, `SkinPreviewWidget`)
- **`SkinModelGeometry.h` (widget-free in `hiko_core`):** Defines exact Minecraft Java Edition `PlayerModel` geometry verified against official client bytecode:
  - Base height = exactly **32 model units** (`Head 8×8×8`, `Torso 8×12×4`, `Classic arms 4×12×4` at `x = ±6`, `Slim arms 3×12×4` at `x = ±5.5`, `Legs 4×12×4` at `x = ±2`).
  - Outer layer `CubeDeformation` inflation: `Hat +0.5/side` (`9×9×9`), `Jacket / Sleeves / Trouser layers +0.25/side`.
  - Exact `ModelPart$Cube` 6-face UV layout on `64×64` textures, including Mojang's flipped Bottom (`UP` in MC Y-down) face V-coordinate and distinct left/right asymmetric limb coordinates.
- **`SkinPreviewWidget` (pure C++20 software 3D rasterizer, zero WebEngine/OpenGL bloat):**
  - Renders true 1:1 non-stretching pinhole perspective (`aspect = w / h`) with exact rotation around the model center, per-pixel Z-buffering (`std::vector<float>`), perspective-correct `1/w` barycentric interpolation, nearest-neighbor pixel-perfect texel sampling, subtle directional face shading, and two-pass rendering (solid inner base pass with backface culling, followed by double-sided alpha-tested outer overlay pass so hollow hats/sleeves render cleanly from all angles).
  - Exposes deterministic `renderSkinToImage(...)` for automated pixel verification and `extractSkinHeadAvatar(...)` for crisp head+hat avatars in Settings → Accounts and the persistent Bottom Launch Panel.

### Widget-Free PNG Validation, Legacy Conversion & `CustomSkinLoader` Integration
- `LocalSkinService::validateAndNormalizePng()` decodes PNG chunks and zlib scanlines inside `hiko_core` without `Qt6::Gui`, accepting `64×64` modern skins and converting legacy `64×32` skins to `64×64` using Mojang's exact mirrored leg/arm UV coordinates.
- Offline-capable in-game rendering on Fabric, Forge, and NeoForge via opt-in **CustomSkinLoader** (Modrinth `idMHQ4n2`, **GPL-3.0-only**, `LocalSkin` offline mode) supports **both imported custom skins and explicitly selected standard default characters**, with loader-verified versions (`15.1-Universal` on Fabric `1.21.1`/`26.3`, `14.28-ForgeV2` on Forge `1.20.x`, `14.27-ForgeV3` on NeoForge `1.21.x`).

---

## 5. Dependency Solver, Missing Dependency Installation, Transactions, Updates, Modpacks & Presets

- **Deterministic Backtracking Dependency Resolver (`DependencyResolver` / `DependencyResolutionCoordinator`):** Handles transitive chains, diamond deduplication, consistent cycles, SemVer/Maven/`26.x` and MC-prefixed/loader-suffixed version strings (e.g. `mc26.3-0.9.3-fabric`, `mc1.21.1-0.8.13-fabric`), pins (including path-based pins for manually imported mods), incompatibilities, already-installed reuse, explicit disabled-dependency confirmation, topological ordering, and dependent-mod removal/disable warnings.
- **Browse `Install Missing Dependencies` (`MissingDependencyService` / `MissingDependenciesDialog`):**
  - Reuses `ContentMetadataParser`, `InstalledContentService`, `DependencyResolutionCoordinator`, `DependencyResolver`, and `ContentTransactionService` without introducing a competing solver.
  - Analyzes enabled installed mods (profile-wide or single-mod scope), skips built-in components (`minecraft`, `java`, `fabricloader`, `forge`, `neoforge`, `mixinextras`, `fmlcore`, `javafmllanguage`, `lowcodelanguage`, `mclanguage`), embedded JARs, Fabric `provides`, already-satisfied deps, and optional deps; detects compatible disabled installed mods (offering `EnableDisabledDependency` without re-downloading) and incompatible installed versions (proposing safe updates while respecting pins).
  - Resolves missing mod IDs authoritatively (local provider attribution → SHA-512 hash + provider version required edges → audited canonical library ModID-to-Modrinth-ID map) and reports unknown mod IDs honestly as **Unresolved** rather than guessing by display name.
- **Journaled Multi-File Transaction Engine (`ContentTransactionService`):** Per-profile lock + live running-profile lock, unified execution of `InstallNew` / `InstallDependency` / `UpdateExisting` / `EnableDisabledDependency`, staging under `cache/staging/`, SHA-512/SHA-1 & ZIP/JAR checks, `QSaveFile` journals (`cache/journals/txn-*.json`), backup-before-replace preserving `.jar.disabled`, full rollback, startup crash recovery, and post-commit verified SQLite attribution.
- **Safe Compatible Updates (`ContentUpdateService`):** Respects profile MC version, loader, and global/per-item Release/Beta/Alpha channels, orders by ISO-8601 `publishedAt`, honors persistent version pins, and honestly classifies `UnknownSource`/`ManualOnly`/`DistributionRestricted`/`UnavailableOffline`.
- **Modpacks (`ModpackManifestParser` / `ModpackService`):** Supports `.mrpack`, CurseForge `.zip` (requires user API key), and `.hikoprofile.zip`, with `modpack_provenance`, staged install/export, journaled rollback, and automatic + on-demand `cache/modpack_staging` cleanup (`purgeAbandonedStaging`).
- **Presets (`PresetService` / `PresetApplicationCoordinator`):** Persistent `presets`/`preset_entries`, managed local files under `presets/<id>/files/`, `.hikopreset.zip` import/export, cross-version/cross-loader deterministic resolution, and live running-profile lock enforcement.

---

## 6. Native Linux System Tray Integration (`TrayVisibilityPolicy`, `TrayManager`, `MainWindow`)

- **Widget-Free Policy State Machine (`TrayVisibilityPolicy.h`):** Governs every visibility transition deterministically and is directly unit-tested (Suites 108–112):
  - Triggers hide *only* on `MinecraftLauncherService::gameProcessStarted(profileId, pid)` (emitted strictly from `QProcess::started` — never during downloads, mod installs, Java downloads, or confirmation dialogs).
  - Distinguishes `AutoHiddenByGame` vs `ManuallyHiddenByUser` and records manual user restore (`m_userManuallyRestoredDuringGame`) so the launcher never fights the user by re-hiding while they inspect logs or manage servers.
  - Tracks multi-game sets (`m_runningGameIds`) so auto-restore occurs only after the final active game exits (or immediately on launch failure / crash so diagnostics remain visible).
  - Handles absent system trays safely (`MinimizeFallback` instead of making the window unreachable) and automatically restores if tray availability disappears mid-session.
  - Guards quit/close requests with explicit confirmation whenever any Minecraft game, dedicated server, or active content/install transaction is running — never silently terminating a dedicated server.
- **Native Tray Frontend (`TrayManager.h/.cpp`):** Uses native Qt 6 `QSystemTrayIcon` with `IconFactory::appLogoIcon(32)` (verified live in Arch Linux / KohikoDE under X11), live tooltip reflecting active games and dedicated servers, context menu (`Show/Hide`, `Running Games`, `Local Servers`, `Running Servers`, `Downloads`, `Quit`), geometry/maximized state preservation, and `AppState::setUiSuspendedForTray()` to pause non-essential UI timers while hidden without pausing process supervision, downloads, or logging.

---

## 7. Local Dedicated Server Subsystem (`ServerRepository`, `ServerInstallerService`, `ServerProcessManager`, `ServerConfigService`, Schema v9)

- **Strict Client/Server Isolation:** Dedicated servers reside independently under `<dataRoot>/servers/<server-uuid>/server/` (`mods/`, `config/`, `world/`, `logs/`, `server.properties`, `eula.txt`). Server display names are editable without moving directories. Client profile files are never shared or symlinked; profile-to-server and world-to-server imports perform deep copies with allowlisted relative paths.
- **Additive SQLite Schema Migration (`v8 → v9`):** Adds the `dedicated_servers` table storing UUID, display name, Minecraft version, loader type/version, relative directory, Java override/path, min/max RAM, JVM args, bind address (`127.0.0.1` default), port (`25565` default), explicit EULA acceptance timestamp, install state (`NotInstalled`/`Installing`/`Installed`/`Failed`), active world name, optional source profile / imported world provenance, and timestamps. Runtime `Running` state is **never** persisted to disk; interrupted `Installing` journals recover cleanly to `Failed` on startup.
- **Official Server Installation (`ServerInstallerService`):**
  - **Vanilla:** Parses official Mojang `<mcVersion>.json` `downloads.server` (`url`, `sha1`, `size`), caches verified JAR in `shared/versions/<ver>/<ver>-server.jar`, and copies to `<runtimeDir>/server.jar`.
  - **Fabric:** Verifies official Mojang `server.jar`, downloads official `https://meta.fabricmc.net/v2/versions/loader/<mc>/<loader>/1.1.2/server/jar` → `fabric-server-launch.jar`, and writes `fabric-server-launcher.properties` (`serverJar=server.jar`).
  - **Forge & NeoForge:** Downloads the official installer JAR via `LoaderMetadataService`, executes `<selectedJava> -jar <installer> --installServer <runtimeDir>` directly (normalized `SIGCHLD`), verifies generated `libraries/net/{minecraftforge/forge,neoforged/neoforge}/.../unix_args.txt`, and dispatches installation asynchronously via `QTimer::singleShot(0, ...)` to prevent synchronous warm-cache re-entrancy. Rollback on failure/cancel cleans partial install artifacts while preserving existing worlds and configs.
- **Process Supervision & Console (`ServerProcessManager`):**
  - Pre-launch guards enforce explicit Minecraft EULA acceptance (`eula=true` on disk & DB), verify server installation on disk, detect occupied ports via `QTcpServer` bind check, check compatible Java runtime + RAM headroom warnings, and prevent duplicate server launches.
  - Launches directly with structured `QStringList` arguments (zero shell scripts): `-Xms.. -Xmx.. -jar server.jar nogui` (Vanilla), `-jar fabric-server-launch.jar nogui` (Fabric), or `@libraries/.../unix_args.txt nogui` (Forge/NeoForge) using the exact selected Java binary.
  - Detects server readiness (`Done (...)! For help`), streams stdout/stderr to a bounded `1,500`-line in-memory ring buffer + persistent full disk log, supports sanitized interactive stdin commands, performs graceful `stop` shutdown with `30s` timeout, and restricts `Force Stop` to the tracked single child PID after explicit confirmation.

---

## 8. Evidence-Based Server Mod Classification & Compatibility Subsystem (`ServerModClassifier`, `ServerCompatibilityService`, `v0.4.1`)

- **Zero Hardcoded Mod Lists:** The legacy `kKnownClientOnlyModIds` heuristic was completely removed. Every classification derives strictly from static JAR metadata and verified, hash-matched provider metadata.
- **Static Local JAR Metadata Inspection (`ContentMetadataParser`, `parserVersion = 3`):**
  - **Fabric (`fabric.mod.json`):** Extracts explicit `environment` (`"client"` / `"server"` / `"*"`), `entrypoints` (`main`, `server`, `client`, `preLaunch`, custom), `mixins` declarations + bounded static inspection of referenced mixin JSON configs (`mixins` common vs `client` vs `server` lists), `depends`/`recommends`/`suggests`/`breaks`/`conflicts`, `provides`, nested `jars`, and Minecraft/Fabric Loader constraints. Client-only entrypoints or mixins *without* explicit `environment: "client"` are treated as advisory/weak signals (yielding `UnknownEnvironment` rather than falsely claiming `ConfirmedClientOnly`).
  - **Forge / NeoForge (`META-INF/mods.toml`, `META-INF/neoforge.mods.toml`):** Extracts `clientSideOnly`, advisory `displayTest` (`IGNORE_ALL_VERSION` / `IGNORE_SERVER_VERSION` — explicitly never treated as definitive physical-side proof alone), dependency `side` (`CLIENT` / `SERVER` / `BOTH`) and `type` (`required`/`optional`/`incompatible`/`discouraged`), `jarjar` metadata, and Maven version ranges. Never executes mod bytecode.
- **Batched Cached Provider Lookups (`ModrinthProvider`, `ProviderCache`):**
  - `fetchVersionFilesBySha512Batch` (`POST /v2/version_files`) and `fetchProjectsBatch` (`GET /v2/projects?ids=[...]`) chunk hashes/IDs in batches of ≤100, verify exact SHA-512 artifact identity (never matching solely by similar name), cache results in SQLite `ProviderCache`, respect rate limits, and perform `0` network requests when cached or offline. CurseForge live API remains gated on user-supplied API key (zero scraping).
- **8 Classification Outcomes, Confidence & Conservative Contradiction Policy (`ServerModClassifier`):**
  - Outcomes: `ConfirmedClientOnly`, `ConfirmedServerOnly`, `ClientAndServerCompatible`, `ServerCompatibleClientOptional`, `EmbeddedDependency`, `UnknownEnvironment`, `Incompatible`, `Conflicting`.
  - Confidence: `High` (agreeing authoritative local + provider evidence, or explicit local loader/version incompatibility), `Medium` (single authoritative source without conflict), `Low` (incomplete/ambiguous/conflicting evidence).
  - Contradictions (e.g., Modrinth says server-compatible while local `fabric.mod.json` says `environment: "client"`, or a project supports servers while a specific release JAR does not) are never silently discarded; they are surfaced as `Conflicting` (excluded by default) with full structured `ClassificationEvidence` items.
- **Environment-Aware Server Dependency Planning, Journaled Execution & Diagnostics (`ServerCompatibilityService`):**
  - `buildServerInstallPlan` re-evaluates dependencies strictly against the **planned server mod set** (filtering out client-only `side=CLIENT` edges, built-in loader components, embedded JARs, and Fabric `provides` aliases), surfaces disabled deps, conflicts, and unresolved mandatory deps, and merges auto-resolved provider downloads from `MissingDependencyCoordinator` + `DependencyResolver`.
  - `recommendConfigFilesForIncludedMods` pairs safe server/common configs with included server mod IDs while excluding client-only/shader/keybind configs (`options.txt`, `iris.properties`, `sodium-options.json`, etc.).
  - `executeServerInstallPlanSync` and `executeServerRepairPlanSync` write `QSaveFile` transaction journals under `cache/journals/srv-txn-*.json`, verify SHA-512/SHA-1 and ZIP/JAR integrity, back up replaced files, roll back atomically on mid-commit failure, and recover interrupted journals cleanly on startup (`AppState::recoverInterruptedServerTransactions`).
  - `analyzeExistingServer` audits existing server `mods/` directories and builds checkbox-confirmed repair plans; `analyzeClientServerCompatibility` provides read-only advisory multiplayer diagnostics; and `analyzeStartupFailure` classifies server startup logs into 9 actionable categories (`ClientOnlyModCrash`, `MissingDependency`, `DuplicateModId`, `IncompatibleJava`, `PortAlreadyInUse`, `OutOfMemory`, `EulaNotAccepted`, `CorruptedWorldOrConfig`, `UnknownCrash`).

---

## 9. Upstream Technical References & Attribution

Official **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only, with MultiMC Apache-2.0 heritage) commits `5c7ad67daa624687dc9a2e798f498af0082216fb`, `19b7e82232d4993633a6075bd77506efec4cf298`, and `da6a4bb22b831e35ef7290f608e6a38c40039c4c` were studied in read-only checkouts (removed after study). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`. Optional in-game local skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only).

---

## 10. Next Milestones (Milestone 4.2+)

- **Milestone 4.2:** ZeroTier/LAN remote hosting helpers, real-time server CPU/RAM telemetry graphs, player management UI (`ops`/`whitelist`/`bans`), scheduled backups, and optional detached hosting.
- **Future:** Microsoft OAuth device-code authentication and CurseForge live API verification once official API access is granted.
