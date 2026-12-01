# hikoLauncher — Architecture Document

## 1. Current Milestone 2.3 Architecture (Fabric, Forge & NeoForge Mod Loader Support — `v0.2.3`)

Milestone 2.3 extends Milestone 2.2's Vanilla Minecraft installation and launching pipeline with a unified, non-duplicative **Mod Loader Integration Layer** supporting **Fabric**, **Forge** (`spec >= 1`), and **NeoForge** (`spec >= 1`) — preserving the approved 4-tab native Qt 6 Widgets GUI and keeping `hiko_core` strictly free of `Qt6::Widgets` and `Qt6::Gui`.

```text
/home/nelyvant/hikoLauncher/
├── assets/
│   ├── resources.qrc                    # Embedded Qt resources
│   └── icons/hikolauncher-logo.svg      # Replaceable placeholder vector logo
├── src/
│   ├── main.cpp                         # Entry point, --data-dir, --verify-vanilla, --verify-fabric, --verify-forge, --verify-neoforge
│   ├── core/                            # hiko_core (Qt6::Core + Qt6::Sql + Qt6::Network; ZERO Qt6::Widgets)
│   │   ├── Models.h                     # Domain structs & enums (GameProfile, ProfileInstallState, Account, JavaRuntime, EffectiveLaunchConfig, etc.)
│   │   ├── BackendBoundary.h            # Service contracts for future providers / dependency resolution / local servers
│   │   ├── DataPaths.h / .cpp           # XDG isolated layout: shared/{versions,libraries,assets,log_configs,java,loaders/{fabric,forge,neoforge}} + profiles/<uuid>/{game,natives,logs}
│   │   ├── DirectoryOpener.h / .cpp     # KohikoDE-safe centralized Linux directory opener (XDG MIME + direct FM + xdg-open)
│   │   ├── Database.h / .cpp            # Versioned SQLite engine (schema v2), WAL, quick_check, corrupt-DB preservation
│   │   ├── AccountRepository.h / .cpp   # Persistent local offline accounts, MC username validation, safe delete/reference cleanup
│   │   ├── MinecraftVersionService.*    # Async Mojang version_manifest_v2 + per-version javaVersion caching + loader-aware Java constraints
│   │   ├── MinecraftMetadata.h / .cpp   # Mojang per-version JSON + LoaderOverlayMetadata parser + Prism-informed component merger (library conflict replacement, mainClass/args override)
│   │   ├── LoaderMetadataService.*      # Unified async cached/offline metadata service for Fabric Meta, Forge promotions+Maven, and NeoForge Maven + installer JAR download/SHA-1 verification
│   │   ├── ForgeInstallerProcessor.*    # Shared modern spec>=1 Forge & NeoForge client processor engine (structured QProcess, ZERO shell strings, SHA-1/ZIP output validation, redundant-run skip)
│   │   ├── DownloadManager.h / .cpp     # Reusable bounded-concurrency async downloader, canonical deduplication, streaming SHA-1/size/ZIP validation, atomic publish, retry, cancel, speed/ETA
│   │   ├── ArchiveExtractor.h / .cpp    # Safe native JAR extraction (pre-extraction path/symlink validation) + legacy virtual/resources asset reconstruction
│   │   ├── MinecraftLaunchBuilder.*     # RFC 4122 UUIDv3 offline identity, modern/legacy launch args, BootstrapLauncher classpath handling, placeholder validation, token redaction, gamemoderun/mangohud wrappers
│   │   ├── MinecraftLauncherService.*   # End-to-end Vanilla/Fabric/Forge/NeoForge install, processor execution, verify/repair, QProcess launch/stop, Log4j2 XML decoder, confirmed readiness, deterministic crash analyzer
│   │   ├── JavaRuntimeService.h / .cpp  # Non-blocking Linux Java discovery, probing, deduplication, compatibility selection
│   │   ├── JavaInstallerService.*       # Verified Eclipse Adoptium Temurin API v3 downloader, SHA-256 verification, safe tar extraction
│   │   ├── LaunchConfig.h / .cpp        # Memory recommendations/validation, structured JVM arg tokenizer, effective launch config resolver
│   │   ├── ProfileRepository.h / .cpp   # Persistent unified profile CRUD, isolated game dirs, disk mod/world/pack scanning, install_state & last_played_at persistence
│   │   ├── MockData.h / .cpp            # Remaining prototype mock datasets (catalog, presets, servers, backups) + read-only Linux probes
│   │   └── AppState.h / .cpp            # Reactive central state coordinating all real repositories/services + isolated QSettings
│   ├── theme/                           # Dark (default), Light, System themes + QSS
│   ├── widgets/                         # ProfileMediaManager, IconFactory, Badge, LogViewerWidget, ServerResourceGraphWidget, TrayManager
│   ├── dialogs/                         # CreateInstanceDialog (real loader version selector), InstanceVersionEditorDialog (real loader editing + confirmation + manual mod JAR import), JavaInstallDialog, DownloadsManagerDialog, etc.
│   ├── pages/                           # ONLY 4 permanent top-level pages (HomePlayPage, ContentBrowserPage, LocalServersPage, SettingsPage)
│   └── mainwindow/                      # 4-tab sidebar + persistent bottom launch panel (real Install/Play/Cancel/Stop Game + distinct loader phases)
└── tests/
    └── test_models.cpp                  # 32-suite automated persistence, migration, account, Java, Fabric, Forge, NeoForge, processor, Vanilla regression & safety suite
```

