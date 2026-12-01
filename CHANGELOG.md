# Changelog

## [Unreleased — 2.3B] — 2026-12-01 — Milestone 2.3B: Real Forge Support & Installer Processor Engine

### Added
- **Modern Forge/NeoForge Installer Processor Engine (`src/core/ForgeInstallerProcessor.*`):** Reusable `spec >= 1` `install_profile.json` parser & async structured-`QProcess` client processor runner (zero shell strings), JAR manifest `Main-Class` reader, safe `{VAR}` / `[maven]` / `/data/*` token resolver with path-traversal protection, SHA-1 / ZIP validation of generated client artifacts (`PATCHED`, `MC_SLIM`, `MC_EXTRA`, `MC_SRG`), automatic skip of redundant processor runs when valid cached outputs exist, and explicit honest rejection of legacy pre-`spec 1` (`<= 1.12.2`) Forge formats.
- **Official Forge Metadata & Installer Bundle Caching (`src/core/LoaderMetadataService.*`):** Fetches and caches `promotions_slim.json` (authoritative Recommended/Latest tags) and `maven-metadata.xml` from `minecraftforge.net`, downloads & SHA-1 verifies official `-installer.jar`, extracts & caches `install_profile.json` + `version.json`, and integrates cleanly into `MinecraftLauncherService`.
- **Loader-Specific Java Constraints (`src/core/MinecraftVersionService.cpp`, `src/core/MinecraftMetadata.cpp`):** Enforces exact Java 17 for Forge on Minecraft `1.18–1.20.4` (including `1.20.1`, preventing incompatible Java 21+ selection) and exact Java 21 for Forge/NeoForge on `1.20.5–1.21.x`.
- **Automated Tests & Live Forge Verification:** Expanded to 29 test suites + live `--verify-forge` verification of `Forge 47.4.28` on Minecraft `1.20.1` using managed Temurin Java `17.0.21.1` (cold install + 6 processors, real Forge Main Menu, manual `FerriteCore 6.0.1` install & load, warm + offline relaunch, shared reuse `0 B`, and targeted `PATCHED` JAR repair).

## [Unreleased — 2.3A] — 2026-12-01 — Milestone 2.3A: Real Fabric Mod Loader Support

### Added
- **Unified Mod Loader Metadata & Overlay Merging (`src/core/LoaderMetadataService.*`, `src/core/MinecraftMetadata.*`):** Official Fabric Meta API integration (`https://meta.fabricmc.net/` + `https://maven.fabricmc.net/`), persistent atomic offline cache (`shared/loaders/fabric/`), Prism-informed Maven `group:artifact[:classifier]` library deduplication & conflict replacement (e.g. Fabric ASM `9.10.1` cleanly replacing Vanilla ASM `9.6`), mainClass override (`KnotClient`), JVM/game argument merging, and distinct loader installation phases.
- **Real Loader Selection & Manual Mod Controls (`src/dialogs/CreateInstanceDialog.*`, `src/dialogs/InstanceVersionEditorDialog.*`):** Asynchronous compatible Fabric loader version selection, unsupported MC version feedback, confirmation + state invalidation when changing profile MC/loader versions (preserving all mutable files), real `+ Local JAR` copy into `<gameDir>/mods/`, and `Refresh` disk rescan.
- **Automated Tests & Live Fabric Verification:** Expanded to 26 test suites + live `--verify-fabric` verification of `Fabric 0.20.1` on Minecraft `1.21.1` (cold install, no-mods launch, manual `Lithium 0.15.4+mc1.21.1` install & load confirmation, warm + offline relaunch, shared reuse `0 B`, and targeted repair).

## [0.2.2] — 2026-12-01 — Milestone 2.2: Real Vanilla Minecraft Installation & Launching

