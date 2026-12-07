# AGENTS.md — hikoLauncher Development Guidelines

Guidelines for any developer or AI coding agent continuing work on **hikoLauncher**.

## 1. Golden Rules

1. **Permanent Local Storage:** Work directly in the repository working tree (`~/hikoLauncher`). Never keep the only copy in temporary directories or sandboxes.
2. **Data Safety (§45):** Never read/write/modify `~/.minecraft`, `~/.tlauncher`, or any existing Prism Launcher data for testing. Keep all development data isolated in `~/.local/share/hikoLauncher-dev` and `QSettings("hikoLauncher-dev", "hikoLauncher-gui")`.
3. **Honest Status Representation:** Never present mock functionality as real backend implementation. Keep `FEATURE_MATRIX.md` accurate.
4. **Zero Excluded Features (§44):** Never add advertisements, news feeds, promo banners, AI assistants, AI dependency resolution, social/chat systems, cloud sync, Imgur uploaders, telemetry, or crypto features.
5. **EULA Integrity (§29):** Never automatically accept the Minecraft EULA (`eula=true`) on the user's behalf.
6. **World Safety (§16):** Never require selecting a world before pressing Play; never silently delete, overwrite, or migrate save data.
7. **Git Hygiene (§47):** Never reset, discard, or force-overwrite user work. Do not push to any remote without explicit user permission. Create clean local Git checkpoints after verified milestones.

## 2. Tech Stack & Conventions

- **Language:** C++20 (`-Wall -Wextra`, aim for zero warnings)
- **GUI Framework:** Native Qt 6 Widgets (no Electron, no Chromium, no web wrappers)
- **Build System:** CMake + Ninja (`build/` is gitignored)
- **Qt Mnemonic Rule:** Always escape literal ampersands as `&&` in `QPushButton` and `QTabWidget::addTab` labels (e.g., `"Downloads && Tasks"`, `"Java && Memory"`).
- **Procfs Rule:** Always use `readAll()` rather than `QTextStream::atEnd()` when reading `/proc/meminfo` or `/proc/cpuinfo` on Linux.
- **Theme Rule:** Keep all colors centralized in `src/theme/ThemeManager.cpp` and use dynamic QSS properties (like `Badge`'s `badgeTone`) so Dark, Light, and System themes stay consistent.

## 3. Verification Before Checkpoints

1. `cmake --build build -j4` completes with zero errors and zero warnings.
2. `ctest --test-dir build --output-on-failure` passes 100%.
3. Visually verify GUI rendering across Dark Theme, Light Theme, and resolutions `1280×720`, `1366×768`, `1600×900`, and `1920×1080`.
4. Update `DEVELOPMENT_STATUS.md`, `FEATURE_MATRIX.md`, `CHANGELOG.md`, and `HANDOFF.md`.
