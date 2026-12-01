# hikoLauncher — Architecture Document

## 1. Current Milestone 2.4 Architecture (Real Installed Content Management — `v0.2.4`)

Milestone 2.4 replaces all mock installed-content lists with a unified, widget-free `hiko_core` **Installed Content Management** architecture (`ContentArchiveReader`, `ContentMetadataParser`, `InstalledContentService`, and SQLite schema v3 `content_metadata_cache`) shared by **Browse**, the **Profile Editor**, and **Home** — while keeping `hiko_core` strictly free of `Qt6::Widgets` and `Qt6::Gui`.

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                    # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg      # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                         # Entry point, --data-dir, --verify-content, --verify-vanilla/fabric/forge/neoforge
│   ├── core/                            # hiko_core (Qt6::Core + Qt6::Sql + Qt6::Network + zlib + minizip; ZERO Qt6::Widgets)
│   │   ├── Models.h                     # Domain models incl. InstalledContentItem, InstalledWorldItem, ProfileContentSnapshot, LocalCompatStatus, DeclaredDependency, ContentCopyPreview/Result
│   │   ├── BackendBoundary.h            # Service contracts for future providers / dependency resolution / local servers
│   │   ├── DataPaths.h / .cpp           # Isolated XDG layout + contentIconsCacheDir() + path/filename safety validators
│   │   ├── DirectoryOpener.h / .cpp     # KohikoDE-safe centralized Linux directory opener (XDG MIME + PCManFM + xdg-open)
│   │   ├── Database.h / .cpp            # Versioned SQLite engine (schema v3), WAL, quick_check, additive v1->v2->v3 migrations
│   │   ├── ContentArchiveReader.h/.cpp  # Bounded in-process minizip ZIP reader/writer + zlib GZip + Big-Endian Minecraft level.dat NBT parser (zero subprocesses, zero code exec)
│   │   ├── ContentMetadataParser.h/.cpp # Fabric/Forge/NeoForge/mcmod.info/FMLModType mod metadata parser, ${file.jarVersion} expansion, pack.mcmeta + JSON text components, SemVer & Maven range evaluators, conservative compatibility analyzer
│   │   ├── InstalledContentService.*    # Unified async QThreadPool scanner, SQLite v3 cache, debounced QFileSystemWatcher, running-profile lock, reversible .jar/.jar.disabled toggle, safe import/remove/cross-profile copy, worlds & world-specific datapacks
│   │   ├── AccountRepository.h / .cpp   # Persistent local offline accounts
│   │   ├── MinecraftVersionService.*    # Async Mojang version_manifest_v2 + per-version javaVersion caching + loader-aware Java constraints
│   │   ├── MinecraftMetadata.h / .cpp   # Mojang per-version JSON + LoaderOverlayMetadata parser + component merger
│   │   ├── LoaderMetadataService.*      # Unified async cached/offline metadata service for Fabric, Forge, NeoForge
│   │   ├── ForgeInstallerProcessor.*    # Shared modern spec>=1 Forge & NeoForge client processor engine
│   │   ├── DownloadManager.h / .cpp     # Reusable bounded-concurrency async downloader
│   │   ├── ArchiveExtractor.h / .cpp    # Safe native JAR extraction + legacy virtual/resources asset reconstruction
│   │   ├── MinecraftLaunchBuilder.*     # RFC 4122 UUIDv3 offline identity, launch args, BootstrapLauncher classpath handling
│   │   ├── MinecraftLauncherService.*   # End-to-end Vanilla/Fabric/Forge/NeoForge install, verify/repair, QProcess launch/stop, logs, crash diagnostics
│   │   ├── JavaRuntimeService.h / .cpp  # Non-blocking Linux Java discovery, probing, compatibility selection
│   │   ├── JavaInstallerService.*       # Verified Eclipse Adoptium Temurin API v3 downloader
│   │   ├── LaunchConfig.h / .cpp        # Memory recommendations/validation, structured JVM arg tokenizer, effective launch config resolver
│   │   ├── ProfileRepository.h / .cpp   # Persistent unified profile CRUD & isolated game directories
│   │   ├── MockData.h / .cpp            # Remaining preview catalog, presets, servers, backups + read-only Linux probes
│   │   └── AppState.h / .cpp            # Reactive central state wiring InstalledContentService, ProfileRepository, LauncherService, etc.
│   ├── theme/                           # Dark (default), Light, System themes + QSS
│   ├── widgets/                         # IconFactory (with extracted mod/pack/world icon rendering), ProfileMediaManager, Badge, LogViewerWidget, etc.
│   ├── dialogs/                         # InstanceVersionEditorDialog (real content tabs), CopyContentDialog (cross-profile/world copy with warnings & conflicts), CreateInstanceDialog, JavaInstallDialog, etc.
│   ├── pages/                           # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage)
│   └── mainwindow/                      # 4-tab sidebar + persistent bottom launch panel
└── tests/
    └── test_models.cpp                  # 44-suite automated test suite + 180-file performance benchmark