### Added
- **Complete Mojang Per-Version Metadata Parser (`src/core/MinecraftMetadata.*`):** Parses official Mojang `<version>.json` files supporting both modern `arguments` (`jvm` + `game` + Linux `x86_64` / arch / feature rules) and legacy `minecraftArguments` + native classifiers (`natives-linux`), plus asset index parsing and path-traversal validation. Informed by Prism Launcher commit `5c7ad67daa624687dc9a2e798f498af0082216fb` (`Rule.cpp`, `MinecraftInstance.cpp`, `AssetsUtils.cpp`).
- **Reusable Bounded-Concurrency Download Manager (`src/core/DownloadManager.*`):** Async Qt network downloader with canonical destination deduplication, pre-check skipping already-valid files (streaming SHA-1 + size verification), atomic temp-file promotion, retry, cancellation, speed/ETA telemetry, and live integration into the bottom `Downloads` pill & `DownloadsManagerDialog` (which now starts honestly empty with zero fake tasks).
- **Safe Native Extraction & Legacy Asset Reconstruction (`src/core/ArchiveExtractor.*`):** Pre-validates native JAR entries via `unzip -Z` to block absolute paths, `..` traversal, and symlinks while honoring `META-INF/` exclusions; reconstructs legacy `virtual` and `map_to_resources` asset layouts cleanly.
- **Structured Minecraft Launch Builder (`src/core/MinecraftLaunchBuilder.*`):** Generates deterministic RFC 4122 UUIDv3 offline player UUIDs (`OfflinePlayer:<username>`), constructs structured `QStringList` JVM + game arguments (zero shell concatenation), resolves and validates all Mojang placeholders, redacts sensitive tokens in logs, and applies structured `gamemoderun`/`mangohud` wrappers.
- **Real Vanilla Minecraft Install, Verify/Repair & Launch Orchestrator (`src/core/MinecraftLauncherService.*`):**
  - Shared immutable cache (`shared/{versions,libraries,assets,log_configs}/`) reused across profiles with isolated per-profile mutable `profiles/<uuid>/{game,natives,logs}/`.
  - Honest `ProfileInstallState` persistence (`NotInstalled`, `CheckingFiles`, `WaitingForJava`, `Installing`, `Verifying`, `Installed`, `Corrupted`, `Failed`) and `last_played_at` update only after confirmed runtime readiness.
  - Non-destructive targeted `Verify / Repair Files` (Profile Editor + Home context menu) that never deletes worlds, mods, or configs.
  - Real `QProcess` execution preserving KohikoDE X11 display environment, Log4j2 XML log decoding into clean `[Thread/LEVEL] message` lines streamed to `LogViewerWidget` and persisted to `latest.log`, child-safe `Stop Game` handling for wrapped processes, verified Offline Mode relaunch, and deterministic crash diagnostics (`analyzeFailureOutput()`).
- **Expanded Automated Test Suite (`tests/test_models.cpp`):** Expanded from 17 to 23 suites covering modern/legacy Mojang metadata & rule evaluation, `DownloadManager` SHA-1/dedup/offline behavior, safe native extraction & legacy asset reconstruction, `MinecraftLaunchBuilder` UUIDv3/redaction/wrappers, crash diagnostics, and persistent install states.
- **End-to-End Live Verification Runner (`--verify-vanilla <dir>`):** Verified real Vanilla Minecraft `1.21.4` cold install (`4,113` files / `497.4 MB` in `63.5s`), launch to actual Main Menu (`11.5s`), shared cache reuse (`0 B` / `4,113` reused in `0.4s`), offline relaunch (`12.0s`), targeted 1-file repair with disposable world intact, and graphical KohikoDE PCManFM folder opening via GUI button click.

### Changed
- **Bottom Launch Panel (`src/mainwindow/MainWindow.*`), Home (`src/pages/HomePlayPage.cpp`), Profile Editor (`src/dialogs/InstanceVersionEditorDialog.cpp`), & Log Viewer (`src/widgets/LogViewerWidget.*`):** Replaced planned launch buttons with real `Install & Play` / `Play` / `Cancel` / `Stop Game`, live progress bar, interactive missing-Java install confirmation (`JavaInstallDialog`), `Verify / Repair Minecraft Files`, `View Game Logs...`, and real `Open Logs Folder`; updated version to `0.2.2`.

## [0.2.1] — 2026-12-01 — Milestone 2.1: Real Account & Java Management + KohikoDE Directory Fix

### Added
- SQLite schema migration v1 → v2 (`accounts`, `java_runtimes`, `mc_version_java_reqs`, additive `profiles` overrides), real local account management, non-blocking Linux Java discovery/probing/compatibility selection, verified Eclipse Adoptium Temurin managed JRE installer, persistent global & per-profile launch configuration, centralized KohikoDE-safe `DirectoryOpener`, and 17 automated test suites.

## [0.2.0] — 2026-12-01 — Milestone 2.0: Real Profile Management & Minecraft Version Metadata

### Added
- Versioned SQLite persistence (`v1`), isolated XDG data layout, real async Mojang `version_manifest_v2.json` retrieval & caching, persistent unified `ProfileRepository`, validated managed custom profile icons/covers (`ProfileMediaManager`), independent Home vs Browse selection, safe two-mode deletion, and 10 automated test suites.

## [0.1.1-gui] — 2026-12-01 — Milestone 1.1: Complete GUI & UX Redesign

### Changed
- Consolidated GUI into 4 permanent tabs (**Home / Play**, **Browse**, **Local Servers**, **Settings**) plus persistent Bottom Launch Panel, unified profile library with cover preview, simultaneous Browse Installed Content panel, compact Local Servers list + live server usage graph, and two-pane 15-category Settings.

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Initial C++20 / Qt 6 Widgets desktop application foundation, `hiko_core` boundary, Dark/Light/System themes, dialogs, and mock models.
