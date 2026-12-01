# Changelog

## [0.1.1-gui] — 2026-12-01 — Milestone 1.1: Complete GUI & UX Redesign

### Changed
- **Simplified 4-Tab Navigation:** Reduced permanent left sidebar strictly to **Home / Play**, **Browse**, **Local Servers**, and **Settings** — removing redundant top-level pages while preserving all functionality contextually.
- **Persistent Bottom Launch Panel:** Added compact bottom launch bar visible across all pages featuring clickable **Active Account** (navigates directly to **Settings → Accounts**), selected profile summary, live launch progress/cancel/stop states, compact **Downloads** manager button, and main **Play / Install** action.
- **Unified Profile Model & Home / Play Redesign:** Unified ordinary Minecraft versions, custom profiles, and installed modpacks into one profile library (`All`, `Versions`, `Custom`, `Modpacks` filters, search, `+ New`, full context menu) paired with a prominent responsive **Cover Image Preview** and **Edit** button.
- **Browse Redesign:** Added top destination profile selector (with `+ New Profile` creation directly from Browse), integrated **Presets** controls (select, apply with preview, create, capture from profile/selection, edit, rename, duplicate, import, export, delete), prominent category tabs (`Mods`, `Shaders`, `Resource Packs`, `Modpacks`, `More ▾`), compact filter popup, and a **simultaneous right-hand Installed Content panel** with independent category tabs and individual/bulk compatible-update simulations preserving Minecraft version & loader.
- **Ready-Made Modpacks:** Installing a modpack from Browse now automatically creates a new independent profile in the Home / Play library rather than overwriting an existing profile.
- **Local Servers Redesign:** Replaced oversized server cards with a compact server list (`Start/Stop`, `Restart`, `Edit`, `⋯` context menu) paired with a live **Minecraft Servers Usage** dual-series graph (`ServerResourceGraphWidget`: green combined server CPU %, pink combined server RAM MB, running count, and history).
- **Server Mod Import & Editor:** Added `ServerModImportDialog` supporting importing all applicable or individual mods from existing profiles/modpacks, from presets, or from local `.jar` files, wired into both `CreateServerWizard` and `ServerManagerDialog`.
- **Two-Pane 15-Category Settings:** Added dedicated **Language** category and full **inline Accounts management** directly inside **Settings → Accounts**, plus direct access to `DownloadsManagerDialog` and `BackupManagerDialog`.
- **Visual Polish:** Fixed `AccentPreset` enum-to-combobox alignment so Mint Green is properly used for primary actions and active states while Sakura Pink serves as complementary accent; added `#MiniBtn` / `#MiniPrimaryBtn` styles and `ResponsiveProfileList` for crisp rendering across `1280×720` to `1920×1080` in Dark and Light themes.

### Removed
- Superseded top-level page files (`VersionsPage`, `InstancesPage`, `TemplatesPage`, `DownloadsTasksPage`, `BackupsPage`), `VersionSelectorWidget`, and standalone `AccountManagerDialog` (preserved in Git tag `milestone-1-gui`).

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Native C++20 / Qt 6 Widgets desktop application (`hikoLauncher`) and widget-free static core library (`hiko_core`) with CMake + Ninja build system.
- Centralized `ThemeManager` with Dark (default), Light, and System themes using the White / Mint Green (`#72D6A0`) / Sakura Pink (`#E99ABB`) visual identity.
- Initial 9-page GUI foundation, reusable components, dialogs, mock datasets, isolated `QSettings`, read-only Linux system & JVM probes, tray integration, unit tests, and automated visual verification.
