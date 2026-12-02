# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-02  
**Current Milestone:** Milestone 3.0 — Real Unified Content Browser (`v0.3.0`)  
**Status:** Complete, Automated-Tested (**53 Suites + 180-File Benchmark**), Live End-to-End Verified on Arch Linux / KohikoDE (Real Modrinth Search/Details/Icons/Downloads/SHA-512 Hash Lookup, GitHub Live Releases, Offline Cache, Live Fabric `1.21.1`, Live Forge `1.20.1` Enable/Disable/Re-Enable, Live NeoForge `1.21.1` Enable/Disable/Re-Enable, Live Vanilla `1.21.4` Regression), & Visually Inspected (6 Dark & Light Theme Screenshots) — Awaiting User Review & Approval

## Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (`DISPLAY=:0`, `XDG_CURRENT_DESKTOP=Kohiko`), AMD Ryzen 3 3200G, NVIDIA GeForce RTX 3060 12 GB, 13,903 MB RAM detected
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS), `zlib 1.4`, `minizip 1.4`
- **Build Command:**
  ```bash
  cd /home/nelyvant/hikoLauncher && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:**
  ```bash
  ctest --test-dir /home/nelyvant/hikoLauncher/build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` in **`0.82s`** (all **53 automated suites** passed with **0 runtime warnings**):
  - Suites 1–44: All Milestone 2.0–2.4 persistence, accounts, Java discovery/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, `ArchiveExtractor`, Fabric, Forge, NeoForge, local content management, NBT worlds, security containment, and 180-archive benchmark (`17 ms cold / 14 ms warm`) retained and passing.
  - Suite 45: Additive SQLite schema `v3 -> v4` migration (`provider_api_cache`, `provider_configs`, `project_identity_links`) preserving 100% of existing v3 data, bounded 32 MiB cache eviction, TTL/expired offline reads, and `DownloadManager` streaming SHA-512 verification.
  - Suite 46: `ContentProviderRegistry` lifecycle, owner-only `0600` `provider_secrets.ini` storage, secret redaction, and conservative `CanonicalIdentityMatcher` (never merges by display name; merges only on verified link or identical normalized upstream repo URL).
  - Suite 47: `ContentInstallService` preview, dependency inspection (`Satisfied` / `MissingRequired` / `Embedded` / `IncompatiblePresent`), running-profile lock, and Modpack Milestone 3.2 refusal.
  - Suite 48: `ModrinthProvider` URL/facet construction, deterministic search/details/team/gallery/versions/dependencies parsing, SHA-512 batch `/version_files` matching, and offline cached search.
  - Suite 49: `CurseForgeProvider` URL construction (`gameId=432`, `classId`, `modLoaderType`), unconfigured key `RequiresConfiguration` refusal, search/details/files fixture parsing, HTML `<script>`/`<style>`/`<iframe>` sanitization, strict `allowModDistribution == false` & null `downloadUrl` restriction handling, whitespace-stripped MurmurHash2 fingerprinting, and offline cached reads.
  - Suite 50: `GitHubProvider` URL/shorthand parsing & release asset filtering (drafts/`-sources.jar`/checksums excluded; `UnknownCompatibility` honest), `GitLabProvider` subgroup URL-encoding (`%2F`) & release links, and `DirectUrlProvider` strict HTTPS validation (rejects `http://`, `file://`, credentials, `..`, `.exe`).
  - Suites 51–53: `ContentBrowserManager` multi-provider search coordination, cancellation, best-compatible version scoring, verified provider & alternate-source installed detection, `clearAllCaches()`, collision file preservation (existing file untouched), offline install refusal, and provider priority persistence.

## Mandatory Live Real-System Verification (Arch Linux / KohikoDE)

