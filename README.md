# hikoLauncher

**hikoLauncher** is a free, open-source, independent, lightweight, native Linux-first Minecraft: Java Edition launcher written in **C++20** and **Qt 6 Widgets** (`GPL-3.0-only`).

> **Unofficial Project Notice:** hikoLauncher is an independent open-source project and is **not** affiliated with, endorsed by, or approved by Mojang Synergies AB or Microsoft Corporation. The primary public edition (`v0.7.0`, `org.hikolauncher.hikoLauncher`) strictly requires an official Microsoft account with verified **Minecraft: Java Edition** ownership.

## Current Release — Official Microsoft Edition & Production Release Preparation (`v0.7.0`, Milestone 7.0)

Building on sealed `v0.6.0` (`milestone-6.0-universal-linux`), `v0.7.0` prepares the primary public edition for production release, Mojang Game Service API review, and long-term maintenance:

1. **Official Microsoft-Only Accounts & Core Ownership Enforcement (`MicrosoftAuthService`, `AccountRepository`, `MinecraftLaunchBuilder`, `MinecraftLauncherService`):**
   - Configured with hikoLauncher's dedicated registered Microsoft Entra public native Client ID (**`2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`**) and RFC 8252 loopback redirect URI (`http://127.0.0.1/oauth/callback`) — **zero embedded client secret**, RFC 7636 PKCE (`S256`), constant-time `state` validation, and zero password collection.
   - Local/offline account creation is removed from the primary edition. Core repository, launch-command builder, and launch-service layers unconditionally enforce verified Microsoft authentication and Minecraft: Java Edition entitlement across GUI, CLI, and imported databases, strip all `-Dminecraft.api.*` overrides, and preserve optional verified offline play exclusively for previously genuinely verified entitled Microsoft accounts.
   - **Non-Destructive `v0.6.0` Migration:** Existing legacy local profiles, Minecraft instances, worlds, mods, presets, dedicated servers, and backups are preserved untouched; legacy local accounts appear read-only with clear Microsoft sign-in migration guidance.
   - **Honest External Blocker:** Real owner authentication with Client ID `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087` reached `api.minecraftservices.com` and returned `HTTP 403 Invalid App Registration` pending Mojang Game Service API review (`docs/MOJANG_APPID_REVIEW_DRAFT.md`). Live production sign-in and authorized gameplay await Mojang approval.
2. **Secure Linux Keyring Storage & Diagnostics (`SecretStore`, [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md)):**
   - Stores Microsoft refresh tokens exclusively in Freedesktop Secret Service (`libsecret-1` — GNOME Keyring, KDE KWallet 6, KeePassXC) or KDE KWallet D-Bus (`Qt6::DBus`), falling back transparently to strict in-memory `SessionOnly` mode (`OPENSSL_cleanse` wiping, zero plaintext disk tokens) with desktop-aware guidance on minimal WMs and custom sessions (e.g. KohikoDE).
3. **Production Multi-Distro Packaging, CI/CD & Maintenance Infrastructure (`archives/packages-m7.0/`, `.github/`):**
   - Built and cross-distribution verified all 13 production artifacts: Universal `GLIBC_2.34` AppImage (`33 MB`), Portable `.tar.gz`, native Arch `.pkg.tar.zst`, AUR `hikolauncher` & `hikolauncher-bin`, GPG-signed custom `pacman` repo, Debian 12 `.deb` (`2.9 MB`), Ubuntu 24.04 LTS `.deb` (`3.3 MB`), Fedora 41 `.rpm` (`2.7 MB`), compact stripped openSUSE Leap 15.6 `.rpm` (`2.9 MB`, down from `54 MB`), Flatpak bundle (`org.hikolauncher.hikoLauncher`) + Flathub-ready manifest, verified source archive, and `SHA256SUMS.txt`.
   - Added GitHub Actions CI (`.github/workflows/ci.yml`), manual maintainer-authorized release workflow (`.github/workflows/release.yml`), Issue Templates, [`docs/INSTALLATION.md`](docs/INSTALLATION.md), [`docs/LINUX_COMPATIBILITY.md`](docs/LINUX_COMPATIBILITY.md), [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md), [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md), [`docs/MOJANG_APPID_REVIEW_DRAFT.md`](docs/MOJANG_APPID_REVIEW_DRAFT.md), and [`docs/SECURITY_AUDIT_v0.7.0.md`](docs/SECURITY_AUDIT_v0.7.0.md).
   - **193/193 backend suites + `hiko_gui_test`** passing under GCC 16.2.1 Release, GCC 16.2.1 ASan+UBSan, Clang 23.1.7 ASan+UBSan, Arch, Debian 12, Ubuntu 24.04 LTS, Fedora 41, and openSUSE Leap 15.6 (`0` warnings, `0` sanitizer errors, `0` Gitleaks leaks).