---

## 2. Unified Mod Loader Pipeline & Official Metadata Sources

All three mod loaders reuse the exact same `MinecraftMetadata`, `DownloadManager`, `ArchiveExtractor`, `MinecraftLaunchBuilder`, `MinecraftLauncherService`, `JavaRuntimeService`, `JavaInstallerService`, `ProfileRepository`, and `DataPaths` infrastructure:

| Loader | Official Metadata & Artifact Sources | Supported Formats | Installation & Launch Strategy |
|---|---|---|---|
| **Fabric** | `https://meta.fabricmc.net/v2/versions/loader/<mc>`<br>`https://meta.fabricmc.net/v2/versions/loader/<mc>/<ver>/profile/json`<br>`https://maven.fabricmc.net/` | All Fabric-supported Minecraft versions (`1.14+` including `1.21.1`) | Downloads & caches `profile/json`, merges overlay (`KnotClient` + ASM/Mixin/Intermediary/Fabric Loader replacing conflicting Vanilla ASM in-place), downloads shared libraries once, launches directly without installer processors. Does **not** silently bundle Fabric API. |
| **Forge** | `https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json`<br>`https://maven.minecraftforge.net/net/minecraftforge/forge/maven-metadata.xml`<br>`https://maven.minecraftforge.net/net/minecraftforge/forge/<mc>-<ver>/forge-<mc>-<ver>-installer.jar` (+ `.sha1`) | Modern `spec >= 1` installers (`Minecraft 1.13–1.21.x`, prioritized & verified on **`1.20.1`**). Historical `<= 1.12.2` pre-`spec 1` Forge formats are explicitly detected and honestly reported as unsupported. | Downloads & SHA-1 verifies official `-installer.jar`, extracts & caches `install_profile.json` + `version.json`, merges `BootstrapLauncher` overlay (`skipVanillaClientJarOnClasspath = true`), downloads installer tool libraries only when generated outputs are missing, executes client processors (`MCP_DATA`, `DOWNLOAD_MOJMAPS`, `MERGE_MAPPING`, `jarsplitter`, `ForgeAutoRenamingTool`, `binarypatcher`) via structured `QProcess`, verifies SHA-1 of `PATCHED`/`MC_SLIM`/`MC_EXTRA`, and skips processors completely on subsequent warm/offline launches. |
| **NeoForge** | `https://maven.neoforged.net/releases/net/neoforged/neoforge/maven-metadata.xml`<br>`https://maven.neoforged.net/releases/net/neoforged/neoforge/<ver>/neoforge-<ver>-installer.jar` (+ `.sha1`) | Modern `spec >= 1` NeoForge (`Minecraft 1.20.2+`, verified on **`1.21.1`**, plus `26.x` versioning). Distinct metadata, coordinates, compatibility rules, and cache paths from Forge. | Reuses `ForgeInstallerProcessor` with NeoForge-specific coordinates (`net.neoforged:neoforge`, `net.neoforged:neoform`, `AutoRenamingTool`), executes all 6 client processors, validates `PATCHED`/`MC_EXTRA`/`MC_SRG`/`MC_SLIM`, and reuses shared MC `1.21.1` assets cleanly alongside Fabric `1.21.1`. |

