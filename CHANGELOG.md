# Changelog

## [0.3.3] — 2026-12-06 — Milestone 3.3: Client Stabilization, Bug Fixes and Custom Local Account Skins

### Fixed
- **Permanent Linux `SIGCHLD` Handling (`src/core/ProcessSignalGuard.h/.cpp`, `src/main.cpp`):**
  - Normalized inherited `SIGCHLD` disposition (`SIG_IGN`, `SA_NOCLDWAIT`, custom handlers) and signal mask (blocked `SIGCHLD`) to `SIG_DFL` (unblocked) via POSIX `sigaction` / `sigprocmask` before `QApplication` or worker threads initialize, without altering unrelated signals or installing a competing child-reaping handler.
  - Eliminated false `"Java exited with code 0"` validation failures and empty-stderr `"Failed to inspect Java archive contents:"` failures when launched from desktop environments (such as KohikoDE) that inherit `SIGCHLD=SIG_IGN`.
- **Hardened `QProcess` Diagnostics & Managed Java Installer (`JavaRuntimeService`, `JavaInstallerService`, `ArchiveExtractor`, `ForgeInstallerProcessor`, `DirectoryOpener`, `MinecraftLauncherService`):**
  - Added clear failure classification (`FailedToStart`, timeout + process termination, `CrashExit`, non-zero exit code, stderr reporting), `QStorageInfo` pre-download disk space check, expected download byte-size check, RFC 1952 gzip header validation, and accurate intentional-stop tracking (`m_stopRequested`) so clicking Stop is never misreported as a game crash.
  - Confirmed stale cached invalid-runtime records recover cleanly upon revalidation.
- **False-Positive `Missing Dep` Dependency Warnings (`ContentArchiveReader`, `ContentMetadataParser`, `InstalledContentService`, `DependencyResolver`):**
  - Added bounded in-memory nested ZIP inspection (`readZipEntriesFromMemory` via `minizip` `unzOpen2_64`, zero temp files) parsing Fabric `"jars"` (`META-INF/jars/*.jar`) and Forge/NeoForge `META-INF/jarjar/metadata.json`.
  - Added Fabric `"provides"` alias support, built-in loader components (`mixinextras` on Fabric `>= 0.15` & NeoForge; `fmlcore`, `javafmllanguage`, `lowcodelanguage`, `mclanguage` on Forge/NeoForge), lenient JSON control-character sanitization (fixing `bclib`), trailing `-` pre-release constraint bounds (`~26.3-`), modern Minecraft `26.x` constraint matching, detailed per-dependency diagnostics, and `parserVersion = 2` automatic cache invalidation.
  - Verified read-only against 61 real Minecraft `26.3` Fabric mods (including Sodium `0.9.3+mc26.3` and Lithium `0.26.4+mc26.3`): `61/61 Compatible`, `0` false warnings.
- **Modpack Staging Cleanup (`ModpackService`, `ModpackInstallDialog`, `SettingsPage`):**
  - Automatically removes temporary downloaded archives in `cache/modpack_staging` after successful, failed, or cancelled installs while protecting active transactions and pending recovery journals (`purgeAbandonedStaging()`).
  - Exposed live `Modpack Staging` disk usage and a **`Clean Temporary Staging`** action in **Settings → Storage**.
- **Browse Preset Selector Clipping (`ContentBrowserPage`):**
  - Replaced raw `QComboBox` with `ElidingComboBox` (`Qt::ElideRight`, compact `sizeHint`/`minimumSizeHint`, right-arrow-safe painting, full-name tooltips, wide popup list) and updated stale button tooltips so long preset names remain legible in both Dark and Light themes even at narrow tiled widths.
- **Portable Test Fixture & License Completeness:**
  - Replaced hardcoded local source path in test Suite 89 with CMake `HIKO_SOURCE_DIR` compile definition.
  - Replaced short license notice in `LICENSE` with the full official GNU General Public License Version 3 (`GPL-3.0-only`) text.

### Added
- **Native Freedesktop Linux Desktop Integration (`packaging/linux/org.hikolauncher.hikoLauncher.desktop.in`, `CMakeLists.txt`, `scripts/install-desktop-entry.sh`):**
  - Portable `.desktop` template aligned with Qt's application ID (`org.hikolauncher.hikoLauncher`) to eliminate `xdg-desktop-portal` app-ID mismatch warnings, CMake `GNUInstallDirs` install targets, and a no-sudo user-local installer script (`--replace-legacy` migration support).
