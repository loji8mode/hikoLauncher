# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-06  
**Current Milestone:** Milestone 3.4 — Accurate Minecraft Skin Rendering and Missing Dependency Installation (`v0.3.4`)  
**Status:** Complete, Automated-Tested (**107 Suites + 180-File Benchmark**), Live End-to-End Verified on Arch Linux (**5 Real Minecraft Launches** across Fabric `26.3`, Fabric `1.21.1` [Classic + Slim asymmetric skins + shared dependency + conflict protection], Forge `1.20.1`, and NeoForge `1.21.1`), Visually Inspected (**10 Screenshots** including pixel-for-pixel Preview vs Real In-Game Third-Person Skin Comparisons), & Gitleaks-Audited — Ready for User Review Before Milestone 4.0

---

## 1. Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11, AMD Ryzen 3 3200G (Radeon Vega 8 iGPU), 13.9 GB RAM
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS), `zlib`, `minizip`
- **Build Command:**
  ```bash
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:**
  ```bash
  ctest --test-dir build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` — **107/107 automated suites passed, 0 runtime warnings**:
  - Suites 1–98: All Milestone 2.0–3.3 persistence, accounts, `SIGCHLD` guard, Java discovery/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, Fabric/Forge/NeoForge launching, nested Jar-in-Jar local content analysis, 180-archive benchmark, Modrinth/CurseForge/GitHub/GitLab/Direct HTTPS providers, dependency resolver, journaled transactions, safe updates/pinning, modpacks, presets, and custom local skins retained and passing.
  - Suites 99–102 (**Stage 3.4A — Accurate Skins & Authentic Defaults**):
    - Suite 99: Exact `SkinModelGeometry` verification (32u total height, 8×8×8 Head, 8×12×4 Torso, 4×12×4 Classic vs 3×12×4 Slim arms, 4×12×4 Legs, `+0.5` Hat & `+0.25` Jacket/Sleeve/Pants deformations, exact 6-face UVs including flipped Bottom V).
    - Suite 100: Mojang `DefaultPlayerSkin` UUID hash & version selection (`1.19.3+`/`26.x` 18-entry table vs `<=1.19.2` 2-entry table), in-memory JAR extraction of all 18 official default PNGs, SQLite `v7 → v8` additive migration preserving existing custom skins, and `CustomSkinLoader` sync for explicitly selected standard defaults.
    - Suite 101: Asymmetric pixel-exact 3D Z-buffered rendering checks (`Front`, `Back`, `3/4`, Classic vs Slim width, `Show Outer Layers` toggle, non-stretching 1:1 aspect ratio on extreme portrait/landscape viewports).
    - Suite 102: Legacy `64×32 → 64×64` Mojang UV conversion and honest missing-assets placeholder state (zero synthetic fake Steve fallback).
  - Suites 103–107 (**Stage 3.4B — Browse Missing Dependency Installation**):
    - Suite 103: `MissingDependencyService` deterministic analysis (built-in skips: `minecraft`, `java`, `fabricloader`, `forge`, `neoforge`, `mixinextras`, `fmlcore`, etc.; embedded JARs; Fabric `provides`; already-satisfied; optional deps; disabled-mod detection; incompatible version detection; MC-prefixed & loader-suffixed Modrinth version string normalization `mc26.3-0.9.3-fabric` / `mc1.21.1-0.8.13-fabric`).
    - Suite 104: Single, multi-mod shared, recursive transitive, and version-pin conflict resolution via unified `DependencyResolver` (honoring path-based pins on manually imported mods).
    - Suite 105: Re-enabling compatible disabled dependencies (`EnableDisabledDependency`) without re-downloading + atomic rollback safety on mid-transaction failure.
    - Suite 106: Conservative identity handling (never matching arbitrary mods by display name; honest `Unresolved` reporting) & optional dependency opt-in enforcement.
    - Suite 107: Live running-profile lock enforcement and CurseForge disabled/unconfigured honest reporting.

---

## 2. Live Real-System Verification Matrix (`--verify-m34`, 381.8 s, Exit Code 0)

All live tests were executed in completely isolated `--data-dir` temporary directories inside an isolated `xvfb-run` display (cleaned up afterward), **never modifying** `~/.minecraft`, `~/.tlauncher`, Prism Launcher, `~/.local/share/hikoLauncher-dev` (including existing user profiles), system Java, or `~/.config/kohiko/kohiko.conf`.

| Part | Verification Check | Real Evidence Observed | Result |
|---|---|---|---|
| **1** | **Official Default Minecraft Skin Acquisition (`18/18` PNGs)** | Downloaded official Minecraft `26.3` client JAR via `MinecraftVersionService` + `DownloadManager` into isolated `--data-dir`, extracted all `18/18` authentic PNGs (`wide` & `slim` × `Steve`, `Alex`, `Ari`, `Efe`, `Kai`, `Makena`, `Noor`, `Sunny`, `Zuri`) into `skins/defaults/` | **PASS** |
| **1** | **Visual Skin Preview Verification (5 Sheets/Dialogs)** | Visually inspected `skin_01_authentic_steve_editor.png`, `skin_02_authentic_alex_editor.png`, `skin_03_defaults_showcase.png` (Steve, Alex, Ari, Kai, Noor, Zuri), `skin_04_asymmetric_classic_views_and_layers.png`, and `skin_05_asymmetric_slim_views_and_layers.png` (Front, 3/4, Back, Outer Layers ON/OFF) | **PASS** |
| **2** | **Fabric `26.3` Missing Dependency Install + Browse UI + Real Launch** | Imported Iris `1.12.3+mc26.3` alone (`Missing Dep` detected, `Install Missing Dependencies (1)` button active) → confirmed plan in `MissingDependenciesDialog` (`Sodium mc26.3-0.9.3-fabric`, `1.83 MB`, Modrinth) → installed transactionally → status cleared to `2/2 Compatible` → captured `browse_01..03` → launched real Minecraft `26.3` Fabric (`Iris` + `Sodium` loaded cleanly) | **PASS** |
| **3** | **Fabric `1.21.1` Shared Dependency + Conflict Safety + Real In-Game Asymmetric Classic & Slim Skins** | Imported Iris + Reese's Sodium Options without Sodium → resolved single shared `Sodium 0.8.13+mc1.21.1` → cleared to `Compatible`. Injected synthetic conflicting mod (`sodium >=99.0.0`) → conflict blocked cleanly with existing mods & config untouched. Launched real Minecraft `1.21.1` twice with `CustomSkinLoader` (`HikoAsymC` Classic 4px & `HikoAsymS` Slim 3px) → captured unobstructed head-to-toe front third-person F5/F2 screenshots (`in_game_01_asymmetric_classic_comparison.png`, `in_game_02_asymmetric_slim_comparison.png`) matching preview **pixel-for-pixel** | **PASS** |
| **4** | **Forge `1.20.1` Missing Dependency Install + Real Launch** | Imported Waystones Forge `1.20.1` without Balm → detected missing Balm → auto-installed `balm-forge-1.20.1-7.3.44.jar` via `MissingDependenciesDialog` → cleared to `Compatible` → launched real Minecraft `1.20.1` Forge (Managed Java 17) cleanly | **PASS** |
| **5** | **NeoForge `1.21.1` Missing Dependency Install + Real Launch** | Imported Waystones NeoForge `1.21.1` without Balm → detected missing Balm → auto-installed compatible NeoForge Balm → cleared to `Compatible` → launched real Minecraft `1.21.1` NeoForge (System Java 21) cleanly | **PASS** |

---

## 3. Root Causes Diagnosed & Fixed in Milestone 3.4

1. **Inaccurate `v0.3.3` Skin Preview & Fake Default Steve:**
   - **Root cause:** `v0.3.3` generated a synthetic hand-drawn Steve fallback (`buildDefaultSteveSkin()`), used approximate box geometry with misaligned outer layer offsets and inverted Bottom-face V UVs, and used `QPainter::drawImage` with per-face affine/projective transforms without a per-pixel Z-buffer (producing visible overlap artifacts, blurred/distorted sampling, and broken hollow outer layers).
   - **Fix:** Removed the synthetic Steve generator entirely; extracted authentic official Minecraft textures from official client JARs; defined exact Minecraft Java Edition `PlayerModel` geometry and `ModelPart$Cube` 6-face UVs in `SkinModelGeometry.h`; and replaced the renderer with a pure-C++20 perspective-correct software Z-buffered 3D rasterizer with nearest-neighbor sampling and double-sided outer layers.
2. **Real Modrinth MC-Prefixed / Loader-Suffixed Version Constraints (Caught Live!):**
   - **Root cause:** Real Modrinth projects such as Sodium publish `version_number` as `mc26.3-0.9.3-fabric` and `mc1.21.1-0.8.13-fabric` while dependent mods (Iris, Reese's Sodium Options) declare Fabric constraints like `>=0.9.3-`, `0.8.x`, or `=0.8.13+mc1.21.1`.
   - **Fix:** Updated `DependencyResolver::satisfiesVersionConstraint()` to strip leading `mc<ver>-` prefixes and trailing loader suffixes (`-fabric`, `-forge`, `-neoforge`, `-quilt`) cleanly during SemVer comparison (regression-tested in Suite 103).

---

## 4. Known Remaining Limitations (Honest)

- **CurseForge Live API:** Official CurseForge API application is still pending; CurseForge dependency resolution and downloads are implemented and unit-tested, and activate immediately once a personal API key is entered in **Settings → Content Sources**.
- **Unmapped Obscure Manually-Imported Mod IDs:** If a manually imported JAR has no provider attribution, no Modrinth SHA-512 match, and depends on an obscure mod ID not present in the canonical library registry, `hikoLauncher` honestly reports that dependency as **Unresolved** rather than guessing an arbitrary mod by display name.
- **Vanilla Custom / Overridden Default Local Skins:** Unmodded Vanilla Minecraft natively renders Mojang's automatic UUID default skin and cannot render custom or overridden local skins without a mod loader; `hikoLauncher` communicates this honestly.
- **Multiplayer Skin Visibility:** Custom and explicitly overridden default skins via `CustomSkinLoader` (`LocalSkin`) are guaranteed locally in singleplayer and on the local client, but are not guaranteed to be visible to other players on external multiplayer servers.
- **Scheduled for Milestone 4.0+:** Real local dedicated Minecraft server `QProcess` hosting, automated backup archiving, and Microsoft OAuth authentication.
