# hikoLauncher — Architecture Document

## 1. Current Milestone 3.1 Architecture (Automatic Dependency Resolution & Safe Content Updates — `v0.3.1`)

Milestone 3.1 extends the widget-free `hiko_core` layer with a **Deterministic Backtracking Dependency Resolver** (`DependencyModels`, `DependencyResolver`, `DependencyResolutionCoordinator`), a **Journaled Transactional Multi-File Content Engine** (`ContentTransactionService`), and a **Safe Compatible Content Update & Version Pinning Service** (`ContentUpdateService`) backed by additive SQLite **schema v5** — while keeping `hiko_core` strictly free of `Qt6::Widgets` and `Qt6::Gui` and rendering all dialogs with native Qt 6 Widgets (zero web views, zero AI heuristics).

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                     # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg       # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                          # Entry point, --data-dir, --verify-m31, --verify-browser, --verify-content, --verify-vanilla/fabric/forge/neoforge
│   ├── core/                             # hiko_core (Qt6::Core + Qt6::Sql + Qt6::Network + zlib + minizip; ZERO Qt6::Widgets / Qt6::Gui)
│   │   ├── Models.h                      # Core domain models (profiles, local content, snapshots, accounts, tasks)
│   │   ├── ContentProviderModels.h       # Typed ProviderId, ProviderCapabilities, ProviderRuntimeState, normalized remote summaries/details/versions/dependencies
│   │   ├── DependencyModels.h            # ReleaseChannelFlag/Mask, ContentPinRecord, NormalizedDependencyEdge, PlannedContentAction, DependencyConflict, DependentModWarning
│   │   ├── DependencyResolver.h / .cpp   # Pure deterministic backtracking solver (cycles, diamonds, SemVer/Maven constraints, pins, incompatibilities, removal warnings) + async BFS DependencyResolutionCoordinator
│   │   ├── ContentTransactionService.*   # Staged, QSaveFile-journaled multi-file install/update engine with backup-before-replace, .disabled preservation, rollback & startup crash recovery
│   │   ├── ContentUpdateService.h / .cpp # Real compatible update evaluator (MC/loader/channel/publishedAt ordering), SQLite v5 content_pins & content_update_cache, individual & bulk Update All graph builder
│   │   ├── DataPaths.h / .cpp            # Isolated XDG layout + remoteMediaCacheDir(), contentStagingDir(), contentJournalsDir(), providerSecretsFilePath()
│   │   ├── Database.h / .cpp             # Versioned SQLite engine (schema v5), WAL, quick_check, additive v1->v2->v3->v4->v5 migrations
│   │   ├── ProviderCache.h / .cpp        # Bounded 32 MiB SQLite API response cache with TTL/offline-stale reads, provider_configs, project_identity_links
│   │   ├── RemoteMediaCache.h / .cpp     # Bounded 64 MiB async HTTPS icon/gallery cache (max 4 concurrent, 4 MiB/image, magic-byte validation)
│   │   ├── ContentProvider.h / .cpp      # IContentProvider, ContentProviderRegistry (0600 secrets + secret redaction), CanonicalIdentityMatcher
│   │   ├── ModrinthProvider.h / .cpp     # Real Modrinth API v2 (search, facets, details, team, gallery, versions, SHA-512 batch /version_files, rate limits)
│   │   ├── CurseForgeProvider.h / .cpp   # Legitimate CurseForge Core API v1 (user x-api-key, allowModDistribution enforcement, HTML sanitization, MurmurHash2)
│   │   ├── RepoDirectProvider.h / .cpp   # GitHub Releases REST API v3, GitLab Releases REST API v4 (subgroup support), strict Direct HTTPS URL validator
│   │   ├── ContentInstallService.h/.cpp  # Single-artifact staged install + verified non-null SQLite provider attribution
│   │   ├── ContentBrowserManager.h/.cpp  # Multi-provider search coordinator, stale requestId rejection, conservative merge, hash identification, transaction ownership
│   │   ├── ContentArchiveReader.h/.cpp   # Bounded in-process minizip ZIP reader/writer + zlib GZip + Big-Endian Minecraft level.dat NBT parser
│   │   ├── ContentMetadataParser.h/.cpp  # Local Fabric/Forge/NeoForge/mcmod.info/pack.mcmeta parser & conservative compatibility analyzer
│   │   ├── InstalledContentService.*     # Unified async QThreadPool scanner, SQLite cache, QFileSystemWatcher, running-profile lock
│   │   ├── DownloadManager.h / .cpp      # Reusable bounded-concurrency async downloader (streaming SHA-1 + SHA-512, custom headers, safe destructor cleanup)
│   │   ├── MinecraftVersionService / LoaderMetadataService / ForgeInstallerProcessor / MinecraftLaunchBuilder / MinecraftLauncherService
│   │   ├── JavaRuntimeService / JavaInstallerService / ProfileRepository / AccountRepository / LaunchConfig / DirectoryOpener
│   │   └── AppState.h / .cpp             # Reactive central state wiring ContentBrowserManager, ContentTransactionService, ContentUpdateService, InstalledContentService & Tasks
│   ├── theme/                            # Dark (default), Light, System themes + QSS
│   ├── widgets/                          # IconFactory, ProfileMediaManager, Badge, EmptyErrorLoading, LogViewerWidget, etc.
│   ├── dialogs/                          # DependencyDialog (grouped dependency preview), ContentUpdateDialog (individual & bulk update preview + Markdown changelog), ContentDetailDialog, InstanceVersionEditorDialog, CopyContentDialog, etc.
│   ├── pages/                            # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage)
│   └── mainwindow/                       # 4-tab sidebar + persistent bottom launch panel
└── tests/
    └── test_models.cpp                   # 69-suite automated test suite + 180-file performance benchmark
