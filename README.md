# hikoLauncher

**hikoLauncher** is a lightweight, native, Linux-first Minecraft launcher written in **C++20** and **Qt 6 Widgets**.

Its goal is to combine streamlined Minecraft launching with unified profile management, real Fabric/Forge/NeoForge mod loader support, real local installed-content management, simultaneous multi-source online content browsing, deterministic automatic dependency resolution, safe compatible updates, modpack & preset management, accurate 3D Minecraft skin rendering with **multiplayer local-account skin synchronization**, native Linux system tray integration, local dedicated Minecraft server hosting with evidence-based mod classification, real-time Linux resource monitoring, persistent headless background supervision, optional ZeroTier networking, native verified backups & recovery, secure Ed25519 automatic updates, and native Linux packaging — without ads, news feeds, Electron wrappers, web views, or AI assistants.

## Current Release — Public Release, Full Security Audit, Multi-Loader Skins & Distribution (`v0.5.1`, Milestone 5.1)

Milestone 5.1 hardens the entire repository for its first public release while preserving the approved **4-tab** Qt 6 Widgets GUI, native Linux system tray, and all previously verified client and dedicated server features:

1. **Full Repository Security Audit & Hardening (18/18 Findings Remediated):**
   - Audited with GCC 16.2.1 (`-Wall -Wextra`), Clang 23.1.5 **AddressSanitizer + UndefinedBehaviorSanitizer** (`halt_on_error=1`, **177/177 suites passing**, 0 memory/UB errors), `clang-tidy`, targeted fuzzing (PNG/NBT/IPC/HTML), and full-history Gitleaks scans (0 leaks).
   - **Multiplayer Skin Sync Authorization Redesign (`ServerSkinSyncService`):** Separated public read-only CustomSkinAPI from per-player narrowly scoped credentials (`0600`) authenticated with OpenSSL **HMAC-SHA256** (`X-Hiko-Key-Id`, `X-Hiko-Timestamp` ±120 s, `X-Hiko-Nonce` replay cache, `X-Hiko-Signature` — zero cleartext secret on the wire), single-use expiring invite registration (`POST /hiko/v1/register`), credential revocation & admin rotation, and 100% secret-free invitations.
   - **Backup, Updater, Supervisor IPC & Archive Hardening:** WAL-safe SQLite `VACUUM INTO` database backups, persisted `pausedServerId` crash recovery for live-server `save-on`, strict 1-to-1 ZIP manifest verification, `EVP_PKEY_ED25519` updater enforcement with SemVer 2.0.0 & DB rollback, re-entrant `QPointer` IPC safety, unsigned 64-bit ZIP/NBT bounds, native `minizip` extraction replacing external `unzip`, SSRF public-HTTPS checks, persistent `/proc`-verified detached-client locks, and native `libxml2` HTML DOM sanitization.
2. **Verified 4-Loader Multiplayer Skins & Experimental Vanilla Option ([`docs/MULTIPLAYER_SKINS.md`](docs/MULTIPLAYER_SKINS.md)):**
   - Live two-client mutual Classic/Slim + 3D outer layer + live skin update + headless supervisor + restart persistence verified with visually inspected native Minecraft F2 screenshots across **Fabric `26.3`**, **Fabric `1.21.1`**, **Forge `1.20.1`**, and **NeoForge `1.21.1` (`21.1.268`)** (fixing Forge/NeoForge `client-*-extra.jar` + `-DignoreList` for `SystemClassLoader` `version.json` resolution).
   - Added opt-in **Settings → Accounts → Experimental Vanilla Skins** toggle (default Off) with honest warning about unmodified Vanilla `authlib` signature/domain restrictions.
3. **Unified Content Browsing, Individual Provider Badges & CurseForge Architecture:**
   - Replaced `Modrinth +1` provider-count badges with compact individual **`[Icon] Name`** provider pills (Modrinth green `#1BD96A`, CurseForge orange `#F16436`, neutral GitHub/GitLab/Direct/Local) and icons in source selectors.
   - Added widget-free **`CurseForgeWebProvider`** powered by native **`libxml2`** HTML DOM parsing (honoring Overwolf/CurseForge Terms of Use by keeping automated live scraping disabled by default, with one-click **Search CurseForge Web** + local import fallback alongside the official user-key `CurseForgeProvider`).