## Prior Milestone 6.0 Highlights (`v0.6.0`, Milestone 6.0)

Building on `v0.5.4` (`milestone-5.4-stability-hotfix`), `v0.5.3` (`milestone-5.3-experimental-vanilla-skins`), and sealed `v0.5.2` (`milestone-5.2-release-stable`), `v0.6.0` delivers three major objectives:

1. **Genuine Microsoft / Minecraft Java Edition Authentication & Secure Linux Keyring (`MicrosoftAuthService`, `SecretStore`, `MicrosoftAuthDialog`, `SettingsPage`):**
   - Full official flow using RFC 7636 OAuth 2.0 Authorization Code + PKCE (`S256`) over an ephemeral `127.0.0.1:0` loopback callback in the real system browser → Xbox Live → XSTS (explicit `XErr` codes) → Minecraft Services (explicit HTTP `403` app-approval handling) → Java Edition entitlement check → Official Profile/UUID/skin/cape → Automatic silent refresh → Official skin upload (Classic & Slim, with confirmation).
   - **Zero plaintext disk tokens:** Stores refresh/access credentials exclusively in Linux Secret Service (`libsecret-1`), KDE KWallet (`Qt6::DBus`), or explicit in-memory `SessionOnly` mode (`OPENSSL_cleanse` wiping). Official launches use `userType=msa`, enforce verified Java entitlement, and unconditionally strip `-Dminecraft.api.*` local overrides.
   - Complete owner registration guide in [`docs/MICROSOFT_APP_REGISTRATION.md`](docs/MICROSOFT_APP_REGISTRATION.md). *(End-to-end authentication code is verified against controlled loopback fixtures in Suite 187; genuine live Microsoft login & `online-mode=true` multiplayer remain pending owner Entra Client ID + Mojang Game Service API review.)*
2. **ZeroTier Encrypted TLS Cosmetic Skin Sync & `Vanilla + hiko Cosmetic Support` (`ServerSkinSyncService`, `CosmeticSyncBridge`, `hiko-cosmetic-agent.jar`):**
   - Upgraded `ServerSkinSyncService` to `QSslServer` TLS 1.2/1.3 with persisted ECDSA P-256 certificates, strict constant-time SHA-256 fingerprint pinning, wildcard bind refusal, and HMAC-SHA256 authenticated UUID cosmetic endpoints.
   - Added loopback-only `CosmeticSyncBridge` (`X-Hiko-Bridge-Token` + `Host:` validation) and an opt-in 8.7 KB pure-Java cosmetic agent (`Vanilla + hiko Cosmetic Support`) that intercepts only `getPackedTextures`/`unpackTextures` without modifying Minecraft JARs, authentication, or mod loaders.
   - **Live-verified in 12 visually inspected two-client screenshots across Minecraft `26.4`, `26.3`, and `1.21.4`** over local ZeroTier interface `<local-zerotier-ip>` (Classic/Slim mutual visibility, live skin updates, TLS/MC server restart recovery; physical second-machine WAN ZeroTier test remains pending a second host). Existing modded 4-loader CustomSkinLoader support remains 100% intact.
3. **Universal Linux Compatibility, All 9 Package Formats & Cross-Distro VM Verification ([`docs/LINUX_COMPATIBILITY.md`](docs/LINUX_COMPATIBILITY.md)):**
   - Audited and removed Arch/X11/KohikoDE assumptions (Flatpak portal-first `DirectoryOpener`, Qt 6.4 compatibility & transfer-timeout normalization, OpenSSL 3.x/4.x portability, Fedora `DEFAULT` crypto-policy `SHA1withRSA` fallback, headless `--version`).
   - Built and cross-distribution verified native packages in `archives/packages-m6.0/`: **Universal `GLIBC_2.34` AppImage** (Debian 12 baseline with X11 + Wayland plugins, verified on Arch, Debian 12, Ubuntu 24.04 LTS, Fedora 41, and openSUSE), **Portable `.tar.gz`**, **Arch `.pkg.tar.zst`**, **AUR source & binary recipes**, **Debian 12 & Ubuntu 24.04 LTS `.deb`**, **Fedora 41 & openSUSE `.rpm`**, and a least-privilege **Flatpak `.flatpak` bundle** (`org.kde.Platform//6.10`).
   - **189/189 backend suites + `hiko_gui_test`** passing under both **GCC 16.2.1 ASan+UBSan** and **Clang 23.1.7 ASan+UBSan**, plus **Gitleaks `0` leaks** ([`docs/SECURITY_AUDIT_v0.6.0.md`](docs/SECURITY_AUDIT_v0.6.0.md)).

