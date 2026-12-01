# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-01  
**Current Milestone:** Milestone 2.3 — Fabric, Forge and NeoForge Support (`v0.2.3`)  
**Status:** Complete, Automated-Tested (32 Suites), Live End-to-End Verified across **Fabric `1.21.1`**, **Forge `1.20.1`**, **NeoForge `1.21.1`**, and **Vanilla `1.21.4` Regression**, & Visually Inspected — Awaiting User Review & Approval

## Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (`DISPLAY=:0`, `XDG_CURRENT_DESKTOP=Kohiko`), AMD Ryzen 3 3200G, NVIDIA GeForce RTX 3060 12 GB, 13,903 MB RAM detected
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS)
- **Build Command:**
  ```bash
  cd /home/nelyvant/hikoLauncher && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:**
  ```bash
  ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` in **`0.43s`** (all **32 automated suites** passed with zero runtime warnings):
  - Suites 1–23: Milestone 2.0, 2.1 & 2.2 persistence, migration, accounts, Java discovery/probing/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, `ArchiveExtractor`, `MinecraftLaunchBuilder`, crash diagnostics & repair safety.
  - Suites 24–26 (Milestone 2.3A): Fabric Meta parsing, unsupported MC version handling, offline disk cache, component overlay merging & library conflict replacement (`ASM 9.10.1` replacing `ASM 9.6`), mod-dependency & Mixin crash classification, Fabric profile persistence.
  - Suites 27–29 (Milestone 2.3B): Forge `maven-metadata.xml` + `promotions_slim.json` parsing, `ForgeInstallerProcessor` (`spec >= 1` parsing, server-side skip, legacy pre-`spec 1` rejection, JAR manifest `Main-Class` with line continuations, `{VAR}`/`[maven]`/`/data/*` resolution & path-traversal blocking), strict Forge `1.20.1` Java 17 compatibility enforcement.
  - Suites 30–32 (Milestone 2.3C): NeoForge Maven metadata & MC version prefix mapping (`1.21.1` → `21.1.`, `1.21` → `21.0.`, `26.3` → `26.3.0.`), offline cache, NeoForge `21.1.268` `BootstrapLauncher` overlay merge & strict Java 21 selection, Vanilla `1.21.4` launch regression suite.

## Mandatory Live Real-Game Verification Matrix (Arch Linux / KohikoDE)

All live tests were executed sequentially in an isolated `--data-dir /tmp/hiko-m23-live` directory (never modifying `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or `~/.config/kohiko/kohiko.conf`):

| Target | Loader Version & Source | Java Used | Download Size (Delta) | Cold Install / Cold Total | Warm Launch | Offline Relaunch | Shared Reuse (2nd Profile) | Test Mod Loaded & Evidence | Targeted Repair |
|---|---|---|---|---|---|---|---|---|---|
| **Fabric `1.21.1`** | **`0.20.1`** (Latest Stable, `meta.fabricmc.net` — 255 versions) | System OpenJDK `21.0.13.1` | `889 MB` cold (`3,956` files incl. MC `1.21.1` assets + Fabric `~3.5 MB`) | ~`100s` cold download; `14.7s` warm | **`15.8s`** (`0.7s` verify) | **`16.6s`** (`0 B`, `sawLithium=true`) | **`0 B`**, `3,956` reused in **`0.7s`** | **`lithium-fabric-0.15.4+mc1.21.1.jar`** (`778.8 KB`, Modrinth CDN): `Loading 5 mods: - fabricloader 0.20.1, - lithium 0.15.4+mc1.21.1` | Corrupted `fabric-loader-0.20.1.jar` → `1` file (`1.9 MB`) repaired in `1.3s`; world & mod intact |
| **Forge `1.20.1`** | **`47.4.28`** (Recommended, `promotions_slim.json` + `maven.minecraftforge.net` — 138 versions) | **Managed Temurin Java `17.0.21.1`** (`shared/java/`, strictly enforced over system Java 21/25/27) | `100.2 MB` delta (`3,693` files + SHA-1 verified installer JAR + 6 client processors) | **`31.9s`** install+procs / **`54.8s`** cold total | **`24.9s`** (`0.68s` verify, **0 procs re-run**) | **`23.0s`** (`0 B`, **0 procs re-run**, `sawFerriteCore=true`) | **`0 B`**, `3,660` reused + generated outputs valid in **`0.6s`** | **`ferritecore-6.0.1-forge.jar`** (`120.2 KB`, Modrinth CDN): `Found mod file ferritecore-6.0.1-forge.jar of type MOD` + `MinecraftForge v47.4.28 Initialized` | Corrupted `PATCHED` client JAR → `0 B` downloaded, 6 procs regenerated in `15.3s`; world & mod intact |
| **NeoForge `1.21.1`** | **`21.1.268`** (Latest Stable, `maven.neoforged.net` — 263 versions) | System OpenJDK `21.0.13.1` (strictly enforced over Java 25/27) | `17.0 MB` delta (reused all MC `1.21.1` assets from Fabric; `4,006` files + 6 client processors) | **`24.0s`** install+procs / **`46.0s`** cold total | **`21.7s`** (`0.71s` verify, **0 procs re-run**) | **`22.5s`** (`0 B`, **0 procs re-run**, `sawFerriteCore=true`) | **`0 B`**, `3,984` reused + generated outputs valid in **`0.7s`** | **`ferritecore-7.0.3-neoforge.jar`** (`118.7 KB`, Modrinth CDN): `Reloading ResourceManager: vanilla, mod_resources, mod/ferritecore, mod/neoforge` | Corrupted `PATCHED` client JAR → `0 B` downloaded, 6 procs regenerated in `20.9s`; world & mod intact |
| **Vanilla `1.21.4`** (Regression) | Pure Vanilla (`piston-meta.mojang.com`) | System OpenJDK `21.0.13.1` | `408.8 MB` delta (`4,113` files) | **`53.0s`** install / **`67.6s`** cold total | Verified (`12.5s` M2.2) | **`14.2s`** (`ready=true`) | **`0 B`**, `4,113` reused in **`0.5s`** | Pure Vanilla (`IsViewable`, `gui.png-atlas`) + GUI `Open Data Folder` button visibly opened PCManFM (`winId=0x3e000aa`) | Corrupted `client-1.21.2.xml` → `1` file (`1.0 KB`) repaired in `0.6s`; world intact |

### Visually Inspected Screenshots
- **Milestone 2.3A (Fabric):** [`archives/screenshots-m2.3a/`](archives/screenshots-m2.3a/) (`01_m23a_fabric_main_menu.png` through `05_m23a_fabric_home_installed.png`)
- **Milestone 2.3B (Forge):** [`archives/screenshots-m2.3b/`](archives/screenshots-m2.3b/) (`01_m23b_forge_main_menu.png` showing `Forge 47.4.28 / Minecraft 1.20.1 / MCP 20230612.114412 / 2 mods loaded` through `05_m23b_forge_home_installed.png`)
- **Milestone 2.3C (NeoForge):** [`archives/screenshots-m2.3c/`](archives/screenshots-m2.3c/) (`01_m23c_neoforge_main_menu.png` showing `Minecraft 1.21.1 / NeoForge 21.1.268 (2 mods)` through `05_m23c_all_loaders_home.png` showing all 3 loaders installed side by side)

## Known Limitations (Intentional for Milestone 2.3)

- **Historical Pre-`spec 1` Forge (`<= 1.12.2`):** Legacy Forge installers predating `spec: 1` (`install_profile.json` without `spec: 1` / `LaunchWrapper` format) are explicitly detected and honestly reported as unsupported in Milestone 2.3. Modern `spec >= 1` Forge (`1.13–1.21.x`, including `1.20.1` and `1.21.1`) and NeoForge (`1.20.2+`, including `1.21.1`) are fully supported.
- **Manual Mod Installation Only:** Online Modrinth/CurseForge browsing, automatic mod downloading, dependency resolution, and modpack installation are intentionally excluded from Milestone 2.3 (scheduled for Milestone 2.4+).
- **Offline Local Accounts Only:** Real Microsoft OAuth authentication remains deferred to a future milestone.
- **KohikoDE Workspace Note:** On hosts where `kohiko.conf` routes `Minecraft* 1.21.1` / `Minecraft* 1.20.1` to a specific workspace (e.g. Workspace 3), GLFW waits until that workspace is focused to map the OpenGL window — normal KohikoDE tiling behavior; `hikoLauncher` never modifies KohikoDE configuration files.
