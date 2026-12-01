# Changelog

## [0.2.3] — 2026-12-01 — Milestone 2.3: Fabric, Forge & NeoForge Support

### Added
- **Unified Mod Loader Metadata & Overlay Merging (`src/core/LoaderMetadataService.*`, `src/core/MinecraftMetadata.*`):**
  - **Fabric (Milestone 2.3A):** Official Fabric Meta API (`meta.fabricmc.net` + `maven.fabricmc.net`), persistent offline cache (`shared/loaders/fabric/`), Prism-informed Maven `group:artifact[:classifier]` library deduplication & conflict replacement (e.g. Fabric ASM `9.10.1` replacing Vanilla ASM `9.6`), `KnotClient` mainClass override, and JVM/game argument merging.
  - **Forge (Milestone 2.3B):** Official Forge `promotions_slim.json` (authoritative Recommended/Latest tags) + `maven-metadata.xml`, SHA-1 verified `-installer.jar` acquisition, `install_profile.json` + `version.json` extraction & offline caching, and explicit honest rejection of legacy pre-`spec 1` (`<= 1.12.2`) Forge formats.
  - **NeoForge (Milestone 2.3C):** Official NeoForge `maven-metadata.xml` (`maven.neoforged.net`) with distinct MC-to-NeoForge compatibility prefix mapping (`1.21.1` → `21.1.`, `1.21` → `21.0.`, `26.3` → `26.3.0.`), SHA-1 verified `-installer.jar` acquisition, and isolated `shared/loaders/neoforge/` storage.
- **Shared Modern Installer Processor Engine (`src/core/ForgeInstallerProcessor.*`):** Async structured-`QProcess` client processor runner shared by Forge and NeoForge (zero shell strings), JAR manifest `Main-Class` extraction (handling continuation lines), safe `{VAR}` / `[maven]` / `/data/*` token resolution with path-traversal protection, SHA-1 / ZIP integrity validation of generated artifacts (`PATCHED`, `MC_SLIM`, `MC_EXTRA`, `MC_SRG`), and automatic skip of redundant processor runs when valid cached outputs exist.
- **Loader-Aware Java Constraints (`src/core/MinecraftVersionService.cpp`, `src/core/MinecraftMetadata.cpp`):** Enforces strict Java 17 for Forge on Minecraft `1.18–1.20.4` (verified installing managed Temurin Java `17.0.21.1` for Forge `1.20.1` rather than picking system Java 21+) and strict Java 21 for Forge/NeoForge on `1.20.5–1.21.x`.
- **Profile Creation, Editing & Manual Mod Controls (`src/dialogs/CreateInstanceDialog.*`, `src/dialogs/InstanceVersionEditorDialog.*`, `src/mainwindow/MainWindow.cpp`):** Real compatible loader version selection across Fabric/Forge/NeoForge (with Loading, Unsupported, Offline Cached, Recommended/Latest/Stable/Beta, `[Cached]`, and Refresh states), confirmation + install-state reset when changing profile MC/loader versions (preserving all mutable files), real `+ Local JAR` file copy into `<gameDir>/mods/`, `Refresh` disk rescan, and distinct bottom-bar loader installation phases.
- **Automated Tests & Full Live Verification Matrix:** Expanded from 23 to **32 automated suites** + live end-to-end verification on Arch Linux / KohikoDE for **Fabric `1.21.1` (`0.20.1` + `Lithium`)**, **Forge `1.20.1` (`47.4.28` + Managed Java 17 + `FerriteCore`)**, **NeoForge `1.21.1` (`21.1.268` + `FerriteCore`)**, and **Vanilla `1.21.4` Regression** (Main Menu, manual mods, warm + offline relaunch, shared cache reuse, and targeted non-destructive repair).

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
