# hikoLauncher — Architecture Document

## 1. Current Architecture Overview (`v0.3.4`, Milestone 3.4)

`hikoLauncher` separates all non-UI business logic, persistence, networking, archive inspection, dependency solving, modpack/preset engines, process launching, and skin geometry/management into a strictly widget-free **`hiko_core`** static library (`Qt6::Core + Qt6::Sql + Qt6::Network + zlib + minizip`; **zero `Qt6::Widgets` and zero `Qt6::Gui`**), consumed by a native **Qt 6 Widgets** frontend (`hikoLauncher`) with **4 permanent top-level tabs**, **zero web views**, and **zero AI heuristics**.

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
│   ├── VerifyM34.h / .cpp                # Milestone 3.4 live verification harness (--verify-m34)
│   ├── VerifyM33.h / .cpp                # Milestone 3.3 live verification harness (--verify-m33)
│   ├── core/                             # hiko_core (ZERO Qt6::Widgets / Qt6::Gui)
│   │   ├── ProcessSignalGuard.h / .cpp   # POSIX SIGCHLD normalization (SIG_IGN/SA_NOCLDWAIT/blocked -> SIG_DFL unblocked) & QProcess failure diagnostics
│   │   ├── Models.h                      # Core domain models (profiles, local content, skins/SkinSource, accounts, tasks)
│   │   ├── SkinModelGeometry.h           # Widget-free exact Minecraft Java Edition PlayerModel geometry (32u tall) & ModelPart$Cube 6-face UV mapping
│   │   ├── LocalSkinService.h / .cpp     # Pure-zlib PNG validator, 64x32->64x64 Mojang UV converter, 9-character official default skin extraction from local/Mojang client JARs, Mojang DefaultPlayerSkin UUID hash, atomic skins/ storage, CustomSkinLoader sync
│   │   ├── ContentArchiveReader.h / .cpp # Bounded minizip ZIP reader/writer + in-memory nested ZIP reader (unzOpen2_64) + zlib GZip + Minecraft level.dat NBT parser
│   │   ├── ContentMetadataParser.h/.cpp  # Local Fabric/Forge/NeoForge/mcmod.info/pack.mcmeta parser (parserVersion=2), nested jars/jarjar, Fabric provides, built-in loader libs, MC 26.x constraints
│   │   ├── DependencyModels.h            # ReleaseChannelFlag/Mask, ContentPinRecord, NormalizedDependencyEdge, PlannedContentAction, DependencyConflict, DependentModWarning
│   │   ├── DependencyResolver.h / .cpp   # Pure deterministic backtracking solver + SemVer/Maven/26.x/MC-prefixed constraint matcher + async BFS DependencyResolutionCoordinator
│   │   ├── MissingDependencyService.*    # Profile-wide & per-mod missing dependency analyzer, authoritative 3-tier provider identity resolver, and MissingDependencyCoordinator delegating to DependencyResolver
│   │   ├── ContentTransactionService.*   # Staged, QSaveFile-journaled multi-file install/update engine with EnableDisabledDependency, backup-before-replace, .disabled preservation, rollback & crash recovery
│   │   ├── ContentUpdateService.h / .cpp # Compatible update evaluator, SQLite content_pins & content_update_cache, individual & bulk Update All graph builder
│   │   ├── ModpackModels.h / ModpackManifestParser.* / ModpackService.*  # .mrpack, CurseForge .zip, .hikoprofile.zip install/export, staging cleanup & journaled rollback
│   │   ├── PresetModels.h / PresetService.* / PresetApplicationCoordinator.*  # Persistent reusable presets, .hikopreset.zip, cross-version/cross-loader application
│   │   ├── ContentProviderModels.h / ContentProvider.* / ProviderCache.* / RemoteMediaCache.*
│   │   ├── ModrinthProvider.* / CurseForgeProvider.* / RepoDirectProvider.* / ContentInstallService.* / ContentBrowserManager.*
│   │   ├── InstalledContentService.*     # Unified async QThreadPool scanner, SQLite metadata cache, QFileSystemWatcher, live running-profile lock
│   │   ├── DownloadManager.h / .cpp      # Bounded-concurrency async downloader (streaming SHA-1 + SHA-512, custom headers, safe destructor cleanup)
│   │   ├── MinecraftVersionService / LoaderMetadataService / ForgeInstallerProcessor / MinecraftLaunchBuilder / MinecraftLauncherService
│   │   ├── JavaRuntimeService / JavaInstallerService / ArchiveExtractor / ProfileRepository / AccountRepository / LaunchConfig / DirectoryOpener
│   │   ├── DataPaths.h / .cpp            # Isolated XDG layout including skinsDir(), defaultSkinsDir(), modpackStagingDir(), contentStagingDir(), contentJournalsDir()
│   │   ├── Database.h / .cpp             # Versioned SQLite engine (schema v8), WAL, PRAGMA quick_check, additive v1->v8 migrations
│   │   └── AppState.h / .cpp             # Reactive central state coordinator
│   ├── theme/                            # Dark (default), Light, System themes + QSS
│   ├── widgets/                          # SkinPreviewWidget (pure-C++20 perspective-correct Z-buffered 3D Minecraft renderer + head avatar extractor), IconFactory, ProfileMediaManager, Badge, LogViewerWidget, etc.
│   ├── dialogs/                          # AccountSkinDialog, MissingDependenciesDialog, DependencyDialog, ContentUpdateDialog, ContentDetailDialog, ModpackInstallDialog, ProfileExportDialog, TemplateEditorDialog, ApplyTemplatePreviewDialog, InstanceVersionEditorDialog, etc.
│   ├── pages/                            # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage)
│   └── mainwindow/                       # 4-tab sidebar + persistent bottom launch panel (with authentic default/custom active account skin avatar)
└── tests/
    └── test_models.cpp                   # 107-suite automated test suite + 180-file performance benchmark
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

## 6. Upstream Technical References & Attribution

Official **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only, with MultiMC Apache-2.0 heritage) commits `5c7ad67daa624687dc9a2e798f498af0082216fb`, `19b7e82232d4993633a6075bd77506efec4cf298`, and `da6a4bb22b831e35ef7290f608e6a38c40039c4c` were studied in read-only checkouts (removed after study). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`. Optional in-game local skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only).

---

## 7. Next Milestone (Milestone 4.0)

- **Milestone 4.0 — Local Dedicated Minecraft Server Management:** Real `QProcess` server lifecycle, server-only CPU/RAM telemetry, console/RCON/log viewing, server profile/mod synchronization, and backup archiving.
- **Future:** Microsoft OAuth authentication and CurseForge live API verification once official API access is granted.