## Prior Milestone 5.4 Highlights (`v0.5.4` — Stability, Network Resilience & Security Hardening)

Building on `v0.5.3` (`milestone-5.3-experimental-vanilla-skins`) and sealed `v0.5.2` (`milestone-5.2-release-stable`), `v0.5.4` stabilizes core runtime workflows, network reliability, and the Experimental Vanilla Skin service:

- **Fixed Preset Dialog Crash & Audited GUI Widget Lifetimes (`ApplyTemplatePreviewDialog`, `TemplateEditorDialog`, `MissingDependenciesDialog`, `DependencyDialog`, `ContentUpdateDialog`, `CreateServerWizard`, `SettingsPage`, `HomePlayPage`):**
  - Eliminated the `SIGSEGV` use-after-free in `QTreeWidgetItem::setData` triggered when unchecking incompatible mods in a preset by replacing synchronous tree clearing with coalesced deferred recalculation, stable entry IDs, generation guards, and `Qt::QueuedConnection` plan delivery; audited and fixed 6 other synchronous widget-destruction / nested-event-loop defects across the application.
  - Presets now display real cached/resolved Modrinth mod titles (e.g. `Sodium`, `Lithium`) instead of opaque project IDs, retain excluded incompatible mods as visible/re-checkable while automatically dropping their exclusive dependencies, disable **Apply Preset** while blocked/recalculating, and render unclipped policy dropdowns in the Preset Editor.
- **Shared Bounded Network Retries & Download Recovery (`NetworkRetryPolicy`, `DownloadManager`, `TaskManager`):**
  - Added a single shared bounded exponential-backoff retry policy (`1 s`, `2 s`, `4 s`; up to 3 retries; `Retry-After` aware; zero retries on cancel/TLS/permanent 4xx) across Minecraft metadata/assets/libraries, Java installs, loader overlays, Modrinth downloads, and dedicated server installs, with concise `TaskManager` retry status and reusable verified shared caches.
- **Targeted Security Hardening of `VanillaSkinSessionService` & Live Vanilla `26.4` Verification:**
  - Hardened the loopback-only Experimental Vanilla skin server against browser DNS rebinding (`Host:` validation), HTTP request smuggling (`Transfer-Encoding`/duplicate `Content-Length`), malformed texture IDs/symlinks, and unexpected `join`/`hasJoined` usage (fail-closed by default), plus unconditional `-Dminecraft.api.*` stripping for non-local accounts.
  - Verified live in genuine native F5/F2 screenshots on **Vanilla `26.4`** (in addition to `26.3` and `1.21.4`) and verified **`186/186` backend suites + `hiko_gui_test` (120-toggle Qt GUI stress test)** under both GCC 16.2.1 (`0` warnings) and Clang 23.1.5 ASan+UBSan (`0` errors).

## Prior Milestone 5.3 Highlights (`v0.5.3` — Experimental Vanilla Skin Support)

Building directly on the sealed `v0.5.2` stable release (`milestone-5.2-release-stable`), `v0.5.3` implements working opt-in **Experimental Vanilla Skin Support**:

- **Real Local Vanilla Custom Skin Rendering (`VanillaSkinSessionService`):**
  - When **Settings → Accounts → Experimental Vanilla Skin Support** is enabled for a Vanilla profile, hikoLauncher starts a loopback-only (`127.0.0.1`, ephemeral port) local `authlib` session & texture service with an ephemeral in-memory **RSA-2048** keypair (`SHA1withRSA` signed `textures` properties).
  - Supports **Minecraft `26.x+`** (`authlib 10+` via `-Dminecraft.api.discovery.host`) AND **Minecraft `1.20`–`1.21.x`** (`authlib 6.x` via `-Dminecraft.api.env=custom` + local Guava UTF-16LE SHA-1 asset skin caching).
  - **Live-verified in genuine Minecraft F5/F2 screenshots on both Vanilla `26.3` and Vanilla `1.21.4`** for Classic (4px arms), updated Classic skin on relaunch, Slim (3px arms), transparent 3D outer layers, and clean disable-revert — with zero shared JAR edits, zero mod loaders, zero Mojang signature forgery, and zero external skin uploads.
  - **Honest Experimental Scope:** Works locally in Vanilla singleplayer; standard `online-mode=false` Vanilla servers and unmodified Vanilla peers still render default skins (see [`docs/MULTIPLAYER_SKINS.md`](docs/MULTIPLAYER_SKINS.md) for full two-client multiplayer investigation results). Existing Fabric/Forge/NeoForge CustomSkinLoader skin support is 100% preserved.

## Prior Milestone 5.2 Highlights (`v0.5.2` — Stable Release Checkpoint)

`v0.5.2` focuses on usability, reliability, and removing every remaining prototype/mock element ahead of public release while preserving all 18 security remediations from `v0.5.1` and every verified client & dedicated server feature:

1. **Simplified Modrinth-First Content Browsing & CurseForge Website Button:**
   - Removed CurseForge HTML scraping (`CurseForgeWebProvider`), removed CurseForge from automatic catalog search, and removed CurseForge API-key configuration clutter from normal Settings UI.
   - **Modrinth** is the primary online catalog searched automatically; explicit **GitHub**, **GitLab**, **Direct HTTPS URL**, and **Local File** imports remain available on demand.
   - Added a compact **`CurseForge ↗`** button (with CurseForge icon and external-link indicator) in Browse that opens the official CurseForge Minecraft website (or matching search query) in the user's default browser so downloaded files can be imported via **+ Add** without an embedded browser, HTML scraping, or API keys.
2. **Fixed Indefinite Browse Loading (`Searching Online Providers...`):**
   - Fixed the synchronous warm-cache / unsupported-category emit race in `ContentBrowserManager` by queuing terminal search completions asynchronously after `search()` returns its generation ID, added strict 6-state terminal completion (`Success`, `Empty`, `Failed`, `TimedOut`, `Cancelled`, `Unsupported`), added bounded `12s` transfer / `16s` search deadlines with actionable Retry UI, and verified **120 rapid category-switch / warm-cache / timeout / cancel stress sequences** plus live Modrinth searches across Mods, Resource Packs, Shaders, Modpacks, and Data Packs (**0** stuck loading states, **0** stale overwrites).
3. **Silent Hide-to-Tray on Minecraft Launch:**
   - Removed routine desktop/tray balloon notifications (`hikoLauncher hidden to system tray` / `running in the background`) so hikoLauncher silently hides to the system tray when Minecraft launches without interrupting gameplay. Launch failure dialogs, crash diagnostics, and data-loss confirmations remain fully intact.
4. **Direct One-Click Mod Installation (No Redundant Confirmations):**
   - Clicking **Install** on a compatible Modrinth mod, resource pack, shader pack, or data pack now immediately resolves and installs required compatible dependencies (never optional dependencies) through the verified staged transaction engine with real progress and cancellation — zero unnecessary confirmation popups. Confirmation dialogs remain strictly where a genuine user decision is needed (conflicts, reinstalling/replacing existing files, pinned version changes, unverified/incompatible artifacts, external-only files, or modpacks).
5. **100% Real Application-Wide Download & Task Queue (`TaskManager` + Modeless `DownloadsManagerDialog`):**
   - Audited and removed **all** remaining prototype/mock/placeholder code (`MockData`, `BackendBoundary`, `+ Queue Mock Download`, simulated progress/speeds, dead mock Backup/Update/Server dialogs, `(Planned)` language & Microsoft buttons, `GUI Prototype` diagnostics text).
   - Connected Minecraft installs, Java runtime installs, mod/content & dependency transactions, modpacks, dedicated server installs, verified backups/restores, and launcher updates into a single real `TaskManager` queue with honest measurable bytes, indeterminate bars when totals are unknown, computed-only ETAs, real cancellation/retry, safe `Clear Completed`, and a clean **`No active tasks`** empty state.
