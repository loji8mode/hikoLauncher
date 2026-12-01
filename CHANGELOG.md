# Changelog

## [0.2.4] — 2026-12-02 — Milestone 2.4: Real Installed Content Management

### Added
- **Unified Installed Content Backend (`src/core/InstalledContentService.*`, `src/core/ContentArchiveReader.*`, `src/core/ContentMetadataParser.*`):**
  - Replaced all mock installed-content lists with a single widget-free `hiko_core` service shared across **Browse**, **Profile Editor**, and **Home**.
  - Linked native `zlib` and `minizip` for bounded, zero-execution in-process ZIP/JAR inspection, atomic ZIP world export, and GZip + Big-Endian Minecraft `level.dat` NBT parsing (scanning 180 local archives in **16 ms cold / 14 ms warm**).
  - Additive transactional SQLite **schema v3** migration (`content_metadata_cache`) storing parsed metadata, extracted icon paths, SHA-1/SHA-512 fingerprints, and provider-ready columns (`provider_id`, `project_id`, `version_id`, `source_url` — always empty for local files).
  - Debounced `QFileSystemWatcher` monitoring active Home/Browse/Editor profile directories for live external PCManFM drops, plus manual `Refresh` fallback and running-profile modification lock.
- **Real Mod Metadata & Conservative Compatibility Analysis:**
  - Parses `fabric.mod.json` (including icon size-maps and object authors), `META-INF/neoforge.mods.toml`, `META-INF/mods.toml` (with `${file.jarVersion}` expansion from `META-INF/MANIFEST.MF` and multi-mod `[[mods]]` blocks), legacy `mcmod.info`, `quilt.mod.json`, and `FMLModType` library-only JARs.
  - Evaluates Fabric SemVer and Forge/NeoForge Maven version ranges; strictly distinguishes Forge vs NeoForge vs Fabric vs Vanilla; detects duplicate enabled mod IDs, missing vs disabled dependencies, and displays metadata-less JARs honestly as `Unknown Compatibility`.
  - Reversible `.jar` ↔ `.jar.disabled` enable/disable with filename collision protection, drag-and-drop import, bulk actions, and independent cross-profile copying (`src/dialogs/CopyContentDialog.*`).
- **Real Resource Packs, Shader Packs, Legacy Texture Packs, Worlds & World-Specific Data Packs:**
  - Resource/Data/Texture pack ZIP & folder parsing (`pack.mcmeta` `pack_format`, `supported_formats`, raw JSON text components + `§` code stripping, `pack.png` extraction/caching), explicitly distinguishing installation from in-game activation.
  - Shader pack discovery (`shaderpacks/`) with honest Iris/Oculus requirement notice.
  - Real `saves/` world management (`level.dat` NBT `LevelName`/`Version.Name`/`DataVersion`/`GameType`/`hardcore`/`LastPlayed`/read-only `DataPacks`, `icon.png`, real folder size, import folder/ZIP, atomic export ZIP, duplicate, folder-only rename preserving NBT, cross-profile copy with MC version warning, confirmed delete).
  - Real world-specific `<world>/datapacks/` management with world selector in both Browse and Profile Editor, never silently rewriting `level.dat`.
- **GUI Synchronization & Automated/Live Verification:**
  - Updated **Home** (`HomePlayPage`), **Browse** (`ContentBrowserPage`, adding honest `Preview Catalog` notice on the left pane), **Profile Editor** (`InstanceVersionEditorDialog`), and `IconFactory` to display real extracted icons and live counts across Dark and Light themes.
  - Expanded automated tests from 32 to **44 suites** (including security/zip-bomb/traversal tests and 180-file benchmark) + live Arch Linux / KohikoDE verification (`--verify-content`) confirming real Fabric `1.21.1` launches with Lithium enabled → disabled → restart persisted → re-enabled.

## [0.2.3] — 2026-12-01 — Milestone 2.3: Fabric, Forge & NeoForge Support

### Added
- Unified Fabric, Forge (`spec >= 1`), and NeoForge (`spec >= 1`) metadata, shared modern client installer processor engine (`ForgeInstallerProcessor`), Prism-informed component overlay merging, loader-aware Java constraints (strict Java 17 for Forge `1.20.1`, Java 21 for Forge/NeoForge `1.21.1`), manual mod JAR support, 32 automated test suites, and live end-to-end verification across all 4 targets.

## [0.2.2] — 2026-12-01 — Milestone 2.2: Real Vanilla Minecraft Installation & Launching

### Added
- Complete Mojang per-version metadata parser (`MinecraftMetadata`), reusable bounded-concurrency `DownloadManager` with streaming SHA-1/size verification & atomic publish, `ArchiveExtractor`, `MinecraftLaunchBuilder` (RFC 4122 UUIDv3 offline identity, structured args, redaction), `MinecraftLauncherService` (real Vanilla `QProcess`, Log4j2 XML decoder, confirmed readiness, crash diagnostics, offline relaunch, targeted repair), and 23 automated test suites.

## [0.2.1] — 2026-12-01 — Milestone 2.1: Real Account & Java Management + KohikoDE Directory Fix

### Added
- SQLite schema migration v1 → v2, real local accounts, non-blocking Linux Java discovery/compatibility, verified Eclipse Adoptium Temurin managed JRE installer, persistent launch config, centralized KohikoDE-safe `DirectoryOpener`, and 17 automated test suites.

## [0.2.0] — 2026-12-01 — Milestone 2.0: Real Profile Management & Minecraft Version Metadata

### Added
- Versioned SQLite persistence (`v1`), isolated XDG layout, real async Mojang `version_manifest_v2.json` caching, persistent unified `ProfileRepository`, validated custom profile icons/covers, independent Home vs Browse selection, and 10 automated test suites.

## [0.1.1-gui] — 2026-12-01 — Milestone 1.1: Complete GUI & UX Redesign

### Changed
- Consolidated GUI into 4 permanent tabs (**Home / Play**, **Browse**, **Local Servers**, **Settings**) plus persistent Bottom Launch Panel.

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Initial C++20 / Qt 6 Widgets desktop application foundation, `hiko_core` boundary, themes, dialogs, and mock models.
