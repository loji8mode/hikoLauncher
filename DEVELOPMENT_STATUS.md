# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-01  
**Current Milestone:** Milestone 2.1 — Real Account and Java Management (`v0.2.1`) + KohikoDE Directory-Opening Fix  
**Status:** Complete, Automated-Tested, Live-Verified, & Visually Inspected — Awaiting User Review & Approval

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
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` (all **17 automated suites** passed with zero runtime warnings):
  - Suites 1–10: Milestone 2.0 empty startup, Mojang manifest validation/caching/error preservation, multi-profile same-version creation, independent Home/Browse selection, rename, isolated duplication, custom media + corrupt image rejection, restart/offline/network-failure fallback, safe deletion & symlink/path-traversal refusal, corrupt SQLite preservation.
  - Suite 11: Real SQLite migration from Schema v1 (`v0.2.0`) → Schema v2 (`v0.2.1`) preserving existing profiles, selections, and backfilling Java/JVM overrides.
  - Suite 12: Real local account username validation, CRUD, stable UUIDs, default/active persistence across restart, per-profile overrides, and safe cleanup of deleted account references.
  - Suite 13: Java version parsing (`1.8.0_432`, `17.0.13+11`, `21.0.13.1+2`, `25.0.5.1`, `27-ea`), missing/non-executable/broken Java probing, canonical deduplication, and real Linux JVM scan.
  - Suite 14: Official Mojang per-version `javaVersion` caching (`mc_version_java_reqs`) vs documented fallback rules, automatic selection preferring exact required major (refusing to silently pick incompatible JVMs), manual incompatibility warning, and offline persistence.
  - Suite 15: Memory recommendations, `min > max` rejection, >70% heap warning, structured JVM argument tokenization, isolated settings persistence, and effective launch configuration resolution.
  - Suite 16: Adoptium API v3 offer parsing, offline error handling, and tar archive security validator blocking `../` traversal, absolute paths, absolute symlinks, and escaping relative symlinks.
  - Suite 17: Centralized `DirectoryOpener` missing-path rejection and `.desktop` `Exec=` parsing with spaces and Unicode paths.

## Real Host Verification Results

1. **Detected Real Java Runtimes on This Arch Linux Host (Deduplicated):**
   - `27.0.1.1` (Major 27, Arch Linux, `x86_64`, System, Valid) — `/usr/lib/jvm/java-27-openjdk/bin/java`
   - `25.0.5.1` (Major 25, Arch Linux, `x86_64`, System, Valid) — `/usr/lib/jvm/java-25-openjdk/bin/java`
   - `21.0.13.1` (Major 21, Arch Linux, `x86_64`, System, Valid) — `/usr/lib/jvm/java-21-openjdk/bin/java`
   - Symlink duplicates (`/usr/bin/java`, `/usr/lib/jvm/default/bin/java`) cleanly collapsed to canonical entries.
2. **Real Verified Launcher-Managed Java Installation Test (Isolated Temp Dir):**
   - **Source:** Official Eclipse Adoptium API v3 → `https://github.com/adoptium/temurin8-binaries/releases/download/jdk8u514-b01/OpenJDK8U-jre_x64_linux_hotspot_8u514b01.tar.gz`
   - **Runtime:** Eclipse Adoptium (Temurin) `8.0.514+1` (`jdk8u514-b01`), `41,870,390 bytes` (`39.9 MB`)
   - **SHA-256 Verified:** `b3e38dc60261a548fe83d297bf6faf7880f1b84f7d48e5741f3c6f3c3021cd4d` (exact match)
   - **Result:** Passed safe tar listing validation, extracted into `shared/java/temurin-8-8.0.514_1/`, probed `bin/java`, registered in SQLite as `LauncherManaged`, auto-selected as compatible for MC `1.12.2`, and cleanly deleted by `removeManagedJava()` (`disk_cleaned=true`).
3. **Real KohikoDE PCManFM Directory-Opening Fix & Live Verification:**
   - **Root Cause Found:** Under KohikoDE, `systemd --user` lacks `DISPLAY` / `XAUTHORITY`. Qt 6's `QDesktopServices::openUrl()` called `org.freedesktop.portal.Desktop`, which spawned `pcmanfm.desktop` inside `systemd --user` without `DISPLAY`, causing PCManFM to crash with `Cannot open display:` while `openUrl()` falsely returned `true`.
   - **Fix Verified Live on `DISPLAY=:0`:** `DirectoryOpener::openDirectory("/tmp/hiko-kohiko-verify/Sakura Profile — Сакура 26.3")` resolved `pcmanfm.desktop` via XDG MIME, launched `/usr/bin/pcmanfm` directly inheriting `hikoLauncher`'s `DISPLAY=:0` with structured `QProcess` arguments, and visibly opened X11 window `0x3c00007 "Sakura Profile — Сакура 26.3" ("pcmanfm" "Pcmanfm") 625x484`.
4. **Live X11 Visual Verification (`archives/screenshots-m2.1/`):**
   - Visually inspected all 9 Milestone 2.1 screenshots covering empty Accounts state, real created accounts + bottom dock, detected real Linux Java runtimes & global memory settings, Eclipse Adoptium Java Install Dialog (fixed `QLabel` rich-text height so the `SHA-256` line renders cleanly without clipping), Home with real account, Profile Editor Java & Memory (auto-selecting Java 25 for MC `26.3` via cached official Mojang metadata), Profile Editor Launch Arguments + Effective Launch Configuration summary, Settings → Storage (`Schema v2 (Healthy)`), and Light Theme.

## Known Limitations (Intentional for Milestone 2.1)

- Actual Vanilla Minecraft binary/asset/library downloading and real game process launching are scheduled for **Milestone 2.2**.
- Mod loader version metadata and installation (Fabric/Forge/NeoForge) are scheduled for **Milestone 2.3**.
- Real Microsoft OAuth authentication, live content provider downloads, local dedicated server `QProcess` hosting, backup archiving, and self-updating remain honestly marked as pending.