6. **Verified Quality & Security (`182/182` Suites):**
   - All **182 automated test suites** pass with **0 warnings** under GCC 16.2.1 and **0 memory/UB errors** under Clang 23.1.5 **ASan + UBSan** (`halt_on_error=1`), preserving all 18 security remediations from `v0.5.1`.

## Prior Milestone 5.1 Highlights (`v0.5.1`)

Milestone 5.1 hardened the repository for public release:

1. **Full Repository Security Audit & Hardening (18/18 Findings Remediated):**
   - Audited with GCC 16.2.1 (`-Wall -Wextra`), Clang 23.1.5 **AddressSanitizer + UndefinedBehaviorSanitizer**, `clang-tidy`, targeted fuzzing (PNG/NBT/IPC/HTML), and full-history Gitleaks scans (0 leaks).
   - **Multiplayer Skin Sync Authorization Redesign (`ServerSkinSyncService`):** Separated public read-only CustomSkinAPI from per-player narrowly scoped credentials (`0600`) authenticated with OpenSSL **HMAC-SHA256** (`X-Hiko-Key-Id`, `X-Hiko-Timestamp` ±120 s, `X-Hiko-Nonce` replay cache, `X-Hiko-Signature`), single-use expiring invite registration (`POST /hiko/v1/register`), credential revocation & admin rotation, and 100% secret-free invitations.
   - **Backup, Updater, Supervisor IPC & Archive Hardening:** WAL-safe SQLite `VACUUM INTO` database backups, persisted `pausedServerId` crash recovery for live-server `save-on`, strict 1-to-1 ZIP manifest verification, `EVP_PKEY_ED25519` updater enforcement with SemVer 2.0.0 & DB rollback, re-entrant `QPointer` IPC safety, unsigned 64-bit ZIP/NBT bounds, native `minizip` extraction, SSRF public-HTTPS checks, persistent `/proc`-verified detached-client locks, and native `libxml2` HTML DOM sanitization (`HtmlSanitizer`).
2. **Verified 4-Loader Multiplayer Skins ([`docs/MULTIPLAYER_SKINS.md`](docs/MULTIPLAYER_SKINS.md)):**
   - Live two-client mutual Classic/Slim + 3D outer layer + live skin update + headless supervisor + restart persistence verified with visually inspected native Minecraft F2 screenshots across **Fabric `26.3`**, **Fabric `1.21.1`**, **Forge `1.20.1`**, and **NeoForge `1.21.1` (`21.1.268`)**.
3. **Clean XDG Data Root, Migration Verification & Linux Distribution ([`docs/INSTALLATION.md`](docs/INSTALLATION.md)):**
   - Clean installs use `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`) while existing pre-release `~/.local/share/hikoLauncher-dev` data is preserved non-destructively.
   - Native x86_64 AppImage (pinned SHA-256 `appimagetool 1.9.1` & `HIKO_ORIG_LD_LIBRARY_PATH` child isolation), portable tarball, Arch Linux `.pkg.tar.zst`, AUR `hikolauncher` & `hikolauncher-bin` recipes, GPG-signed native `pacman` repo tooling, and least-privilege Flatpak manifest.

See [`docs/INSTALLATION.md`](docs/INSTALLATION.md), [`docs/MULTIPLAYER_SKINS.md`](docs/MULTIPLAYER_SKINS.md), [`docs/LINUX_COMPATIBILITY.md`](docs/LINUX_COMPATIBILITY.md), [`docs/RELEASE_SIGNING.md`](docs/RELEASE_SIGNING.md), [`SECURITY.md`](SECURITY.md), [`PRIVACY.md`](PRIVACY.md), and [`CONTRIBUTING.md`](CONTRIBUTING.md).

## Prior Milestone 5.0 Highlights (`v0.5.0`)

Milestone 5.0 completes the full self-hosted desktop & multiplayer feature set while preserving the approved **4-tab** Qt 6 Widgets GUI and all previously verified client and dedicated server features:

1. **Multiplayer Local Account Skin Synchronization (`ServerSkinSyncService`, `LocalSkinService`, SQLite Schema v11):**
   - **Real Mutual Skin Visibility Across Independent Clients:** Dedicated servers can opt into **`Synchronize Local Account Skins (CustomSkinAPI)`**, launching a lightweight, widget-free HTTP CustomSkinAPI micro-server inside `hikoServerSupervisor` (or in-process) bound strictly to the server's selected Localhost, LAN, or ZeroTier address.
   - **Zero External Hosting & Headless Persistence:** Works 100% offline over Localhost, LAN, and private ZeroTier networks without mandatory third-party accounts or external skin uploads, and **continues serving skins even after `hikoLauncher` GUI completely exits** and across full server restarts (`<serverRoot>/skin_sync/`).
   - **Security & Cache Invalidation:** Validates 64×64 RGBA PNGs, enforces Classic/Slim arm models, authenticates skin uploads/deletes with constant-time per-server tokens (`X-Hiko-Skin-Token`), prevents cross-account skin hijacking via stable `ownerAccountId` locks, invalidates client caches automatically via SHA-256 content-addressed URLs, and generates secret-free `ExtraList` JSON snippets for other compatible launchers (Prism, MultiMC, etc. with CustomSkinLoader).
   - **Honest Vanilla & External Server Limitations:** Mutual skin synchronization works on modded profiles with **CustomSkinLoader (GPL-3.0-only)** across **Fabric `26.3`, Fabric `1.21.1`, Forge `1.20.1`, and NeoForge `1.21.1`**. Unmodified Vanilla clients strictly enforce Mojang RSA signatures and `*.minecraft.net` URLs inside `authlib` and therefore cannot render arbitrary unsigned offline PNGs without uploading personal skins to a third-party Mojang-account signing relay (which hikoLauncher intentionally refuses to do silently). External multiplayer servers without compatible skin sync remain unaffected.
2. **Native Backup & Recovery System (`BackupService`, SQLite Schema v12, Settings → Backups):**
   - Backs up individual worlds, client profiles (mods/configs/packs/worlds), dedicated server worlds & configs, launcher presets, custom local skins, settings, and pre-migration SQLite database snapshots into verified `.hikobackup.zip` archives with per-file SHA-256 manifests.
   - Strictly excludes shared immutable Minecraft binaries, credentials, API keys, and private skin-sync tokens.
   - Coordinates running dedicated servers safely via `save-off` → `save-all flush` → archive → RAII-guaranteed `save-on` (never leaving auto-saving disabled on failure or cancellation).
   - Supports external drives/HDD destinations, opt-in scheduled backups, retention counts, storage caps, disk-space guards, crash-recoverable journals, integrity verification, unsafe world-downgrade protection, and non-destructive restoration by default (plus rollback-protected overwrite restoration).
3. **Secure Automatic Launcher Updates (`LauncherUpdateService`, OpenSSL Ed25519, Settings → Updates):**
   - Uses OpenSSL `EVP_PKEY` **Ed25519** cryptographic signature verification over HTTPS (rejecting raw unsigned checksums, wrong OS/architecture, and unexpected downgrades).
   - Atomically replaces **both** `hikoLauncher` and `hikoServerSupervisor` together with pre-update DB snapshots, rollback journals, post-update startup health confirmation, running-game/running-server deferral, supervisor IPC compatibility checks, and package-manager ownership respect (`Flatpak`, Arch `pacman`/AUR).
   - Production release signing public key remains intentionally unconfigured until maintainer offline keys are provisioned (zero private keys embedded or committed).
4. **Measured Performance Optimization & Reference-Safe Storage Audit (`StorageAuditService`, Settings → Storage):**
   - Lazy construction of secondary `MainWindow` tabs and all 15 `SettingsPage` categories eliminated synchronous startup ZeroTier probes and dead allocations — verified **4.1× faster `MainWindow` construction** (`385 ms → 94 ms`), **2.4× faster total cold startup** (`510 ms → 213 ms`), and **-19.1 MB lower startup `VmRSS`** (`87.5 MB → 68.9 MB`).
   - 13-category managed storage breakdown with reference-safe cache & unreferenced shared version cleanup (never deleting active profile/server versions, worlds, profiles, servers, skins, or backups).
5. **Native Linux Distribution Packaging (`packaging/`):**
   - **Linux x86_64 AppImage** (`packaging/appimage/build-appimage.sh`) — self-contained bundle including `hikoLauncher`, `hikoServerSupervisor`, Qt 6 libs/plugins, desktop file, icon, AppStream metainfo, and GPL-3.0 `LICENSE` (built & live-tested).
   - **Arch Linux / AUR `PKGBUILD`** (`packaging/arch/PKGBUILD`) — built & verified via local `makepkg` producing a clean `.pkg.tar.zst` package.
   - **Flatpak Manifest** (`packaging/flatpak/org.hikolauncher.hikoLauncher.yml`) — least-privilege sandbox definition (zero `--filesystem=host`) with explicitly documented sandbox limitations.

