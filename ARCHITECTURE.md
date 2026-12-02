# hikoLauncher — Architecture Document

## 1. Current Milestone 3.0 Architecture (Real Unified Content Browser — `v0.3.0`)

Milestone 3.0 introduces a complete, widget-free `hiko_core` **Unified Online Content Provider & Installation Architecture** (`ContentProviderModels`, `ProviderCache`, `RemoteMediaCache`, `ContentProvider`, `ModrinthProvider`, `CurseForgeProvider`, `RepoDirectProvider`, `ContentInstallService`, `ContentBrowserManager`, and SQLite **schema v4**) directly connected to Milestone 2.4's `InstalledContentService` — while keeping `hiko_core` strictly free of `Qt6::Widgets` and `Qt6::Gui` and rendering all browser views with native Qt Widgets (zero web views).

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                     # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg       # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                          # Entry point, --data-dir, --verify-browser, --verify-content, --verify-vanilla/fabric/forge/neoforge
│   ├── core/                             # hiko_core (Qt6::Core + Qt6::Sql + Qt6::Network + zlib + minizip; ZERO Qt6::Widgets / Qt6::Gui)
│   │   ├── Models.h                      # Core domain models (profiles, local content, snapshots, accounts, tasks)
│   │   ├── ContentProviderModels.h       # Typed ProviderId, ProviderCapabilities, ProviderRuntimeState, normalized remote summaries/details/versions/dependencies/install previews
│   │   ├── DataPaths.h / .cpp            # Isolated XDG layout + remoteMediaCacheDir(), contentStagingDir(), providerSecretsFilePath()
│   │   ├── Database.h / .cpp             # Versioned SQLite engine (schema v4), WAL, quick_check, additive v1->v2->v3->v4 migrations
│   │   ├── ProviderCache.h / .cpp        # Bounded 32 MiB SQLite v4 API response cache with TTL/offline-stale reads, provider_configs, project_identity_links
│   │   ├── RemoteMediaCache.h / .cpp     # Bounded 64 MiB async HTTPS icon/gallery cache (max 4 concurrent, 4 MiB/image, magic-byte validation)
│   │   ├── ContentProvider.h / .cpp      # IContentProvider, ContentProviderRegistry (0600 secrets + secret redaction), CanonicalIdentityMatcher
│   │   ├── ModrinthProvider.h / .cpp     # Real Modrinth API v2 (search, facets, details, team, gallery, versions, SHA-512 batch /version_files, rate limits)
│   │   ├── CurseForgeProvider.h / .cpp   # Legitimate CurseForge Core API v1 (user x-api-key, allowModDistribution enforcement, HTML sanitization, MurmurHash2)
│   │   ├── RepoDirectProvider.h / .cpp   # GitHub Releases REST API v3, GitLab Releases REST API v4 (subgroup support), strict Direct HTTPS URL validator
│   │   ├── ContentInstallService.h/.cpp  # 11-step staged install pipeline (preview, dependency inspection, running-profile lock, Modpack M3.2 guard, SHA-512/SHA-1/ZIP validation, atomic publish, SQLite attribution)
│   │   ├── ContentBrowserManager.h/.cpp  # Multi-provider search coordinator, stale requestId rejection, conservative merge, hash identification, version scorer
│   │   ├── ContentArchiveReader.h/.cpp   # Bounded in-process minizip ZIP reader/writer + zlib GZip + Big-Endian Minecraft level.dat NBT parser
│   │   ├── ContentMetadataParser.h/.cpp  # Local Fabric/Forge/NeoForge/mcmod.info/pack.mcmeta parser & conservative compatibility analyzer
│   │   ├── InstalledContentService.*     # Unified async QThreadPool scanner, SQLite cache, QFileSystemWatcher, running-profile lock
│   │   ├── DownloadManager.h / .cpp      # Reusable bounded-concurrency async downloader (streaming SHA-1 + SHA-512, custom headers, safe destructor cleanup)
│   │   ├── MinecraftVersionService.*     # Async Mojang version_manifest_v2 + javaVersion caching
│   │   ├── LoaderMetadataService.*       # Unified async cached/offline metadata for Fabric, Forge, NeoForge
│   │   ├── ForgeInstallerProcessor.*     # Shared modern spec>=1 Forge & NeoForge client processor engine
│   │   ├── MinecraftLaunchBuilder.*      # Launch args, RFC 4122 UUIDv3 offline identity, BootstrapLauncher classpath
│   │   ├── MinecraftLauncherService.*    # End-to-end Vanilla/Fabric/Forge/NeoForge install, verify/repair, QProcess launch/stop, logs, crash diagnostics
│   │   ├── JavaRuntimeService / Installer# Linux JVM discovery & verified Adoptium Temurin installer
│   │   ├── ProfileRepository / AccountRepository / LaunchConfig / DirectoryOpener
│   │   └── AppState.h / .cpp             # Reactive central state wiring ContentBrowserManager, InstalledContentService, LauncherService & Tasks
│   ├── theme/                            # Dark (default), Light, System themes + QSS
│   ├── widgets/                          # IconFactory, ProfileMediaManager, Badge, EmptyErrorLoading, LogViewerWidget, etc.
│   ├── dialogs/                          # ContentDetailDialog (native Qt, zero web views), DependencyDialog (real install confirmation), InstanceVersionEditorDialog, CopyContentDialog, etc.
│   ├── pages/                            # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage)
│   └── mainwindow/                       # 4-tab sidebar + persistent bottom launch panel
└── tests/
    └── test_models.cpp                   # 53-suite automated test suite + 180-file performance benchmark