```

---

## 2. Unified Installed Content Architecture (`InstalledContentService`)

1. **Filesystem is Authoritative; SQLite v3 is a Persistent Cache & Provider Metadata Store:**
   - Every profile owns an isolated mutable game directory `<dataRoot>/profiles/<uuid>/game/` containing `mods/`, `resourcepacks/`, `shaderpacks/`, `texturepacks/`, `saves/`, and world-specific `saves/<world>/datapacks/`.
   - Scanning runs asynchronously on `QThreadPool` (with a synchronous helper for deterministic tests and immediate refreshes). SQLite connections are never accessed across threads: cached rows are snapshotted on the UI thread, matched by `(file_size, mtime_ms)` in the worker, and saved transactionally back to `content_metadata_cache` when scanning completes.
   - `QFileSystemWatcher` watches the active Home profile, active Browse destination profile, and any open Profile Editor profile with a 250 ms debounce timer so manual file drops from PCManFM or external tools appear live automatically, backed by a manual `Refresh` button.
2. **Bounded, Zero-Execution Local Metadata Parsing (`ContentArchiveReader` & `ContentMetadataParser`):**
   - Links native `zlib` (`1.4`) and `minizip` (`1.4`) directly into `hiko_core` — scanning 180 archives (150 mods + 20 resource packs + 10 shaders) completes in **~16 ms cold / ~14 ms warm**.
   - **Mods:** Single-pass archive inspection reading `fabric.mod.json`, `META-INF/neoforge.mods.toml`, `META-INF/mods.toml`, `META-INF/MANIFEST.MF` (expanding `${file.jarVersion}` from `Implementation-Version` and detecting `FMLModType` library-only JARs), `mcmod.info`, `quilt.mod.json`, and `META-INF/jarjar/metadata.json`. Supports multiple `[[mods]]` blocks, Fabric `icon` size-maps, and bounded icon extraction cached into `<dataRoot>/cache/content_icons/` (verified via image magic bytes so `hiko_core` remains widget/GUI-free).
   - **Resource Packs & Data Packs:** Supports both `.zip` archives and directories; parses `pack.mcmeta` (`pack_format`, `supported_formats` int/array/object, `min_format`/`max_format`, plain and raw JSON text component `description` stripping `§` codes) and extracts/displays `pack.png`.
   - **Shader Packs:** Discovers `.zip` and folder shader packs in `shaderpacks/`, checks for `shaders/`, and explicitly notes that shader rendering requires Iris/Oculus and in-game selection.
   - **Worlds (`saves/`) & World-Specific Data Packs (`<world>/datapacks/`):** Bounded GZip + Big-Endian Minecraft NBT reader parses `level.dat` (`LevelName`, `LastPlayed`, `GameType`, `hardcore`, `DataVersion`, `Version.Name`, `RandomSeed`/`WorldGenSettings.seed`, and read-only `DataPacks.Enabled`/`Disabled`). `renameWorldFolder` renames only the save directory without mutating `level.dat`; data pack operations never rewrite `level.dat`.
3. **Conservative Local Compatibility Analysis:**
   - Strictly distinguishes **Forge** vs **NeoForge** vs **Fabric** vs **Vanilla**, evaluates Fabric SemVer (`~`, `^`, `>=`, `<=`, `x`, `||`) and Forge/NeoForge Maven (`[min,max)`, `[exact]`, multi-intervals) ranges, detects duplicate enabled mod IDs, distinguishes **Missing Dependency** from **Disabled Dependency**, and treats metadata-less/library JARs as **Unknown Compatibility** (never false-flagging them as incompatible).
4. **Safety Guards:**
   - **Running-Profile Lock:** All mutating content actions refuse cleanly while `MinecraftLauncherService::isRunningGame()` is active for that profile.
   - **Reversible Toggle & Collision Safety:** Disabling renames `<file>.jar` ↔ `<file>.jar.disabled` and refuses if the target filename already exists.
   - **Archive & Path Containment:** Rejects `..`, absolute paths, Windows drive letters, POSIX symlink entries inside ZIPs, filesystem symlinks, excessive file counts, and uncompressed payload caps (zip-bomb defense).

---

## 3. SQLite Schema v3 & Future Online Provider Integration Readiness

Additive transactional migration `v2 -> v3` creates `content_metadata_cache`:

```sql
CREATE TABLE IF NOT EXISTS content_metadata_cache (
    profile_id TEXT NOT NULL,
    content_type INTEGER NOT NULL,
    relative_path TEXT NOT NULL,
    file_size INTEGER NOT NULL DEFAULT 0,
    mtime_ms INTEGER NOT NULL DEFAULT 0,
    sha1 TEXT NOT NULL DEFAULT '',
    sha512 TEXT NOT NULL DEFAULT '',
    metadata_json TEXT NOT NULL DEFAULT '{}',
    icon_cache_path TEXT NOT NULL DEFAULT '',
    provider_id TEXT NOT NULL DEFAULT '',
    project_id TEXT NOT NULL DEFAULT '',
    version_id TEXT NOT NULL DEFAULT '',
    source_url TEXT NOT NULL DEFAULT '',
    updated_at TEXT NOT NULL,
    PRIMARY KEY (profile_id, content_type, relative_path)
);
```

### How Future Online Providers (Modrinth, CurseForge, GitHub) Will Connect:
1. **Hash-Based Identification:** `InstalledContentService` already computes and caches `sha1` and `sha512` fingerprints (matching Modrinth's `/v2/version_files` SHA-512/SHA-1 batch lookup API).
2. **Provider Attribution Without Rewriting Storage:** When a future provider installs a file (or identifies an existing local file via hash lookup), it populates `provider_id`, `project_id`, `version_id`, and `source_url` in `content_metadata_cache` (local files leave these columns empty and are never fabricated).
3. **Zero UI Redesign Required:** The Browse left catalog, Browse right Installed Content panel (`Check Updates`, `Update All`), and Profile Editor already read from `InstalledContentService` and preserve the exact compatibility/profile-lock UX ready for live downloads and updates in Milestone 3.0.

---

## 4. Prism Launcher Technical Reference & Attribution

Official Prism Launcher (`https://github.com/PrismLauncher/PrismLauncher`) commits **`5c7ad67daa624687dc9a2e798f498af0082216fb`** (Milestones 2.2–2.3) and **`19b7e82232d4993633a6075bd77506efec4cf298`** (Milestone 2.4) (GPL-3.0-only / MultiMC Apache-2.0 heritage) were studied in a separate read-only checkout (removed after verification). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`.

