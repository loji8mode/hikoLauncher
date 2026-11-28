# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-11-28  
**Current Milestone:** Milestone 1 — Complete GUI Foundation (`v0.1.0-gui`)  
**Status:** Complete & Verified — Awaiting User Visual Review & Feedback

## Verified Build & Test Results

- **Environment:** Arch Linux, X11 (KohikoDE / kohikoWM), AMD Ryzen 3 3200G, NVIDIA GeForce RTX 3060 12 GB, 16 GB RAM
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake 4.5.1, Ninja, Qt 6.12.0
- **Build Command:** `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4`
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:** `ctest --test-dir build --output-on-failure`
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed (0.01 sec)`

## Real GUI Testing Performed

1. **Live X11 Launch:** Verified native application startup, window rendering, and system tray integration on `DISPLAY=:0`.
2. **Automated Visual Tour (`--screenshot-tour`):** Captured and visually inspected 20 real Qt screenshots across:
   - All 9 main pages in Dark Theme (`Home / Play`, `Minecraft Versions`, `Instances`, `Content Browser`, `Templates`, `Local Servers`, `Downloads & Tasks`, `Backups`, `Settings` [Content Sources & Java/Performance])
   - Key secondary dialogs (`VersionSelectorPopup`, `InstanceVersionEditorDialog` Mods tab, `ServerManagerDialog` Console tab, `ServerModAnalysisDialog`)
   - Light Theme verification (`Home / Play` and `Local Servers`)
   - All 4 target desktop resolutions (`1280×720`, `1366×768`, `1600×900`, `1920×1080`)
3. **Visual Issues Found & Fixed During Inspection:**
   - Escaped all literal `&` characters as `&&` in `QPushButton` and `QTabWidget::addTab` labels to eliminate Qt mnemonic underscores (`_`).
   - Fixed Linux procfs reading (`readAll()`) for `/proc/meminfo` and `/proc/cpuinfo` so actual host RAM and CPU display accurately.
   - Upgraded `Badge` to theme-aware QSS properties (`[badgeTone="..."]`) so Dark and Light themes both maintain high contrast on live switch.
   - Refined table selection styling, slimmed RAM progress bars with external readable percentages, decluttered the Versions toolbar via `More Actions ▾`, enabled word wrapping on the Local Servers resource summary, and adjusted column widths in `ServerModAnalysisDialog` and `Content Sources`.

## Known Limitations (Intentional for Milestone 1)

- All Minecraft launching, downloading, mod installation, Microsoft authentication, local server execution, backup archiving, and self-updating are interactive mocks clearly labeled in the UI.
- Under tiling window managers (such as KohikoWM) when tiled narrower than ~900px, wide horizontal toolbars in some pages may clip unless given standard desktop width (≥ 1024px minimum size).
- The hikoLauncher logo (`assets/icons/hikolauncher-logo.svg`) is a clean temporary vector placeholder ready to be swapped when a final logo asset is supplied.
- Screenshot gallery items in `ContentDetailDialog` are mock placeholder boxes until live provider media caching is implemented.