Executed via `/home/nelyvant/hikoLauncher/build/hikoLauncher --data-dir /tmp/hiko-m30-live --verify-browser <screenshots-dir>` (isolated data directory; KohikoDE workspace saved & restored cleanly; never modifying `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, or `~/.config/kohiko/kohiko.conf`; temporary `/tmp/hiko-m30-live` removed afterward):

| Verification Check | Real Evidence Observed | Result |
|---|---|---|
| **Home / Browse Target Independence** | Home selected `Vanilla 1.21.4` while Browse targeted `Fabric 1.21.1` — confirmed independent in code & visible in `01_m30_browse_modrinth_dark.png` | **PASS** |
| **Modrinth Live Search Latency (Cold vs Cached)** | Search `lithium` (`Fabric 1.21.1`): **`cold = 210 ms`**, **`cached = 0 ms`** (SQLite v4 cache hit, `8` hits) | **PASS** |
| **Modrinth Live Mod Install + Verified Attribution** | Installed `Lithium` (`lithium-fabric-0.15.4+mc1.21.1.jar`) via `ContentInstallService` into `Fabric 1.21.1` → SHA-512 verified, SQLite `provider_id="modrinth"`, `project_id="gvQqBUqZ"`, live `Installed 0.15.4+mc1.21.1` badge synced | **PASS** |
| **Modrinth Live Resource Pack & Shader Pack Installs** | Installed Resource Pack `'Low Fire'` (`Low Fire.zip`) and Shader Pack `'Miniature Shader'` (`miniature-shader-2.19.zip`) into `Fabric 1.21.1` → synced in Home & `InstalledContentService` | **PASS** |
| **Modrinth Live SHA-512 Hash Identification** | Stripped SQLite provider columns on `Lithium`, ran `identifyInstalledContent()` via `POST /v2/version_files` → identified `1` local file and restored attribution | **PASS** |
| **Modrinth Live Connection Test** | `testProviderConnection(Modrinth)` → `OK (148 ms)` | **PASS** |
| **Offline Cached Search & Honest Error** | Offline Mode ON → cached `lithium` search succeeded from SQLite cache; uncached query returned honest offline error | **PASS** |
| **GitHub Live Releases Inspection** | `GitHubProvider` queried `https://api.github.com/repos/CaffeineMC/lithium/releases` → retrieved **24 downloadable releases** with honest unknown-compatibility disclosure | **PASS** |
| **CurseForge Live API Verification** | No personal CurseForge API key configured in host environment (and upstream launcher keys are never reused/extracted). Represented honestly as `Requires Configuration` in Settings → Content Sources; all CurseForge API parsing, HTML sanitization, distribution-restriction guards, and MurmurHash2 fingerprinting verified deterministically in automated **Suite 49** | **Blocked by Configuration (Honest)** |
| **Real Launch #1 — Fabric `1.21.1` + Modrinth Lithium** | Launched real Fabric `0.16.10` + MC `1.21.1` → confirmed `lithium` loaded in real game logs & reached main menu (`Sound engine started` / texture atlas) | **PASS** |
| **Real Launches #2–#4 — Forge `1.20.1` + Modrinth FerriteCore (M2.4 Gap Closure)** | Installed FerriteCore from Modrinth (`Forge 1.20.1`, managed Java 17): **ENABLED** (`ferritecore` loaded) → **DISABLED** (`.jar.disabled`, `ferritecore` NOT loaded) → **RE-ENABLED** (`ferritecore` loaded again) | **PASS** |
| **Real Launches #5–#7 — NeoForge `1.21.1` (`21.1.219`) + Modrinth FerriteCore (M2.4 Gap Closure)** | Installed FerriteCore from Modrinth (`NeoForge 1.21.1`, Java 21): **ENABLED** (`ferritecore` loaded) → **DISABLED** (`.jar.disabled`, `ferritecore` NOT loaded) → **RE-ENABLED** (`ferritecore` loaded again) | **PASS** |
| **Real Launch #8 — Vanilla `1.21.4` Regression** | Installed & launched real Vanilla `1.21.4` → reached main menu cleanly | **PASS** |
| **Visual Inspection (6 Dark & Light Theme Screenshots)** | Visually inspected all 6 screenshots in [`archives/screenshots-m3.0/`](archives/screenshots-m3.0/): Browse Modrinth results Dark & Light (with real icons, `Installed` badge, independent Installed panel), Modrinth Project Details, GitHub Releases Details, Settings → Content Sources, and Home with all 4 profiles synced | **PASS** |

## Bugs Discovered & Fixed During Milestone 3.0 Verification

1. **`DownloadManager::~DownloadManager()` Shutdown Safety:** Destroying `DownloadManager` while network replies were still active could emit signals during teardown; fixed by cleanly disconnecting/aborting replies and removing `.hiko-tmp-*` files silently in the destructor.
2. **`ContentInstallService` Offline Mode Fast-Fail:** Added explicit offline-mode rejection before staging directory setup (caught by Suite 53).
3. **Browse Card Horizontal Overflow:** Initial visual inspection of `01_m30_browse_modrinth_dark.png` revealed `Install`/`Details` buttons overflowing horizontally in the left splitter pane; fixed via `ScrollBarAlwaysOff`, `QSizePolicy::Ignored` container/card sizing, and compact combo widths, then re-captured and re-verified cleanly.

## Known Limitations (Intentional for Milestone 3.0)

- **Automatic Dependency Solver & Online Updates:** Dependencies are inspected and displayed honestly (with clickable `View Dependency`), while automatic recursive installation and automatic individual/bulk updates are scheduled for **Milestone 3.1**.
- **Modpack Installation & Preset Application:** Modpacks can be browsed and inspected, while `.mrpack`/CurseForge modpack installation and Preset downloads are honestly blocked and scheduled for **Milestone 3.2**.
- **CurseForge Live API Key:** Requires a user-supplied personal CurseForge API key in **Settings → Content Sources**.
- **Microsoft OAuth & Local Dedicated Servers:** Remain deferred to future milestones.