- **Studied Patterns Adapted in Milestone 2.4:**
  - `launcher/minecraft/mod/tasks/LocalModParseTask.cpp` — `${file.jarVersion}` expansion from `META-INF/MANIFEST.MF` `Implementation-Version`, Fabric `icon` size-map selection, Forge `mandatory` vs NeoForge `type="required"`, `mcmod.info` compatibility.
  - `launcher/minecraft/mod/tasks/LocalDataPackParseTask.cpp` — `pack.mcmeta` `pack_format`, `min_format`/`max_format`, and raw JSON text component extraction for resource & data packs.
  - `launcher/minecraft/World.cpp` — GZip `level.dat` NBT `Data` fields (`LevelName`, `LastPlayed`, `GameType`, `hardcore`, `Version.Name`, `DataVersion`).
- **Studied Patterns Retained from Milestones 2.2–2.3:**
  - `LaunchProfile.cpp` library deduplication, `Rule.cpp`, `ExtractNatives.cpp`, `AssetsUtils.cpp`, `MinecraftInstance.cpp`, `MinecraftAccount.cpp`.

---

## 5. Planned Next Milestones (Milestone 3.0+)

- Live **Modrinth** & **CurseForge** content providers connected to `InstalledContentService` + `content_metadata_cache`, deterministic dependency resolution, online updates, and modpack installation.
- Real **Microsoft OAuth** authentication.
- Real local dedicated Minecraft server `QProcess` hosting and automated backup archiving.