```

---

## 2. Deterministic Dependency Resolution Engine (`DependencyResolver`)

- **Strict Normalization:** Normalizes dependency edges from Modrinth version metadata, CurseForge file metadata, and local Fabric/Forge/NeoForge JAR metadata into distinct relationship types (`Required`, `Optional`, `Incompatible`, `Embedded`, `Unknown`). Never matches dependencies by display name alone, and never assumes a local JAR `modId` equals an online provider `projectId`.
- **Profile & Channel Constraints:** Enforces the profile's exact Minecraft version, exact loader family (`Fabric`, `Forge`, `NeoForge`, never mixing Forge/NeoForge), loader version bounds where declared, user release-channel preferences (`Release`, `Beta`, `Alpha`), direct-download eligibility (`allowModDistribution == false` surfaces `DistributionRestricted` with official URL), and Milestone 3.2 deferral for `ContentType::Modpack`.
- **Bounded Deterministic Backtracking (`DependencyResolver::solve`):**
  - Resolves single targets and multi-target bulk update graphs simultaneously in a unified constraint pass.
  - Handles transitive chains, diamond graphs (deduplicated once), and consistent dependency cycles without infinite recursion.
  - Reuses already-installed compatible dependencies (`AlreadySatisfied`) without re-downloading; surfaces disabled compatible dependencies for explicit confirmation (`DisabledDependencyNeedsConfirmation`, never silently enabling user-disabled files); respects version pins (`PinnedDependencyConflict`, never silently overriding pins).
  - Supports SemVer/Fabric and Maven version range evaluation (`satisfiesVersionConstraint`), exact `versionId` pinning, explicit incompatibility checks against both planned and installed mods, and duplicate `modId` detection.
  - Orders output actions topologically (leaf dependencies first, requested content last) and enforces deterministic search budgets (`maxBacktrackSteps`, `maxGraphNodes`).
- **Async BFS Fetcher (`DependencyResolutionCoordinator`):** Fetches candidate metadata/versions asynchronously via `ContentBrowserManager`, caches fetched nodes in memory, cancels cleanly on dialog close, and runs `DependencyResolver::solve()` once the transitive closure is gathered.
- **Removal / Disable Impact Analysis (`findDependentInstalledMods`):** Warns the user in Browse and Profile Editor before disabling or deleting a mod required by other installed mods.

---

## 3. Journaled Transactional Multi-File Installer & Crash Recovery (`ContentTransactionService`)

Multi-file dependency installations and individual/bulk content updates never rely on SQLite transactions for filesystem atomicity. Every transaction executes an explicit staged journal protocol:

1. **Pre-Flight Lock & Validation:** Acquires per-profile transaction lock, refuses running Minecraft profiles (`isProfileLockedForModification`), rejects `Modpack` (Milestone 3.2), rejects non-HTTPS URLs and unsafe filenames, and refuses unconfirmed external filename collisions.
2. **Staging & Verification:** Downloads all required files via `DownloadManager` into `<dataRoot>/cache/staging/<txnId>/`, verifies SHA-512/SHA-1 checksums and byte sizes, validates ZIP/JAR archive integrity via `ContentArchiveReader::isValidZipFile`, and inspects local metadata via `ContentMetadataParser` (zero code execution).
3. **Pre-Commit Revalidation:** Rechecks running-profile lock and external collisions immediately before mutating the destination directory.
4. **Persistent Journal (`QSaveFile`):** Writes `<dataRoot>/cache/journals/txn-<id>.json` transitioning atomically through `Staging → Committing → Committed` (or `RollingBack`).
5. **Backup-Before-Replace & `.disabled` Preservation:** Moves replaced old files into `<stagingDir>/backup/` before publishing new artifacts, automatically preserving `.jar.disabled` state when updating disabled mods (`preserveDisabledState`), and leaving zero duplicate versions behind.
6. **Automatic Full Rollback & Startup Recovery:** If any step fails (or a test fault is injected via `setTestFailAfterStep()`), `rollbackJournal()` unwinds in reverse order (removing partial new files and restoring backed-up originals). On launcher startup, `recoverInterruptedTransactions()` scans `cache/journals/` and safely rolls back any incomplete `Staging` / `Committing` / `RollingBack` journal before cleaning staging folders.
7. **Post-Commit Sync & Attribution:** Runs `InstalledContentService::refreshProfileSync` → writes verified non-null `provider_id`, `project_id`, `version_id`, `source_url`, `sha1`, `sha512` via `ContentInstallService::recordProviderAttribution` → migrates `content_pins.relative_path` for renamed files → refreshes in-memory snapshot immediately.

---

## 4. Safe Compatible Content Updates, Pinning & SQLite Schema v5 (`ContentUpdateService`)

Additive transactional migration `v4 -> v5` preserves 100% of existing v1–v4 data while adding:

1. **`content_pins`** — Persists per-profile, per-item version pins (`pinned_version_id`, `pinned_version_number`, `exclude_from_bulk_updates`) and per-item `allowed_channels` bitmask across restarts.
2. **`content_update_cache`** — Persists the latest checked update status (`UpdateAvailable`, `UpToDate`, `Pinned`, `NoCompatibleUpdate`, `DistributionRestricted`, `ManualOnly`, `UnknownSource`, `UnavailableOffline`), candidate version metadata, explanation, changelog, and `checked_at_ms` timestamp for honest offline display.

### Strict Update Safety Rules
- Never changes the profile's Minecraft version or mod loader.
- Never silently switches providers (e.g., Modrinth stays Modrinth).
- Never compares versions lexicographically by filename; identifies the installed release by `versionId` / SHA-512 / SHA-1 and orders candidates by authoritative ISO-8601 `publishedAt` (with semantic version fallback only when the installed release is absent from the returned list).
- Pinned items always report `Pinned` (still surfacing `hasNewerCompatible` when a newer compatible release exists) and are excluded from bulk `Update All`.
- Offline / unreachable providers honestly report `UnavailableOffline` — **never** falsely claiming "Up to date".
- GitHub, GitLab, and Direct HTTPS artifacts honestly report `ManualOnly`; unattributed local files report `UnknownSource`; CurseForge external-only updates report `DistributionRestricted` with `officialPageUrl`.
- Both individual updates and bulk `Update All` feed into `buildUpdateResolutionRequest()` → `DependencyResolutionCoordinator` → `ContentTransactionService`, ensuring newly required dependencies of updated mods are resolved and installed atomically together.

---

## 5. Prism Launcher Technical Reference & Attribution

Official Prism Launcher (`https://github.com/PrismLauncher/PrismLauncher`) commits **`5c7ad67daa624687dc9a2e798f498af0082216fb`** (Milestones 2.2–2.3), **`19b7e82232d4993633a6075bd77506efec4cf298`** (Milestones 2.4 & 3.0), and **`da6a4bb22b831e35ef7290f608e6a38c40039c4c`** (Milestone 3.1) (GPL-3.0-only / MultiMC Apache-2.0 heritage) were studied in a separate read-only checkout (removed after study). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`.