---

## 3. Shared Immutable Cache vs Per-Profile Isolation

| Store | Path | Reuse & Safety Guarantees |
|---|---|---|
| **Shared Immutable Minecraft Cache** | `<dataRoot>/shared/{versions,libraries,assets,log_configs}/` | Original Vanilla `<mc>.jar` is **never modified or overwritten**. Shared across Vanilla, Fabric, Forge, and NeoForge profiles. |
| **Shared Loader Metadata, Installers & Generated Outputs** | `<dataRoot>/shared/loaders/{fabric,forge,neoforge}/{meta,profiles,installers,generated}/`<br>Generated patched JARs stored at version-scoped Maven coordinates inside `shared/libraries/` | Different loader versions never overwrite each other (`1.20.1-47.4.28` vs `21.1.268`). Valid cached outputs skip processors completely (`0 B` downloaded, `0` processors re-run). |
| **Launcher-Managed Java Runtimes** | `<dataRoot>/shared/java/` | Verified Eclipse Adoptium Temurin JREs (e.g. Temurin Java 17 for Forge `1.20.1`); system Java is never altered. |
| **Per-Profile Mutable Data** | `<dataRoot>/profiles/<uuid>/{game,natives,logs}/` | Isolated `mods/`, `saves/`, `config/`, `options.txt`, `resourcepacks/`, `shaderpacks/`, `crash-reports/`, `natives/<mcVer>/`, `logs/latest.log`. Verify / Repair and loader edits **never** delete or overwrite mutable user files. |

---

## 4. Loader-Aware Java Compatibility (`MinecraftVersionService` + `MinecraftMetadata`)

- **Forge on Minecraft `1.18–1.20.4` (including `1.20.1`):** Strictly requires **Java 17** (`minMajor=17, maxMajor=17`) because Forge `ModLauncher` / `Mixin` fails on Java 21+. Refuses to blindly pick system Java 21/25/27 and offers verified Eclipse Adoptium Temurin Java 17 installation via explicit confirmation.
- **Forge / NeoForge on Minecraft `1.20.5–1.21.x` (including `1.21.1`):** Strictly selects **Java 21** (`minMajor=21, maxMajor=21`) rather than blindly picking system Java 25/27.
- **Fabric:** Honors Mojang per-version `javaVersion.majorVersion` and upgrades `minMajor` if Fabric `launcherMeta.min_java_version` is stricter.

---

## 5. Prism Launcher Technical Reference & Attribution

Official Prism Launcher (`https://github.com/PrismLauncher/PrismLauncher`) commit **`5c7ad67daa624687dc9a2e798f498af0082216fb`** (GPL-3.0-only / MultiMC Apache-2.0 heritage) was studied in a separate read-only checkout (removed after verification). Zero Prism credentials, API secrets, or verbatim upstream source files were copied into `hikoLauncher`.

- **Studied Patterns Adapted in Milestone 2.2–2.3:**
  - `launcher/minecraft/LaunchProfile.cpp` (`applyLibrary`) — Maven `group:artifact[:classifier]` library deduplication & conflict replacement (preventing duplicate ASM/Guava/Log4j JARs on `-cp`).
  - `launcher/minecraft/Rule.cpp`, `ExtractNatives.cpp`, `AssetsUtils.cpp`, `MinecraftInstance.cpp`, `MinecraftAccount.cpp` — Platform rules, safe native extraction, shared asset layouts, argument building, and RFC 4122 UUIDv3 offline identity.

---

## 6. Planned Next Milestone (Milestone 2.4+)

- Real Microsoft OAuth authentication.
- Live Modrinth & CurseForge content provider integrations, deterministic mod dependency resolution, and modpack installation.
- Real local dedicated Minecraft server `QProcess` hosting and backup archiving.