```

---

## 2. Provider Architecture & Capability Matrix

Every content source implements `IContentProvider` and declares exact bitmask capabilities (`ProviderCapabilities`) and an honest `ProviderRuntimeState`:

| Provider | Search | Details & Versions | Hash Lookup | Auth / API Key | Direct Download Policy | Default State (v0.3.0) |
|---|---|---|---|---|---|---|
| **Modrinth** (`api.modrinth.com/v2`) | Yes (facets, pagination, sort) | Yes (Markdown, team, gallery, deps) | Yes (`POST /v2/version_files` SHA-512) | None required | Direct HTTPS + SHA-512/SHA-1 verified | **Enabled** |
| **CurseForge** (`api.curseforge.com/v1`) | Yes (`gameId=432`, `classId`, loader) | Yes (sanitized HTML→plain, screenshots, deps) | Yes (`POST /v1/fingerprints/432` MurmurHash2) | Personal user `x-api-key` required (never embedded/borrowed) | Strictly honors `allowModDistribution == false` & null `downloadUrl` (offers `Open Official Page`) | **Requires Configuration** (until user configures key) |
| **GitHub** (`api.github.com`) | No (honest capability refusal) | Yes (repo URL / `owner/repo` → `/releases`) | No | Optional token | Direct HTTPS release assets (skips drafts, `-sources.jar`, `-javadoc.jar`, checksums); compatibility marked `Unknown` until locally inspected | **Available** |
| **GitLab** (`gitlab.com/api/v4`) | No (honest capability refusal) | Yes (group/subgroup URL → `/releases`) | No | Optional token | Direct HTTPS asset links; compatibility marked `Unknown` until locally inspected | **Available** |
| **Direct HTTPS URL** | No | Single validated HTTPS URL | No | None | Strict `https://` only (rejects `http://`, `file://`, credentials, `..`, non-archive extensions); staged & locally inspected before publish | **Available** |
| **Local Files** (`InstalledContentService`) | Local scan | Local metadata | Local SHA-1/SHA-512 | None | N/A | **Enabled** |
| **FTB / ATLauncher / Technic / Packwiz / PlanetMinecraft / Hangar** | — | — | — | — | — | **Not Implemented** (honestly displayed; zero scraping) |

### Conservative Cross-Provider Canonical Identity (`CanonicalIdentityMatcher`)
- Results from multiple enabled providers are **never** merged by display name or slug.
- Merging into a single card with a verified **Source Switcher** occurs **only** when verified evidence matches: an entry in `project_identity_links` or an identical normalized `github.com`/`gitlab.com` upstream `sourceRepoUrl`.

---

## 3. SQLite Schema v4 & Caching / Security Design

Additive transactional migration `v3 -> v4` preserves 100% of existing profiles, accounts, Java runtimes, Mojang versions, and `content_metadata_cache` rows while adding:

1. **`provider_api_cache`** — Bounded **32 MiB** persistent cache storing JSON payloads per `(cache_key, provider_id, kind)` with explicit `fetched_at_ms` and `expires_at_ms` TTLs (`15m` search, `6h` details, `30m` versions, `24h` hash lookups). Expired entries are preserved for honest offline/network-failure fallback (`fromCache=true, cacheExpired=true`). Never stores API keys or authorization headers.
2. **`provider_configs`** — Persists user enable/disable flags and display/search priority across restarts.
3. **`project_identity_links`** — Stores verified cross-provider identity links (`canonical_key`, `provider_id`, `project_id`, `evidence_type`, `evidence_value`).

### Security & Safety Guarantees
- **Secret Handling:** Optional CurseForge API keys are persisted only in `<dataRoot>/provider_secrets.ini` with POSIX `0600` permissions (or optionally supplied via `HIKO_CURSEFORGE_API_KEY`). `ContentProviderRegistry::redactSecrets()` scrubs active keys before any log emission.
- **No Web Views:** `ContentDetailDialog` renders Markdown/plain text natively in `QTextBrowser` (`openExternalLinks=false`; clicks validate `https://` before opening desktop browser). `CurseForgeProvider::sanitizeHtmlDescription()` strips `<script>`, `<style>`, `<iframe>`, and all HTML tags.
- **11-Step Staged Install Pipeline (`ContentInstallService`):**
  1. Validates profile existence & running-profile lock.
  2. Refuses `ContentType::Modpack` install honestly as deferred to **Milestone 3.2** (never pretends `.mrpack` download installs a modpack).
  3. Enforces `allowsDirectDownload` & strict `https://` scheme.
  4. Rejects unsafe filenames (`DataPaths::isSafeSingleFileName`) and refuses unconfirmed filename collisions (never silently overwrites).
  5. Refuses remote download when Offline Mode is enabled.
  6. Downloads into `<dataRoot>/cache/staging/` via `DownloadManager` with streaming SHA-512/SHA-1/size verification.
  7. Validates archive integrity (ZIP/JAR magic & structure) and inspects local metadata via `ContentMetadataParser`.
  8. Atomically publishes into the target profile directory (`mods/`, `resourcepacks/`, `shaderpacks/`, or `saves/<world>/datapacks/`).
  9. Records verified `provider_id`, `project_id`, `version_id`, and `source_url` in SQLite `content_metadata_cache`.
  10. Cleans up staging files on every success, failure, checksum mismatch, or cancellation.
  11. Refreshes `InstalledContentService` immediately so Browse, Home, and Profile Editor synchronize instantaneously.

---

## 4. Prism Launcher Technical Reference & Attribution

Official Prism Launcher (`https://github.com/PrismLauncher/PrismLauncher`) commits **`5c7ad67daa624687dc9a2e798f498af0082216fb`** (Milestones 2.2–2.3) and **`19b7e82232d4993633a6075bd77506efec4cf298`** (Milestones 2.4 & 3.0) (GPL-3.0-only / MultiMC Apache-2.0 heritage) were studied in a separate read-only checkout (removed after study). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`.

- **Studied Patterns Adapted in Milestone 3.0:**
  - `launcher/modplatform/modrinth/` — Modrinth API v2 facet JSON array encoding, `project_type` & `categories:datapack` filtering, and `/v2/version_files` SHA-512 batch identification conventions.
  - `launcher/modplatform/flame/` — CurseForge Core API v1 `gameId=432`, `classId` mappings, `modLoaderType` integer enums, `allowModDistribution == false` / null `downloadUrl` restriction handling, and whitespace-stripped MurmurHash2 fingerprint conventions.

---

## 5. Planned Next Milestones (Milestone 3.1+)

- **Milestone 3.1:** Deterministic dependency solver (automatic required-dependency resolution & installation) and automatic individual/bulk content update checks & execution.
- **Milestone 3.2:** Ready-made Modpack import/installation (`.mrpack` / CurseForge manifests) and Preset application.
- **Future:** Real Microsoft OAuth authentication, real local dedicated Minecraft server `QProcess` hosting, and automated backup archiving.
