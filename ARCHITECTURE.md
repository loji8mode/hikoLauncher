# hikoLauncher — Architecture Document

## 1. Current Architecture Overview (`v0.5.1`, Milestone 5.1)

`hikoLauncher` separates all non-UI business logic, persistence, networking, archive inspection, native `libxml2` HTML DOM parsing (`CurseForgeWebProvider`), dependency solving, evidence-based server mod classification, server compatibility planning & startup failure diagnostics, Linux `/proc` server resource monitoring, authenticated supervisor IPC, non-destructive ZeroTier networking, HMAC-SHA256 authenticated multiplayer local-account skin synchronization (`ServerSkinSyncService`), WAL-safe native backup & recovery (`BackupService`), Ed25519 signed self-updates (`LauncherUpdateService`), reference-safe storage auditing, modpack/preset engines, process launching (including `ProcessSignalGuard::cleanChildEnvironment()` AppImage isolation & Forge/NeoForge `client-*-extra.jar` support), skin geometry/management, tray visibility policy, and dedicated server management into a strictly widget-free **`hiko_core`** static library (`Qt6::Core + Qt6::Sql + Qt6::Network + OpenSSL::Crypto + zlib + minizip + libxml2`; **zero `Qt6::Widgets` and zero `Qt6::Gui`**), consumed by TWO native executables:
- **`hikoLauncher`** — Native **Qt 6 Widgets** desktop frontend with **4 permanent top-level tabs** (with lazy secondary tab & Settings sub-page construction), **native Linux system tray integration**, **zero web views**, and **zero AI heuristics**.
- **`hikoServerSupervisor`** — Independent headless C++20 background server supervisor (`Qt6::Core + Qt6::Sql + Qt6::Network + OpenSSL::Crypto` via `hiko_core`; **zero `Qt6::Widgets`, zero `Qt6::Gui`, and zero `X11`**) owning dedicated server processes and per-server multiplayer skin sync endpoints independently of the launcher GUI lifecycle.

