# Changelog

## [0.3.2] — 2026-12-02 — Milestone 3.2: Modpack Installation and Reusable Content Presets

### Added
- **Modpack formats (`ModpackModels.h`, `ModpackManifestParser`):** Modrinth `.mrpack`, CurseForge manifest `.zip` (needs user's own CurseForge API key), native `.hikoprofile.zip`; Prism/MultiMC, packwiz, Technic, ATLauncher, FTB and arbitrary ZIPs are identified and honestly rejected. Bounded, untrusted-archive-safe inspection.
- **`ModpackService`:** staged independent-profile creation, journaled rollback and startup crash recovery, provenance (`modpack_provenance`), `.hikoprofile.zip` and `.mrpack` export (worlds optional/off by default; no credentials or absolute paths).
- **Presets (`PresetService`, `PresetModels.h`):** persistent `presets`/`preset_entries` (SQLite **schema v6**), creation from profile or selection, edit/rename/duplicate/delete, `.hikopreset.zip` import/export, per-profile cross-version/cross-loader resolution via `DependencyResolver`, transactional application through `ContentTransactionService`, existing configs preserved unless overwrite is enabled. Presets never appear in the Home library.
- **UI (no new tabs):** `ModpackInstallDialog`, `ProfileExportDialog`, `TemplateEditorDialog` (preset editor), `ApplyTemplatePreviewDialog` (multi-profile), Browse Modpacks tab + preset bar, Home Import / Export Profile.
- Automated suites: 69 -> **84** (0 warnings).
- Live verification harness `--verify-m32 <dir>` (`src/VerifyM32.cpp`).

### Verified live (Arch Linux / KohikoDE)
Real Modrinth modpack "Simply Optimized & Up to Date" 1.21.1 (Fabric 0.18.4): 15 files + 22 overrides, 15.3 MB, launched (15/15 mod IDs in game log); local `.mrpack` import into isolated 2nd profile; native export (no worlds/credentials) -> re-import -> launch; `.mrpack` export re-parsed; preset applied to Forge 1.20.1 (FerriteCore; Lithium/Iris reported Unavailable) and Fabric 1.21.1 (Lithium + Iris + auto Sodium; pinned FerriteCore, existing config and world untouched) with real launches of both; invalid archive, 400/missing file and injected `Publishing` failure rolled back; Vanilla 1.21.4 regression; `DirectoryOpener`. 6 screenshots in `archives/screenshots-m3.2/`.

### Reference
Prism Launcher studied at `da6a4bb22b831e35ef7290f608e6a38c40039c4c` (`ModrinthInstanceCreationTask`, `ModrinthPackExportTask`, `Flame/PackManifest`); no upstream code or credentials copied.

## [0.3.1] — 2026-12-02 — Milestone 3.1: Automatic Dependency Resolution and Safe Content Updates

### Added
- **Deterministic Dependency Resolver (`src/core/DependencyModels.h`, `DependencyResolver.h/.cpp`):**
  - Unified normalized dependency model (`Required`, `Optional`, `Incompatible`, `Embedded`, `Unknown`), SemVer/Fabric and Maven version constraint matching, strict profile MC-version / loader / release-channel enforcement, and conservative provider-keyed matching (never matching solely by display name).
  - Bounded deterministic backtracking solver (`DependencyResolver::solve`) handling transitive chains, deduplicated diamonds, consistent cycles, already-installed compatible dependency reuse, explicit confirmation for disabled dependencies, version-pin conflict protection, explicit incompatibilities, duplicate `modId` detection, topological install ordering, and `findDependentInstalledMods()` removal/disable warnings.
  - Async BFS `DependencyResolutionCoordinator` wired to `ContentBrowserManager`.
- **Journaled Transactional Multi-File Content Engine (`src/core/ContentTransactionService.h/.cpp`):**
  - Reusable staged install/update transaction engine with per-profile lock, running-profile refusal, SHA-512/SHA-1 & ZIP/JAR archive validation, `QSaveFile` persistent journals (`cache/journals/txn-*.json`), backup-before-replace preserving `.jar.disabled` state, full automatic rollback on mid-commit failure, startup crash recovery (`recoverInterruptedTransactions()`), and post-commit verified SQLite attribution + `content_pins` path migration.
- **Safe Compatible Content Updates, Pinning & SQLite Schema v5 (`src/core/ContentUpdateService.h/.cpp`, `Database.h/.cpp`):**
  - Additive transactional SQLite **schema v4 → v5** migration adding `content_pins` and `content_update_cache`.
  - Pure deterministic `ContentUpdateService::evaluateItemUpdate` respecting profile MC version, loader, and global/per-item Release/Beta/Alpha channel preferences, ordering releases by authoritative ISO-8601 `publishedAt` (immune to lexicographic filename traps), preserving pins (`Pinned` status excludes item from bulk while surfacing newer releases), never silently switching providers, and honestly classifying `UnknownSource`, `ManualOnly`, `DistributionRestricted`, and `UnavailableOffline` (never claiming "Up to date" offline).
  - Unified `buildUpdateResolutionRequest()` resolving individual and bulk `Update All` changes together through `DependencyResolutionCoordinator` and `ContentTransactionService`.
- **Upgraded Native Qt Widgets UI (Zero Web Views):**
  - Upgraded `DependencyDialog` to grouped preview sections (Main Content, New Required Dependencies, Updates/Enabling, checkable Optional Dependencies, Already Satisfied, Conflicts & Unresolved), wired from both Browse `Install` and `ContentDetailDialog::Install Selected Version`.
  - Added `ContentUpdateDialog` (unified Individual & Bulk `Update All` preview with grouped tree, combined dependency plan summary, and native rendered Markdown release changelog).
  - Wired real `Check Updates`, `Update All (N)`, inline `Update`, `[Pinned]`, per-item `Pin / Unpin` & `Allowed Release Channels`, and dependent-mod disable/remove warnings into both **Browse** and **Profile Editor → Mods**.
  - Added persistent **Default Update Release Channels** selector into **Settings → Content Sources**.
- **Verification & M3.0 Gap Closures:**
  - Expanded automated test suite from 53 to **69 suites** (`0` compiler warnings, `0` runtime warnings).
  - Live-verified on Arch Linux / KohikoDE (`--verify-m31`): 5 real Minecraft launches (Fabric `1.21.1` Iris+Sodium auto-dep, Forge `1.20.1` Waystones+Balm auto-dep with managed Java 17, NeoForge `1.21.1` Waystones+Balm auto-dep, Fabric `1.21.1` post-update after Bulk Update with pinned FerriteCore + Individual Update, and Vanilla `1.21.4` regression), mid-commit rollback + disposable world/config preservation, actual GitHub & Direct HTTPS JAR download + local inspection, disposable world Export/Delete/Re-Import, KohikoDE `DirectoryOpener`, and 6 visually inspected Dark & Light screenshots.

## [0.3.0] — 2026-12-02 — Milestone 3.0: Real Unified Content Browser

### Added
- Unified `hiko_core` provider infrastructure, SQLite schema v4, Modrinth API v2, CurseForge Core API v1 adapter, GitHub/GitLab/Direct HTTPS sources, `RemoteMediaCache`, `ContentInstallService`, real Browse UI & Settings → Content Sources, 53 automated suites, and 8 live Minecraft launches.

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