### Data Safety, Privacy & Isolation
- **No existing `~/.minecraft`, `~/.tlauncher`, Prism Launcher, system Java, desktop-environment configuration, or existing ZeroTier network memberships are ever modified or deleted.**
- Default data is isolated in `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`, `database/hiko.sqlite` **schema v13**, overridable with `--data-dir <path>`), with non-destructive continuity for pre-release `hikoLauncher-dev` roots and `v0.6.0` legacy accounts.
- **Zero proprietary Minecraft textures, embedded API keys, embedded OAuth client secrets, or release signing private keys in the GPL repository or source archives.**

## Build & Run (Linux / Qt 6)

### Requirements
- C++20 compiler (`g++ >= 12` or `clang++ >= 16`)
- CMake ≥ 3.21, Ninja, and `pkg-config`
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network`, `DBus`, `Test` with OpenSSL TLS)
- OpenSSL (`libcrypto`, `libssl`), `zlib`, `minizip` / `minizip-ng`, `libxml2`, and `libsecret-1`
- JDK 17+ (`javac` / `jar`) for optional cosmetic agent compilation

### Build (Builds both `hikoLauncher` and headless `hikoServerSupervisor`)
```bash
git clone https://github.com/loji8mode/hikoLauncher.git
cd hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

### Run Automated Tests (`193` Backend Suites + Real Qt GUI Regression Suite)
```bash
HIKO_OFFLINE_ONLY=1 ctest --test-dir build --output-on-failure -V
```

### Packaging Builds (Local, Never Auto-Published)
```bash
# Build Universal Linux x86_64 AppImage (recommended on Debian 12 for GLIBC_2.34 compatibility)
./packaging/appimage/build-appimage.sh

# Build native Debian / Ubuntu .deb package
./packaging/deb/build-deb.sh

# Arch Linux / AUR / Fedora / openSUSE / Flatpak recipes live in packaging/
```

## Documentation Index

- [`docs/INSTALLATION.md`](docs/INSTALLATION.md) — Installation instructions across AppImage, Arch/AUR/pacman, Debian/Ubuntu, Fedora/openSUSE, Flatpak, Portable, and Source
- [`docs/LINUX_COMPATIBILITY.md`](docs/LINUX_COMPATIBILITY.md) — Empirical cross-distribution Linux compatibility matrix (`v0.7.0`)
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) — Linux keyring setup (GNOME Keyring, KWallet, KeePassXC, minimal WMs, Flatpak), Microsoft auth errors, and `v0.6.0` migration guide
- [`docs/SECURITY_AUDIT_v0.7.0.md`](docs/SECURITY_AUDIT_v0.7.0.md) — `v0.7.0` security, ownership enforcement, sanitizer, and secret-scan report
- [`docs/RELEASE_PROCESS.md`](docs/RELEASE_PROCESS.md) — Reproducible builds, offline Ed25519 signing guide, and release authorization checklist
- [`docs/MOJANG_APPID_REVIEW_DRAFT.md`](docs/MOJANG_APPID_REVIEW_DRAFT.md) — Mojang Game Service API review technical documentation
- [`FEATURE_MATRIX.md`](FEATURE_MATRIX.md) — Honest status matrix across all features & compatibility levels
- [`DEVELOPMENT_STATUS.md`](DEVELOPMENT_STATUS.md) — Verified `v0.7.0` build, 193-suite test & sanitizer results, and honest limitations
- [`CHANGELOG.md`](CHANGELOG.md) — Full milestone changelog
- [`SECURITY.md`](SECURITY.md) · [`PRIVACY.md`](PRIVACY.md) · [`CONTRIBUTING.md`](CONTRIBUTING.md) · [`docs/THIRD_PARTY_NOTICES.md`](docs/THIRD_PARTY_NOTICES.md)
- [`ARCHITECTURE.md`](ARCHITECTURE.md) · [`GUI_MAP.md`](GUI_MAP.md) · [`HANDOFF.md`](HANDOFF.md)

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local metadata parsing, provider API conventions, dependency/update metadata handling, and modpack manifests are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). Optional in-game local and multiplayer custom skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) using its open `CustomSkinAPI` protocol. hikoLauncher uses its own independent identity, branding, and UI, and never reuses upstream authentication credentials or API secrets.