```text
hikoLauncher/
├── assets/
│   ├── resources.qrc                     # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg       # Scalable application logo
├── packaging/
│   ├── linux/
│   │   ├── org.hikolauncher.hikoLauncher.desktop.in   # Portable freedesktop .desktop template
│   │   └── org.hikolauncher.hikoLauncher.metainfo.xml # AppStream metadata for Linux software centers
│   ├── appimage/
│   │   └── build-appimage.sh             # Reproducible x86_64 AppImage builder (hikoLauncher + hikoServerSupervisor)
│   ├── arch/
│   │   └── PKGBUILD                      # Clean Arch Linux package recipe (verified via local makepkg)
│   └── flatpak/
│       ├── org.hikolauncher.hikoLauncher.yml # Least-privilege Flatpak manifest
│       └── README.md                     # Documented Flatpak sandbox scope & limitations
├── scripts/
│   └── install-desktop-entry.sh          # No-sudo user-local desktop entry & icon installer
├── src/
│   ├── main.cpp                          # Early SIGCHLD normalization BEFORE QApplication, pre-GUI signed update apply/re-exec, CLI verification & startup benchmark flags
│   ├── VerifyM50A.h / .cpp               # Stage 5.0A live two-client Fabric 26.3 mutual skin verification & Stage 5.0F live Vanilla 1.21.4 backup/restore harness (--verify-m50a / --verify-m50f)
│   ├── VerifyM42.h / .cpp                # Stage 4.2D two-process persistent hosting, monitoring, ZeroTier & reconnection harness (--verify-m42-phase1 / --verify-m42-phase2)
│   ├── VerifyM41.h / .cpp                # Stage 4.1D real-mod classification, 4-loader server/client, CPU % & GUI harness (--verify-m41 / --verify-m41-gui)
│   ├── VerifyM40D.h / .cpp               # Stage 4.0D multi-loader dedicated server, real multiplayer & isolation harness (--verify-m40d)
│   ├── VerifyM40A.h / .cpp               # Stage 4.0A native KohikoDE system tray & no-tray fallback harness (--verify-tray / --verify-tray-notray)
│   ├── VerifyM34.h / .cpp                # Milestone 3.4 live verification harness (--verify-m34)
│   ├── VerifyM33.h / .cpp                # Milestone 3.3 live verification harness (--verify-m33)
│   ├── supervisor/                       # Headless hikoServerSupervisor executable (ZERO Qt6::Widgets / Qt6::Gui / X11)
│   │   ├── main_supervisor.cpp           # Early SIGCHLD normalization, QCoreApplication, single-instance lock, clean SIGTERM/SIGINT shutdown
│   │   └── ServerSupervisorDaemon.h/.cpp # Authenticated QLocalServer (0700 dir / 0600 sock / SO_PEERCRED UID auth), ServerProcessManager, ServerMetricsService & ServerSkinSyncService owner, live event broadcast, idle exit
│   ├── core/                             # hiko_core (ZERO Qt6::Widgets / Qt6::Gui)
│   │   ├── ServerSkinSyncService.h/.cpp  # Per-server CustomSkinAPI HTTP server (/csl/{user}.json, /csl/textures/{sha256}, /hiko/v1/extralist, token-auth PUT/DELETE /hiko/v1/skins/{user}), ownerAccountId anti-hijack lock, 2 MiB PNG validation, rate limiting, orphan texture GC
│   │   ├── BackupService.h / .cpp        # Native .hikobackup.zip engine (8 scopes, live-server save-off/save-all flush/RAII save-on, SHA-256 verification, crash recovery, retention/storage caps, downgrade guard, rollback-protected restore)
│   │   ├── LauncherUpdateService.h/.cpp  # OpenSSL EVP_PKEY Ed25519 signature verifier (production key intentionally unconfigured), HTTPS/OS/arch/downgrade checks, dual-binary atomic swap, DB pre-update snapshot, post-update health rollback, package-manager ownership respect
│   │   ├── StorageAuditService.h / .cpp  # 13-category storage usage auditor + reference-safe cache and unreferenced shared version cleanup
│   │   ├── ServerMetricsService.h / .cpp # Linux /proc CPU/RSS/uptime/threads/disk collector (PID-reuse safe), log+SLP player tracking, explicit /tick query TPS/MSPT, 1h bounded ring buffers, debounced resource warnings
│   │   ├── ServerSupervisorProtocol.*    # Versioned bounded (<=1 MiB) JSON framing, strict command allowlist, Linux SO_PEERCRED UID authentication & 0700/0600 socket helpers
│   │   ├── ServerSupervisorClient.*      # GUI-side QLocalSocket IPC client, on-demand headless supervisor spawn, reconnection state hydration, clean disconnect
│   │   ├── ZeroTierService.h / .cpp      # Non-destructive Linux ZeroTier discovery (Arch 0600 authtoken.secret handling, read-only identity.public + zt* & LAN interfaces), 16-hex validation, pkexec Join/Leave, strict bind resolution
│   │   ├── ServerModClassifier.h / .cpp  # Evidence-based server mod classifier (8 outcomes, 3 confidence levels, contradiction exposure, zero hardcoded lists) + async batched ServerModClassificationCoordinator
│   │   ├── ServerCompatibilityService.*  # Environment-aware server dependency planner, safe config recommender, existing server audit/repair, advisory client-server compatibility, 9-category startup diagnostics, journaled transactional executor & startup recovery
│   │   ├── TrayVisibilityPolicy.h        # Pure widget-free state machine for gameplay auto-hide, multi-game tracking, manual restore respect, no-tray fallback & active-op close protection
│   │   ├── ServerModels.h                # DedicatedServerRecord (Schema v11/v12 with network_mode/zerotier_* + skin_sync_*), ServerPropertiesDocument, ServerWorldInspection, ProfileModCopyCandidate, ServerConsoleLine, ServerLaunchCommand
│   │   ├── ServerRepository.h / .cpp     # SQLite dedicated_servers CRUD (Schema v12), rename without moving dir, deep duplicate, metadata-only vs delete-files removal, interrupted-install recovery
│   │   ├── ServerConfigService.h / .cpp  # Round-trip server.properties (comments + unknown keys), explicit EULA read/write, QTcpServer port check, world inspect/downgrade guard/copy/ZIP export, safe profile config listing, server mod management
│   │   ├── ServerInstallerService.*      # Official Vanilla server.jar, Fabric server launcher, Forge & NeoForge --installServer processor runner + unix_args.txt verification, rollback preserving worlds/configs
│   │   ├── ServerProcessManager.*        # Multi-server lifecycle (delegates to hikoServerSupervisor when enabled, or in-process fallback), per-server ServerSkinSyncService owner, structured @unix_args.txt launch, ZeroTier/LAN strict bind validation, Done! readiness, stdin console, graceful stop & single-PID force-kill
│   │   ├── ProcessSignalGuard.h / .cpp   # POSIX SIGCHLD normalization (SIG_IGN/SA_NOCLDWAIT/blocked -> SIG_DFL unblocked) & QProcess failure diagnostics
│   │   ├── Models.h                      # Core domain models (profiles, local content + LocalModEnvironmentMetadata, skins/SkinSource, accounts, BackgroundHostingPreferences, BackupPreferences, UpdatePreferences, tasks)
│   │   ├── SkinModelGeometry.h           # Widget-free exact Minecraft Java Edition PlayerModel geometry (32u tall) & ModelPart$Cube 6-face UV mapping
│   │   ├── LocalSkinService.h / .cpp     # Pure-zlib PNG validator, 64x32->64x64 Mojang UV converter, 9-character official default skin extraction from local/Mojang client JARs, Mojang DefaultPlayerSkin UUID hash, atomic skins/ storage, local & multiplayer CustomSkinLoader sync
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
│   │   ├── DataPaths.h / .cpp            # Isolated XDG layout including runtimeDir() (0700), supervisorSocketPath(), supervisorLockPath(), serversDir(), backupsDir(), updatesDir(), sharedVersionServerJarPath(), skinsDir(), modpackStagingDir(), contentJournalsDir()
│   │   ├── Database.h / .cpp             # Versioned SQLite engine (schema v12), WAL, PRAGMA quick_check, additive v1->v12 migrations
│   │   └── AppState.h / .cpp             # Reactive central state coordinator (clients + servers + supervisor auto-reconnect + metrics + ZeroTier + multiplayer skin sync + backups + update recovery + startup journal recovery + UI tray suspension)
│   ├── theme/                            # Dark (default), Light, System themes + QSS
│   ├── widgets/                          # TrayManager (native QSystemTrayIcon), ServerResourceGraphWidget (native QPainter CPU/RSS/TPS/MSPT charts), SkinPreviewWidget, IconFactory, ProfileMediaManager, Badge, LogViewerWidget, etc.
│   ├── dialogs/                          # CreateServerWizard, ServerCompatibilityDialog, ClientServerCompatDialog, ServerNetworkDialogs (ServerInvitationDialog + ConnectToServerDialog), AccountSkinDialog, MissingDependenciesDialog, DependencyDialog, ContentUpdateDialog, etc.
│   ├── pages/                            # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage with lazy 15-category sub-pages)
│   └── mainwindow/                       # 4-tab sidebar (lazy secondary tab instantiation) + persistent bottom launch panel + native tray lifecycle + persistent server exit prompt wiring
└── tests/
    └── test_models.cpp                   # 165-suite automated test suite + 180-file & 50/100/250/500-mod benchmarks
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

## 9. Real-Time Server Resource Monitoring (`ServerMetricsService`, `ServerResourceGraphWidget`, `v0.4.2`)

- **Widget-Free Linux `/proc` Collector (`ServerMetricsService` in `hiko_core`):**
  - Samples real Linux process metrics at `1 Hz` while servers are running (`0` sampling overhead when no servers are running) using `/proc/<pid>/stat`, `/proc/<pid>/status`, `/proc/stat`, `/proc/meminfo`, and `QStorageInfo` on the server directory.
  - **PID-Reuse Safety:** Records the kernel process `startTimeTicks` (field 22 of `/proc/<pid>/stat`) on process attachment and validates it on every tick so a recycled OS PID can never silently contaminate a stopped server's metrics.
  - **Child Process Aggregation:** Traverses `/proc/<pid>/task/*/children` (bounded) so helper subprocesses spawned by a server are accounted for in CPU and RSS totals.
  - **Exact Metric Definitions (Never Conflated):**
    - **Process Core CPU %:** `Δ(utime + stime + child_cpu) / Δ(wall_ticks) × 100%`, where `100%` represents one fully occupied logical CPU core (up to `400%` on a 4-thread CPU like AMD Ryzen 3 3200G).
    - **Host Total CPU %:** `Process Core CPU % / logicalCoreCount` (clamped `0..100%`), representing the fraction of total machine compute capacity.
    - **Process RSS (MiB):** OS Resident Set Size (`VmRSS` from `/proc/<pid>/status`), explicitly labeled as process memory and **never** presented as live JVM heap consumption.
    - **Configured `-Xms` / `-Xmx` (MiB):** Configured JVM heap bounds shown as a reference line on the RSS chart (explicitly noting that `-Xmx` is a configured ceiling, not proof of live heap usage).
    - **Live JVM Heap:** Marked unavailable unless an explicit instrumentation interface exists (hikoLauncher never silently enables public JMX or RCON).
  - **Server Performance & Player Tracking:**
    - Tracks player joins/leaves and `max-players` non-intrusively from server stdout logs supplemented by local Minecraft Server List Ping (SLP) status probes against the bound local/ZeroTier address.
    - Supports explicit user-initiated **`Sample TPS/MSPT (/tick query)`** (`Minecraft 1.20.3+` Vanilla/Fabric/Forge/NeoForge) without periodic console spam; whenever TPS/MSPT has not been legitimately measured, both KPI cards and graphs display **`Unavailable`** honestly rather than fabricated values.
  - **Bounded Memory & Zero Hidden Repaints:**
    - Retains strictly bounded 1-hour (`3,600`-sample) circular ring buffers per server (viewable at `1m`, `5m`, `15m`, and `1h` intervals).
    - Evaluates debounced resource warnings (sustained CPU saturation, low system available RAM, excessive heap allocation, low TPS / high MSPT when actually measured, low disk space, and simultaneous client + server RAM pressure) without ever auto-killing a server or auto-mutating JVM flags.
    - `ServerResourceGraphWidget` uses lightweight native `QPainter` rendering (zero Qt WebEngine or charting frameworks) and skips all repaints when hidden, minimized, or when another page/tab is active (`0` hidden repaints verified over `2.5 s`).

---

## 10. Persistent Background Hosting & Supervisor Architecture (`hikoServerSupervisor`, `v0.4.2`)

### Architectural Decision & Alternatives Considered
- **Chosen Architecture:** A dedicated, lightweight, headless C++20 native executable (**`hikoServerSupervisor`**) reusing `hiko_core` (`Qt6::Core + Qt6::Sql + Qt6::Network`; zero `Qt6::Widgets`, zero `Qt6::Gui`, zero `X11`) paired with an authenticated per-`dataDir` local Unix-domain socket.
- **Alternatives Considered & Rejected:**
  - *`systemd --user` transient/persistent units:* Fragile across non-systemd or minimal X11 sessions, complicates `--data-dir` isolation for testing, and requires silently enabling `loginctl enable-linger` (which alters OS session policy without consent).
  - *Detached shell scripts / `nohup` / `screen` / `tmux`:* Brittle process lifecycle tracking, poor stdout/stdin multiplexing, zombie/orphan hazards, and weak access control.
  - *Containers (Docker/Podman):* Heavy runtime overhead unacceptable on a 16 GB desktop hosting client + server simultaneously.
  - *Keeping the GUI process alive hidden in tray:* Not true persistent hosting — exiting the GUI still terminates servers and retains `~95 MB` of Qt Widgets/X11 memory instead of `~26 MB` headless.

### Process Ownership, Security & IPC Protocol (`ServerSupervisorProtocol`)
- **Single-Supervisor Lock:** Acquires an exclusive `QLockFile` (`<dataRoot>/runtime/supervisor.lock`) per data directory so only one supervisor owns dedicated servers for a given data root; simultaneous GUI + supervisor ownership is prevented by `ServerProcessManager` delegation.
- **Early `SIGCHLD` Normalization:** `src/supervisor/main_supervisor.cpp` invokes `ProcessSignalGuard::normalizeSigchldForChildProcesses()` before `QCoreApplication` initialization so Qt's `QProcess` child reaping works reliably with zero zombie processes and zero competing handlers.
- **Authenticated Local Unix-Domain Socket:**
  - Runtime directory created strictly with `0700` permissions; Unix socket (`<dataRoot>/runtime/supervisor.sock`) set to `0600`.
  - Every incoming client connection is authenticated using Linux **`SO_PEERCRED`** (`getsockopt(fd, SOL_SOCKET, SO_PEERCRED, ...)`), immediately rejecting any peer whose `cred.uid != geteuid()`.
  - Framed binary length-prefixed JSON protocol (`v1`), capped at `≤1 MiB` per frame, with a strict command allowlist (`hello`, `list_servers`, `start_server`, `stop_server`, `restart_server`, `force_stop_server`, `send_command`, `request_tps_sample`, `get_logs`, `get_metrics_history`, `shutdown_if_idle`) — zero arbitrary shell execution or public network listener.
- **Launcher Exit, Client Survival & Reconnection:**
  - Closing `hikoLauncher` with active servers presents explicit choices (**Keep Servers Running & Exit**, **Stop Servers & Exit**, **Cancel**), configurable in **Settings → Local Servers**.
  - On **Keep Servers Running & Exit**, `hikoLauncher` disconnects cleanly from the Unix socket without stopping servers and detaches any running Minecraft client (`MinecraftLauncherService::detachRunningGameForGuiExit()`) so active multiplayer sessions stay connected across GUI exit.
  - On relaunch, `AppState` discovers the live socket, reconnects securely, hydrates active server states, PIDs, `startTimeTicks`, advancing uptime, bounded recent console logs, bounded 1-hour metric history, and running-server modification locks.
  - **Explicit OS Session Scope:** Servers survive complete `hikoLauncher` GUI exit within the current Linux user session; logging out of the desktop session or rebooting terminates user-session processes (hikoLauncher never silently installs OS autostart or enables systemd lingering).

---

## 11. Optional ZeroTier Integration & Safe Server Networking (`ZeroTierService`, Schema v10, `v0.4.2`)

- **Strictly Optional & Non-Destructive Discovery (`ZeroTierService` in `hiko_core`):**
  - Localhost (`127.0.0.1`) and LAN hosting work identically when ZeroTier is absent or unused.
  - Inspects `/usr/bin/zerotier-cli`, `/usr/bin/zerotier-one`, systemd service state, `0644 /var/lib/zerotier-one/identity.public` (read-only Node ID), and live `QNetworkInterface` `zt*` / LAN interfaces **without ever modifying existing network memberships, weakening `/var/lib/zerotier-one/authtoken.secret` (`0600 zerotier-one:zerotier-one`) permissions, reading `authtoken.secret`, or running `sudo` automatically**.
  - When unprivileged `zerotier-cli` returns permission denied (standard Arch Linux hardening), `ZeroTierService` honestly classifies `Running (CLI Requires Elevation)`, surfaces discovered `zt*` interfaces/IPs read-only, explains the permission model clearly in **Settings → Network & ZeroTier**, and requires explicit user confirmation before invoking `pkexec zerotier-cli join|leave <16-hex-id>` (or instructs the user how to run it in a terminal).
  - Network creation and member authorization remain exclusively on official **ZeroTier Central** (`https://my.zerotier.com`) — hikoLauncher never requests ZeroTier Central API tokens or credentials.
- **Additive SQLite Schema Migration (`v9 → v10`) & Strict Bind Validation:**
  - Adds `network_mode` (`localhost` | `lan` | `zerotier` | `manual`, defaulting to `localhost`), `zerotier_network_id`, and `zerotier_interface` to `dedicated_servers`.
  - Pre-launch bind validation resolves the configured interface IP and **refuses to start with a clear error rather than silently falling back to `0.0.0.0`** if a configured ZeroTier or LAN IP disappears.
  - Hosting beyond `127.0.0.1` with `online-mode=false` triggers explicit security warnings explaining offline authentication exposure.
- **Secret-Free Invitations & Advisory Quick Play (`ServerNetworkDialogs`):**
  - `ServerInvitationDialog` (`Share...`) generates a clean, copyable invitation (server name, MC version, loader, network mode, IP:port, ZeroTier Network ID if applicable, auth mode notice, mod summary) strictly omitting any tokens, `authtoken.secret`, host paths, or credentials.
  - `ConnectToServerDialog` (`Connect`) lets the player choose a client profile, reviews advisory client-server mod compatibility, and launches directly via `--quickPlayMultiplayer` (Minecraft `1.20+`) or copies the address cleanly.

---

## 12. Multiplayer Local Account Skin Synchronization (`ServerSkinSyncService`, Schema v11, `v0.5.0`)

- **Why Local-Only Skins Were Invisible to Other Players & Why Unmodified Vanilla Clients Cannot Render Arbitrary Private Offline PNGs:**
  - Previously, `LocalSkinService` wrote only the launching account's PNG to that profile's local `CustomSkinLoader/LocalSkin/` directory; other players had no access to it.
  - Unmodified Vanilla Minecraft Java Edition clients verify Mojang RSA signatures (`yggdrasil_session_pubkey.der`) and enforce `*.minecraft.net` texture hostnames inside `authlib`. Making an arbitrary private PNG visible to an unmodified Vanilla client requires uploading the user's PNG to a public third-party Mojang signing relay (such as MineSkin), which breaks offline LAN/ZeroTier privacy and violates the requirement not to upload personal skins to external services without consent or impersonate Mojang authentication. hikoLauncher documents this limitation honestly rather than faking signatures or silently converting Vanilla profiles.
- **Chosen Private Offline-Capable Architecture (`ServerSkinSyncService` inside `hiko_core` & `hikoServerSupervisor`):**
  - Additive SQLite **Schema v10 → v11** adds `skin_sync_enabled`, `skin_sync_port` (default `serverPort + 226`, e.g., `25791`), and per-server random hex `skin_sync_token` to `dedicated_servers`.
  - When enabled on a managed server, `ServerProcessManager` (running inside headless **`hikoServerSupervisor`** so skin sync survives complete GUI exit and server restarts) binds a lightweight HTTP server strictly to the server's configured network bind address (Localhost / LAN / ZeroTier — never exposed publicly by default):
    - `GET /csl/{USERNAME}.json` — exact **CustomSkinLoader `CustomSkinAPI`** JSON returning `username`, `skin` (`default` or `slim`), and content-addressed SHA-256 texture hash (ensuring automatic client cache invalidation whenever a skin updates).
    - `GET /csl/textures/{SHA256}` — serves validated `64×64` PNG bytes with immutable cache headers.
    - `GET /hiko/v1/extralist` — returns a secret-free CustomSkinLoader `ExtraList` JSON snippet so external launchers running CustomSkinLoader (e.g., Prism Launcher) can also see hikoLauncher players' skins without needing any token.
    - `GET /hiko/v1/health` — minimal status endpoint.
    - `PUT` / `DELETE /hiko/v1/skins/{USERNAME}` — constant-time bearer-token authenticated upload/removal endpoints enforcing bounded `2 MiB` PNG validation (`LocalSkinService::validateAndNormalizePng`), Classic/Slim model validation, `ownerAccountId` anti-hijack locking (`403 Forbidden` if another account attempts to overwrite an existing player's skin), per-IP rate limiting, strict path-traversal rejection, orphan texture garbage collection, and persistent disk storage under `<serverRoot>/skin_sync/`.
  - `LocalSkinService::prepareProfileLaunchSkins(..., multiplayerSkinSyncRootUrl)` automatically writes CustomSkinLoader's loadlist placing the server's `CustomSkinAPI` endpoint ahead of `LocalSkin` for supported Fabric (`26.3`, `1.21.1`), Forge (`1.20.1`), and NeoForge (`1.21.1`) profiles, while keeping `LocalSkin` intact for singleplayer and external servers. `AppState::syncAccountSkinToRunningServers()` publishes skin updates immediately to running servers owned by the user.

---

## 13. Native Backup & Recovery System (`BackupService`, Schema v12, `v0.5.0`)

- **Additive SQLite Schema (`v11 → v12`):** Adds the `backups` metadata table (`id`, `name`, `scope`, `target_id`, `target_name`, `archive_path`, `sha256`, `size_bytes`, `file_count`, `mc_version`, `loader_type`, `consistent_live`, `notes`, `created_at`) plus `BackupPreferences` and `UpdatePreferences` in settings.
- **Verified `.hikobackup.zip` Format & 8 Scopes:** Supports Singleplayer World, Client Profile, Dedicated Server (Full / World-Only), Skins & Accounts metadata, Presets, Launcher Settings, SQLite Database Snapshot (WAL-safe `VACUUM INTO` / consistent copy), and Full User-Data Backup.
- **Explicit Exclusions:** Never backs up shared downloaded Minecraft/loader/Java binaries (`shared/`, `runtime/`, `cache/`) and strictly excludes credentials, OAuth tokens, CurseForge API keys, ZeroTier `authtoken.secret`, and supervisor IPC tokens.
- **Live Dedicated Server Consistency (`save-off` → `save-all flush` → RAII `save-on`):** When backing up a running server, `BackupService` issues `save-off` and `save-all flush` via `ServerProcessManager` / `hikoServerSupervisor`, waits for the flush confirmation, streams files into a staged archive with disk-space & cancellation checks, computes SHA-256 + `manifest.json`, and guarantees `save-on` runs via an RAII scope guard even on failure or cancellation.
- **Crash Recovery, Retention & Rollback-Protected Restoration:** Recovers abandoned staging files on startup (`AppState`), enforces configurable retention count and total storage caps, checks unsafe Minecraft world version downgrades via `level.dat` NBT inspection, defaults to non-destructive restore into a new copy/name, and wraps explicit overwrite restores in an automatic pre-restore safety snapshot with full rollback on error.

---

## 14. Secure Automatic Launcher Updates (`LauncherUpdateService`, `v0.5.0`)

- **OpenSSL Ed25519 Signature Verification:** Uses `OpenSSL::Crypto` (`EVP_PKEY_ED25519` / `EVP_DigestVerify`) to verify detached Ed25519 signatures over release manifest JSON and SHA-256 artifact digests. The production public key constant is **intentionally left unconfigured** in source until official release signing infrastructure is provisioned (no production private key ever touches the repository); isolated ephemeral Ed25519 test keypairs verify valid, tampered, wrong-key, downgrade, wrong-OS/arch, and HTTP-rejected cases in Suites 161–162.
- **Strict Enforcement & Dual-Binary Atomic Swap:** Rejects non-HTTPS release URLs (except explicit loopback test harnesses), version downgrades, mismatched OS/CPU architectures, and corrupted downloads; creates a pre-update SQLite database snapshot; atomically replaces **both** `hikoLauncher` and `hikoServerSupervisor` with backup `.old` binaries; defers installation while any Minecraft client or dedicated server is running; detects package-manager ownership (`/usr/bin`, AppImage read-only squashfs, Flatpak `/app`) and disables self-overwrite cleanly in favor of the OS package manager; and confirms post-update health on next launch with automatic rollback recovery if a new binary fails to start.

---

## 15. Measured Performance Optimization & Reference-Safe Storage Audit (`StorageAuditService`, `v0.5.0`)

- **Lazy UI Construction:** `MainWindow` constructs `HomePlayPage` immediately on startup and defers `ContentBrowserPage`, `LocalServersPage`, and `SettingsPage` instantiation until first navigation (while keeping reactive background `AppState` supervision active). `SettingsPage` lazily builds each of its 15 category sub-pages on demand, eliminating synchronous startup ZeroTier subprocess probes and unnecessary widget allocation. Measured cold startup improved **`MainWindow` construction 4.1× (`385 ms → 94 ms`)**, **`FirstShowTotal` 2.4× (`510 ms → 213 ms`)**, and **initial `VmRSS` by `-21.3%` (`89,628 KB → 70,524 KB`)**.
- **13-Category Storage Audit & Reference-Safe Cleanup (`StorageAuditService`):** Audits Profiles, Local Servers, Shared Versions, Libraries & Assets, Managed Java Runtimes, Skins, Backups, Modpacks/Presets, Provider/Download/Media Caches, Logs, Staging/Journals, Updates, and SQLite DB. Computes active version references across all profiles and dedicated servers before pruning any unreferenced shared Minecraft version JARs; blocks cleanup targets locked by running games or servers.

---

## 16. Linux Packaging & Distribution (`packaging/`, `v0.5.0`)

- **Portable & Installed Binary Discovery:** `ServerSupervisorClient` resolves `hikoServerSupervisor` next to `hikoLauncher` (supporting local builds, AppImage `$APPDIR/usr/bin`, Arch `/usr/bin`, and Flatpak `/app/bin`) with zero hardcoded personal paths.
- **Targets Shipped:**
  - **x86_64 AppImage** (`packaging/appimage/build-appimage.sh`) bundling `hikoLauncher`, `hikoServerSupervisor`, Qt 6 plugins/libraries, `.desktop`, `metainfo.xml`, and PNG `.DirIcon` (built & live-verified via `APPIMAGE_EXTRACT_AND_RUN=1`).
  - **Arch Linux `PKGBUILD`** (`packaging/arch/PKGBUILD`) installing both executables, `.desktop`, `metainfo.xml`, scalable SVG icon, and `LICENSE` (built locally via `makepkg` & live-verified from extracted `.pkg.tar.zst`).
  - **AppStream Metadata** (`packaging/linux/org.hikolauncher.hikoLauncher.metainfo.xml`).
  - **Least-Privilege Flatpak Manifest** (`packaging/flatpak/org.hikolauncher.hikoLauncher.yml` + `packaging/flatpak/README.md`) transparently documenting sandbox limits (e.g., host `zerotier-cli` / `pkexec` elevation and external `~/.minecraft` access).

---

## 17. Upstream Technical References & Attribution

Official **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only, with MultiMC Apache-2.0 heritage) commits `5c7ad67daa624687dc9a2e798f498af0082216fb`, `19b7e82232d4993633a6075bd77506efec4cf298`, and `da6a4bb22b831e35ef7290f608e6a38c40039c4c` were studied in read-only checkouts (removed after study). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`. Optional in-game local and multiplayer skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) using its standard `CustomSkinAPI` and `LocalSkin` protocols.

---

## 18. Post-5.0 Roadmap

- **Future Milestones:** Microsoft OAuth device-code authentication, player management UI (`ops.json`/`whitelist.json`/`banned-players.json`), remote second-peer ZeroTier WAN testing, production Ed25519 release signing key provisioning, Flatpak runtime build verification (`flatpak-builder` + `org.kde.Sdk`), and CurseForge live API verification once personal API access is configured.