4. **Clean XDG Data Root, Migration Verification & Linux Distribution ([`docs/INSTALLATION.md`](docs/INSTALLATION.md)):**
   - Clean installs use `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`) while existing pre-release `~/.local/share/hikoLauncher-dev` data is preserved non-destructively.
   - Built and verified stripped **46 MB** x86_64 AppImage (with pinned SHA-256 `appimagetool 1.9.1` & `HIKO_ORIG_LD_LIBRARY_PATH` child isolation), **3.2 MB** native Arch Linux `.pkg.tar.zst`, AUR `hikolauncher` & `hikolauncher-bin` recipes (both names verified available on AUR), isolated GPG-signed native `pacman` repository (`fakeroot pacman -Sy/-Sddw` verified), and least-privilege Flatpak manifest (`minizip-ng 4.0.7` SHA-256 verified).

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
- Default data is isolated in `~/.local/share/hikoLauncher-dev/` (`database/hiko.sqlite` **schema v12**, overridable with `--data-dir <path>`).
- **Zero proprietary Minecraft textures, embedded API keys, or release signing private keys in the GPL repository or source archives.**

## Build & Run (Arch Linux / Qt 6)

### Requirements
- C++20 compiler (`g++` or `clang++`)
- CMake ≥ 3.21, Ninja, and `pkg-config`
- Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` with OpenSSL TLS)
- OpenSSL (`libcrypto`), `zlib`, and `minizip`
- `tar` and `unzip`

### Build (Builds both `hikoLauncher` and headless `hikoServerSupervisor`)
```bash
git clone https://github.com/loji8mode/hikoLauncher.git
cd hikoLauncher
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
```

### Run Automated Tests (165 Suites + Large-Profile 50–500 Mod Benchmarks)
```bash
ctest --test-dir build --output-on-failure -V
```

### Packaging Builds (Local, Never Auto-Published)
```bash
# Build Linux x86_64 AppImage
./packaging/appimage/build-appimage.sh

# Build Arch Linux package locally (see packaging/arch/PKGBUILD)
# Build Flatpak (requires flatpak-builder + org.kde.Sdk//6.8 — see packaging/flatpak/README.md)
```

## Documentation Index

- [ARCHITECTURE.md](ARCHITECTURE.md) — Complete `v0.5.0` architecture (`ServerSkinSyncService`, `BackupService`, `LauncherUpdateService`, `StorageAuditService`, `ServerMetricsService`, `hikoServerSupervisor`, `ZeroTierService`, SQLite schema v12)
- [GUI_MAP.md](GUI_MAP.md) — Exact GUI location of every feature in the 4-tab layout + native system tray
- [FEATURE_MATRIX.md](FEATURE_MATRIX.md) — Honest status matrix across all features & compatibility levels
- [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md) — Verified `v0.5.0` build, 165-suite test results, live two-client mutual skin verification, live world backup/restore verification, before/after startup benchmarks, packaging verification & honest limitations
- [CHANGELOG.md](CHANGELOG.md) — Full milestone changelog
- [HANDOFF.md](HANDOFF.md) — Fast-start handoff guide
- [AGENTS.md](AGENTS.md) — Repository rules and safety boundaries

## License & Attribution

Licensed under **GPL-3.0-only** (see [LICENSE](LICENSE)). Architectural references for Mojang rule evaluation, component library merging, native extraction, shared asset layouts, launch argument building, offline UUIDv3 identity, local metadata parsing, provider API conventions, dependency/update metadata handling, and modpack manifests are informed by **Prism Launcher** (`https://github.com/PrismLauncher/PrismLauncher`, GPL-3.0-only) and **MultiMC** (Apache-2.0). Optional in-game local and multiplayer custom skin rendering integrates with **CustomSkinLoader** (`https://github.com/xfl03/MCCustomSkinLoader`, GPL-3.0-only) using its open `CustomSkinAPI` protocol. hikoLauncher uses its own independent identity, branding, and UI, and never reuses upstream authentication credentials or API secrets.