- **Studied Patterns Adapted in Milestone 3.1:**
  - `launcher/minecraft/mod/tasks/GetModDependenciesTask.h` — Iterative provider-keyed dependency graph traversal, required/optional/incompatible separation, and cycle/visited-node deduplication concepts.
  - `launcher/modplatform/CheckUpdateTask.h` & `ModrinthCheckUpdate.cpp` — Strict Minecraft-version and loader-filtered update candidate discovery, hash/versionId matching against installed artifacts, and safe replacement semantics.

---

## 6. Planned Next Milestones (Milestone 3.2+)

- **Milestone 3.2:** Ready-made Modpack import/installation (`.mrpack` / CurseForge manifests) and Preset application.
- **Future:** Real Microsoft OAuth authentication, real local dedicated Minecraft server `QProcess` hosting, and automated backup archiving.

## Milestone 3.2 — Modpacks & Presets
- **Schema v6:** adds `modpack_provenance`, `presets`, `preset_entries`.
- **ModpackManifestParser / ModpackService (hiko_core):** format detection, staged install in `cache/modpack_staging`, journals `cache/journals/modpack-*.json`, rollback + `recoverInterruptedModpackInstalls()`, native/mrpack export.
- **PresetService / PresetApplicationCoordinator (hiko_core):** managed files under `<data>/presets/<id>/files/`; `evaluatePresetForProfile()` is pure/deterministic; remote items go through `DependencyResolver` + `ContentTransactionService`; config/local extras via `applyStagedPresetExtras()`.
- **Formats:** `.hikoprofile.zip` (`hikoprofile.json`), `.hikopreset.zip` (`hikopreset.json`).
- **Upstream reference:** Prism Launcher `da6a4bb22b831e35ef7290f608e6a38c40039c4c` (read-only study; Modrinth/Flame pack handling concepts only).