- **Custom Local Account Skins (`LocalSkinService`, `SkinPreviewWidget`, `AccountSkinDialog`, SQLite Schema v7):**
  - Additive transactional SQLite **schema v6 → v7** migration adding `skin_path`, `skin_model`, `skin_sha256`, `skin_updated_at` to `accounts` and `custom_skin_mode` to `profiles`.
  - Pure-zlib bounded PNG validator supporting modern `64×64` and legacy `64×32` skins (with exact Mojang UV conversion to `64×64`), atomic launcher-managed storage under `<dataRoot>/skins/<accountId>.png` with rollback on DB failure, safe HTTPS URL import, and crisp head avatars in Settings → Accounts and the persistent Bottom Launch Panel.
  - Lightweight pure-`QPainter` interactive rotatable 3D `SkinPreviewWidget` (Classic 4px / Slim 3px arms, outer overlay layers, Front/Back/Reset View) inside `AccountSkinDialog` (zero WebEngine/OpenGL bloat).
  - Real offline-capable in-game rendering on Fabric, Forge, and NeoForge via explicitly user-confirmed optional **CustomSkinLoader** (Modrinth `idMHQ4n2`, GPL-3.0-only) using `LocalSkin` (`LocalSkin/skins/classic/{USERNAME}.png` & `slim/{USERNAME}.png`) with loader-verified version selection (`15.1-Universal` on Fabric `1.21.1`/`26.3`, `14.28-ForgeV2` on Forge `1.20.1`, `14.27-ForgeV3` on NeoForge `1.21.1`), per-profile override in Profile Editor, and honest Vanilla/multiplayer visibility notices.
- **Verification Harness & Test Coverage:**
  - Expanded automated test suite from 84 to **98 suites** (`0` compiler warnings, `0` runtime warnings).
  - Added `--verify-sigchld [--test-managed-java25]` and `--verify-m33 <dir>` live verification runners.

### Verified Live (Arch Linux / KohikoDE — 8 Real Minecraft Launches, Under Inherited `SIGCHLD=SIG_IGN`)
- Direct executable launch with inherited `SIGCHLD=SIG_IGN` + blocked `SIGCHLD`: normalized cleanly, detected System Java 21 (`21.0.13.1`), 25 (`25.0.5.1`), 27 (`27.0.1.1`) in `104 ms`, and downloaded + SHA-256 verified + inspected + extracted + validated Eclipse Temurin Java 25 (`61.75 MB`) in `7.53 s`.
- Closed all historical verification gaps in one continuous live run (`--verify-m33`, 260.8 s, exit code 0):
  1. **Fabric `1.21.1` + Classic Custom Skin (`HikoClassic`) + Real World Creation (`New World`, 6.0 MB, real `level.dat`) + Third-Person F5 Screenshot**: verified in-game Classic skin & `CustomSkinLoader.log`.
  2. **Fabric `1.21.1` OFFLINE + Slim Custom Skin (`HikoSlim`) + Active Resource Pack (`Low Fire.zip`) + Active Lightweight Iris Shader (`miniature-shader-2.19.zip`) + Active Datapack (`HIKO_DATAPACK_ACTIVE_OK`) + Live Running-Profile Lock**: verified all active in-game and confirmed both `ContentTransactionService` and `Preset` applications blocked while Minecraft was running.
  3. **Real World Duplication / Export / Import / Re-Open** in an isolated second profile (`HIKO_DATAPACK_ACTIVE_OK` confirmed).
  4. **`.mrpack` Export → Re-Import into Brand-New Profile (`6 files`, `staging = 0 B`) → Real Launch**.
  5. **Minecraft `26.3` Fabric** (System Java 25 + Sodium `0.9.3+mc26.3` + Lithium `0.26.4+mc26.3` + CustomSkinLoader `15.1` — `3/3 Compatible`, `0` false warnings).
  6. **Forge `1.20.1`** (Managed Java 17 + Processors + CustomSkinLoader `14.28-ForgeV2`).
  7. **NeoForge `1.21.1`** (System Java 21 + Processors + CustomSkinLoader `14.27-ForgeV3`).
  8. **Vanilla `1.21.4` Regression + KohikoDE `DirectoryOpener` (`pcmanfm via pcmanfm.desktop`)**.
- Visually inspected 7 screenshots (5 GUI Dark/Light + 2 real in-game third-person custom skin screenshots) archived in `archives/screenshots-m3.3/`.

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
  - Upgraded `DependencyDialog`, added `ContentUpdateDialog`, wired `Check Updates` / `Update All (N)` / `[Pinned]` / release channels into Browse and Profile Editor, and added Default Update Release Channels in Settings → Content Sources.
- **Verification & M3.0 Gap Closures:**
  - Expanded automated test suite from 53 to **69 suites** (`0` compiler warnings, `0` runtime warnings); 5 real Minecraft launches live-verified.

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
