# Changelog

## [0.3.0] — 2026-12-02 — Milestone 3.0: Real Unified Content Browser

### Added
- **Unified Online Content Provider Infrastructure (`src/core/ContentProviderModels.h`, `ProviderCache.*`, `RemoteMediaCache.*`, `ContentProvider.*`, `ContentInstallService.*`, `ContentBrowserManager.*`):**
  - Additive transactional SQLite **schema v4** migration adding `provider_api_cache` (bounded 32 MiB TTL/offline cache), `provider_configs` (persisted enable/priority), and `project_identity_links`.
  - Bounded 64 MiB asynchronous HTTPS image cache (`RemoteMediaCache`) with magic-byte validation and zero `Qt6::Gui` dependency inside `hiko_core`.
  - `ContentProviderRegistry` with owner-only `0600` local secret storage (`provider_secrets.ini`), environment variable support (`HIKO_CURSEFORGE_API_KEY`), secret redaction, and conservative `CanonicalIdentityMatcher` (merges cross-provider cards ONLY on verified links or identical normalized upstream repository URLs, never by name).
  - 11-step staged `ContentInstallService` reusing `DownloadManager` (now with streaming SHA-512 + custom headers + safe destructor cleanup) and `InstalledContentService`: preview, dependency inspection, running-profile lock, Modpack Milestone 3.2 refusal, collision refusal, offline refusal, SHA-512/SHA-1/ZIP verification, atomic publish, SQLite attribution, and immediate UI sync.
- **Modrinth API v2 Provider (`src/core/ModrinthProvider.*`):**
  - Real search, facets (Mods, Shaders, Resource Packs, Data Packs, Modpacks), sorting, pagination, project details + team members + gallery, versions + dependencies + SHA-512/SHA-1 files, `POST /v2/version_files` batch hash identification, rate-limit handling, cancellation, stale-response rejection, live `testConnection()`, and offline cache fallback.
- **CurseForge Core API v1 Provider (`src/core/CurseForgeProvider.*`):**
  - Legitimate user-configured `x-api-key` authentication (zero embedded/borrowed keys; honest `Requires Configuration` state when absent), search/details/files parsing, HTML `<script>`/`<style>`/`<iframe>` stripping to safe plain text, strict `allowModDistribution == false` & null `downloadUrl` handling (`Open Official Page`), and whitespace-stripped MurmurHash2 fingerprinting.
- **GitHub Releases, GitLab Releases & Direct HTTPS URL Sources (`src/core/RepoDirectProvider.*`):**
  - GitHub REST API v3 repo/release inspection (`owner/repo` or HTTPS URL), GitLab REST API v4 project/subgroup release inspection, and strict `https://` Direct URL validation (rejecting `http://`, `file://`, credentials, traversal, and non-archive extensions), marking compatibility honestly as `Unknown` until locally inspected.
- **Real Unified Browse UI, Native Project Details & Settings → Content Sources:**
  - Replaced mock Browse catalog with live debounced `ContentBrowserManager` search, async icons, pagination, `Repo / URL...` workflow, dynamic offline/cache/rate-limit/filter-override banners, and live `Installed <ver>` badges synced with the independent right-side Installed Content panel.
  - Upgraded `ContentDetailDialog` (native Qt Widgets only — zero web views; safe Markdown/plain rendering, clickable gallery, release selector, honest dependency inspector with `View Dependency` drill-down, verified source switcher) and `DependencyDialog` (real async download & install confirmation).
  - Wired **Settings → Content Sources** to `ContentProviderRegistry` (real toggle, priority swap, live `Test Connection`, `Clear Provider Cache`, `Reset Defaults`, masked CurseForge API key Save/Clear) and wired content download progress/cancellation into the bottom-bar **Downloads** queue.
- **Verification & M2.4 Gap Closures:**
  - Expanded automated test suite from 44 to **53 suites** (`0` compiler warnings, `0` runtime warnings).
  - Live-verified on Arch Linux / KohikoDE (`--verify-browser`): Modrinth search (`210 ms` cold / `0 ms` cached), Modrinth Mod/Resource Pack/Shader Pack installs, SHA-512 hash lookup, GitHub `CaffeineMC/lithium` (24 releases), offline cache fallback, real Fabric `1.21.1` + Lithium launch, real **Forge `1.20.1`** FerriteCore enable → disable → re-enable launches, real **NeoForge `1.21.1`** (`21.1.219`) FerriteCore enable → disable → re-enable launches, and Vanilla `1.21.4` regression.

## [0.2.4] — 2026-12-02 — Milestone 2.4: Real Installed Content Management

### Added
- Unified widget-free `InstalledContentService`, `ContentArchiveReader` (`zlib` + `minizip`), `ContentMetadataParser`, SQLite schema v3 `content_metadata_cache`, conservative local compatibility analyzer, real Mods/Resource Packs/Shader Packs/Texture Packs/NBT Worlds/World-Specific Data Packs management, `CopyContentDialog`, 44 automated test suites, and live Fabric enable/disable verification.

## [0.2.3] — 2026-12-01 — Milestone 2.3: Fabric, Forge & NeoForge Support

### Added
- Unified Fabric, Forge (`spec >= 1`), and NeoForge (`spec >= 1`) metadata, shared modern client installer processor engine (`ForgeInstallerProcessor`), Prism-informed component overlay merging, loader-aware Java constraints, manual mod JAR support, 32 automated test suites, and live end-to-end verification across all 4 targets.

## [0.2.2] — 2026-12-01 — Milestone 2.2: Real Vanilla Minecraft Installation & Launching

### Added
- Complete Mojang per-version metadata parser, bounded-concurrency `DownloadManager`, `ArchiveExtractor`, `MinecraftLaunchBuilder`, `MinecraftLauncherService`, offline relaunch, targeted repair, and 23 automated test suites.

## [0.2.1] — 2026-12-01 — Milestone 2.1: Real Account & Java Management + KohikoDE Directory Fix

### Added
- SQLite schema migration v1 → v2, real local accounts, non-blocking Linux Java discovery, verified Eclipse Adoptium Temurin installer, persistent launch config, centralized KohikoDE-safe `DirectoryOpener`, and 17 automated test suites.

## [0.2.0] — 2026-12-01 — Milestone 2.0: Real Profile Management & Minecraft Version Metadata

### Added
- Versioned SQLite persistence (`v1`), isolated XDG layout, real async Mojang `version_manifest_v2.json` caching, persistent unified `ProfileRepository`, validated custom icons/covers, independent Home vs Browse selection, and 10 automated test suites.

## [0.1.1-gui] — 2026-12-01 — Milestone 1.1: Complete GUI & UX Redesign

### Changed
- Consolidated GUI into 4 permanent tabs (**Home / Play**, **Browse**, **Local Servers**, **Settings**) plus persistent Bottom Launch Panel.

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Initial C++20 / Qt 6 Widgets desktop application foundation, `hiko_core` boundary, themes, dialogs, and mock models.
