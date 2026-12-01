# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-01  
**Current Milestone:** Milestone 1.1 — Complete GUI & UX Redesign (`v0.1.1-gui`)  
**Status:** Complete & Visually Verified — Awaiting User Review & Approval

## Verified Build & Test Results

- **Environment:** Arch Linux, X11 (`DISPLAY=:0`, `XDG_CURRENT_DESKTOP=Kohiko`), AMD Ryzen 3 3200G, NVIDIA GeForce RTX 3060 12 GB, 16 GB RAM
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake 4.5.1, Ninja, Qt 6.12.0
- **Build Command:** `cd /home/nelyvant/hikoLauncher && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4`
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:** `ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure`
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` (verifies unified profiles, modpack install creating independent profile, compatible updates preserving MC version & loader, preset creation/application, server resource history, and server resource policy refusal)

## Real GUI Testing Performed

1. **Live X11 Launch & Automated Visual Tour (`--screenshot-tour`):** Captured and visually inspected 20 real Qt 6 screenshots on `DISPLAY=:0` under KohikoDE across:
   - All 4 main pages in Dark Theme (`Home / Play`, `Home cover switch`, `Browse`, `Local Servers`, `Settings → Accounts`, `Settings → Appearance`)
   - Key secondary dialogs (`CreateInstanceDialog`, `InstanceVersionEditorDialog`, `ContentDetailDialog`, `ApplyTemplatePreviewDialog`, `CreateServerWizard`, `ServerModImportDialog`, `ServerManagerDialog`, `DownloadsManagerDialog`)
   - Light Theme verification (`Home / Play`, `Browse`, `Local Servers`)
   - Responsive window sizes (`1280×720`, `1366×768`, `1600×900`, `1920×1080`)
2. **Visual Issues Found & Fixed During Live Inspection:**
   - Fixed a `QString::arg` placeholder mismatch in `ThemeManager.cpp` caught on live launch stderr.
   - Fixed an `AccentPreset` enum-to-combobox mismatch in `Models.h` / `SettingsPage.cpp` that caused saved `accentPreset=1` to render primary buttons pink instead of mint green.
   - Added dedicated `#MiniBtn` and `#MiniPrimaryBtn` styles so compact `On`/`Off`, `Update`, and `⋯` buttons render cleanly without horizontal padding truncation.
   - Split the `Settings → Accounts` action buttons into two compact rows to eliminate right-edge clipping and horizontal scrollbars at `1280×720` / `1366×768`.
   - Added `ResponsiveProfileList` (`resizeEvent` viewport width sync) in `HomePlayPage` so profile list badges stay pixel-aligned without clipping across every window resize.

## Known Limitations (Intentional for Milestone 1.1)

- All Minecraft launching, downloading, mod/pack installation, compatible update checking, Microsoft authentication, local server execution, backup archiving, and self-updating are interactive mocks clearly labeled in the UI.
- Real Minecraft libraries, Prism Launcher backend modules, SQLite persistence, live provider APIs, and `QProcess` server hosting are intentionally deferred until Milestone 1.1 is approved.
- The hikoLauncher logo (`assets/icons/hikolauncher-logo.svg`) and default procedural profile covers are replaceable placeholders (custom local image covers already load via the cover picker).
- Screenshot gallery boxes inside `ContentDetailDialog` remain visual placeholders until provider media caching is wired.
