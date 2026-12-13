# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Overview & Checkpoints

- **Repository:** `https://github.com/loji8mode/hikoLauncher` (official website preview prepared separately in `~/hikoLauncher-website` on `gh-pages`; **nothing pushed yet** pending user review)
- **Current Version & Tag:** **`v0.5.4`** — `milestone-5.4-stability-hotfix` (prior checkpoints preserved intact: **`v0.5.3`** `milestone-5.3-experimental-vanilla-skins` and sealed **`v0.5.2`** `milestone-5.2-release-stable`)
- **Database Schema:** **Schema v12** (additive `v1 → v12` migrations, full `v1 → v12` upgrade chain verified in Suite 176)
- **Milestone 5.4 Stability, Network Resilience & Security Hardening Checkpoint on `main`:**
  - `milestone-5.4-stability-hotfix` (`v0.5.4`) — Fixed reproducible `ApplyTemplatePreviewDialog` `SIGSEGV` UAF (`QTreeWidgetItem::setData` at `qtreewidget.cpp:1811`) + 6 additional synchronous widget-destruction/re-entrant GUI bugs (`MissingDependenciesDialog`, `DependencyDialog`, `ContentUpdateDialog`, `CreateServerWizard`, `SettingsPage`, `HomePlayPage`); replaced opaque Modrinth IDs in presets with real cached/resolved titles, kept excluded mods visible/re-checkable while pruning exclusive dependencies, and fixed clipped `"Compatible"` combo text in `TemplateEditorDialog`; added shared bounded exponential-backoff `NetworkRetryPolicy` (`1s`/`2s`/`4s`, `Retry-After`, `TaskManager` retry & verified cache reuse) across all core downloaders/metadata services; hardened `VanillaSkinSessionService` (DNS-rebinding `Host:` check, HTTP smuggling rejection, strict 64-hex SHA-256 + symlink refusal, fail-closed `join`/`hasJoined`, orphan texture GC, non-local account `-Dminecraft.api.*` stripping); verified live Vanilla `26.4` F5/F2 skins (`archives/screenshots-m5.4/`); passed **`186/186` `hiko_models_test` suites + `hiko_gui_test` (120-toggle Qt GUI stress test)** under GCC 16.2.1 (`0` warnings) & Clang 23.1.5 ASan+UBSan (`halt_on_error=1`, `0` errors), independent clean archive `archives/hikoLauncher-milestone5.4-src.tar.gz` verified, Gitleaks clean (`0` leaks). Nothing pushed or published pending user personal acceptance testing.
- **Milestone 5.3 Experimental Vanilla Skin Checkpoint on `main`:**
  - `milestone-5.3-experimental-vanilla-skins` (`v0.5.3`) — Implemented real local Vanilla custom skin rendering via loopback-only (`127.0.0.1`) ephemeral RSA-2048 `VanillaSkinSessionService` supporting both `authlib 10+` discovery (`MC 26.x+`) and `authlib 6.x` custom-env + Guava UTF-16LE SHA-1 asset skin cache (`MC 1.20`–`1.21.x`). Visually verified in genuine native F5/F2 screenshots across **both Vanilla `26.3` and Vanilla `1.21.4`** (Classic 4px, updated Classic, Slim 3px, transparent 3D outer layers, clean disable-revert) plus live 2-client Vanilla `26.3` multiplayer investigation (`archives/screenshots-m5.3/`). All `183/183` suites pass under GCC & Clang ASan+UBSan, `archives/packages-m5.3/` & `archives/hikoLauncher-milestone5.3-src.tar.gz` verified, `v0.5.2` artifacts 100% preserved, Gitleaks clean (`0` leaks).
- **Milestone 5.2 Stable Release Checkpoint on `main`:**
  - `milestone-5.2-release-stable` (`v0.5.2`) — Removed CurseForge scraping & API-key UI clutter, simplified Browse to Modrinth + compact **`CurseForge ↗`** website button, fixed indefinite Browse loading (queued async completion + 6 terminal states + `12s`/`16s` deadlines + 120-sequence stress test), silenced routine hide-to-tray notifications on Minecraft launch, enabled direct one-click compatible mod installation with automatic required dependencies (zero redundant confirmation dialog), removed all remaining prototype/mock elements (`MockData`, `BackendBoundary`, dead mock dialogs, `+ Queue Mock Download`), implemented real application-wide `TaskManager` + modeless `DownloadsManagerDialog` (`182/182` suites passing under GCC & Clang ASan+UBSan), captured fresh `archives/screenshots-m5.2/`, built `archives/packages-m5.2/` & clean archive `archives/hikoLauncher-milestone5.2-src.tar.gz`, updated website preview, and passed full-history Gitleaks (`0` leaks).
- **Milestone 5.1 Local Stage Checkpoints on `main`:**
  - `milestone-5.1a-security-audit` (`5303f40`) — Full repo audit (GCC 16.2.1, Clang 23.1.5 ASan+UBSan, `clang-tidy`, Gitleaks, manual review), 18 structured findings in private `archives/security-m5.1/SECURITY_AUDIT_M5.1A.md`
  - `milestone-5.1b-security-and-skins` (`a006b63`) — Remediated all 10 Critical/High + 5 Medium findings (HMAC-SHA256 per-player skin sync, `QPointer` IPC, WAL-safe `VACUUM INTO` backups, Ed25519 updater, native `minizip`, SSRF/symlink/detached-lock hardening), fixed NeoForge/Forge `client-*-extra.jar` + `-DignoreList`, live two-client mutual skin verification across **all 4 loaders** (Fabric 26.3, Fabric 1.21.1, Forge 1.20.1, NeoForge 1.21.1), opt-in Experimental Vanilla Skins setting (`170` suites)
  - `milestone-5.1c-content-providers` (`3bbe349`) — Replaced `Modrinth +1` count badges with individual `[Icon] Name` pills (Modrinth green `#1BD96A`, CurseForge orange `#F16436`), linked `libxml2` into `hiko_core`, replaced regex HTML sanitizer (`HIKO-SEC-015`), added ToS-compliant `CurseForgeWebProvider` + one-click `Search CurseForge Web` fallback (`174` suites)
  - `milestone-5.1d-linux-compatibility` (`fec95e6`) — Bumped to `v0.5.1`, non-destructive XDG `hikoLauncher` vs legacy `hikoLauncher-dev` root resolution (`HIKO-SEC-018`), full `v1 → v12` migration suite, clean-install startup/RSS benchmarks (`MainWindow 90 ms` warm, `FirstShowTotal 201 ms` warm, `Supervisor RSS 25.14 MiB`) (`176` suites)
  - `milestone-5.1e-distribution` (`5f0d4ca`) — Hardened AppImage (`46 MB` stripped, pinned `appimagetool 1.9.1` SHA-256, `HIKO_ORIG_LD_LIBRARY_PATH` child isolation `HIKO-SEC-016`), `5.5 MB` portable tarball, `3.2 MB` native Arch `.pkg.tar.zst`, AUR `hikolauncher` & `hikolauncher-bin` (`PKGBUILD` + `.SRCINFO`, both verified available on AUR), isolated GPG-signed native `pacman` repo verified via `fakeroot pacman -Sy/-Sddw`, Flatpak `minizip-ng 4.0.7` SHA-256 (`177` suites)
  - `milestone-5.1-release-candidate` (`v0.5.1`) — Pinned GitHub Actions CI/release workflow, public policies & release docs, fresh `v0.5.1` GUI screenshots, redesigned website preview in `~/hikoLauncher-website` (unpushed), `SHA256SUMS.txt`, independent clean-archive build + `177/177` tests, and full-history Gitleaks clean
- **Milestone 5.0 Local Stage Checkpoints on `main`:**
  - `milestone-5.0a-multiplayer-skins` (`dce072e`) — Headless `ServerSkinSyncService` CustomSkinAPI micro-server inside `hiko_core` / `hikoServerSupervisor`, Schema v11 (`skin_sync_enabled`, `skin_sync_port`, `skin_sync_token`), constant-time token auth + `ownerAccountId` anti-hijack lock + SHA-256 cache invalidation + `ExtraList` JSON + live two-client Minecraft `26.3` Fabric mutual skin visibility verification (`155` suites)
  - `milestone-5.0b-backups` (`e9582ee`) — Widget-free `BackupService`, Schema v12 (`backups` table), per-file SHA-256 `.hikobackup.zip`, credential/binary exclusion, live-server `save-off`/`save-all flush`/RAII `save-on`, retention/storage caps, rollback-protected restoration & Settings → Backups UI (`160` suites)
  - `milestone-5.0c-secure-updater` (`63f37c3`) — Widget-free `LauncherUpdateService` (OpenSSL Ed25519 `EVP_PKEY`), HTTPS/OS/arch/downgrade enforcement, atomic dual-binary replacement, DB pre-update snapshots, post-update health rollback, running-game/server deferral, package-manager detection & Settings → Updates UI (`162` suites)
  - `milestone-5.0d-performance` (`fd9acda`) — Measured startup optimization (`MainWindow` `385 ms → 94 ms`, `FirstShowTotal` `510 ms → 213 ms`, `VmRSS` `87.5 MB → 68.9 MB`) via lazy `MainWindow` tabs + lazy 15-category `SettingsPage`, plus 13-category reference-safe `StorageAuditService` (`164` suites)
  - `milestone-5.0e-linux-packaging` (`26f81e6`) — `v0.5.0` bump, AppStream `metainfo.xml`, verified x86_64 AppImage (`121 MB`), verified Arch Linux `PKGBUILD` + local `makepkg` `.pkg.tar.zst` (`3.2 MB`), and least-privilege Flatpak manifest (`165` suites)
  - `milestone-5.0-stable` (`v0.5.0`) — Live Vanilla `1.21.4` consistent server backup (`save-off`/`save-all flush`/`save-on`) + non-destructive restore + real in-world `diamond_block` verification, visually inspected `v0.5.0` GUI screenshots, UI label polish, complete `v0.5.0` documentation, clean source archive `archives/hikoLauncher-milestone5.0-src.tar.gz`, independent clean archive build + `165/165` test pass, and full-history Gitleaks audit
- **Local Source Archives (`archives/`, gitignored):**
  - `archives/hikoLauncher-milestone5.0a-src.tar.gz` through `archives/hikoLauncher-milestone5.0e-src.tar.gz`
  - `archives/hikoLauncher-milestone5.0-src.tar.gz` (Final `v0.5.0` clean source archive — audited zero disallowed files and independently extracted + built + tested cleanly)
- **Built Linux Packages (`archives/packages-m5.0/`, gitignored, stored separately from source archives):**
  - `archives/packages-m5.0/hikoLauncher-0.5.0-x86_64.AppImage` (`121 MB`)
  - `archives/packages-m5.0/hikolauncher-0.5.0-1-x86_64.pkg.tar.zst` (`3.2 MB`)
- **Milestone 5.0 Verification Screenshots (`archives/screenshots-m5.0/`, gitignored):**
  - Mutual in-game multiplayer skin screenshots: `m50a_01_clientA_sees_playerB_slim_cyan.png`, `m50a_02_clientB_sees_playerA_classic_magenta.png`, `m50a_03_clientB_sees_playerA_updated_red.png`
  - `v0.5.0` GUI screenshots: `m50_04_settings_backups.png`, `m50_05_settings_updates.png`, `m50_06_settings_storage_audit.png`, `m50_07_server_config_skinsync_1024x640.png`

## 2. Quick Build, Test & Package Commands

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j4
ctest --test-dir build --output-on-failure -V
./build/hikoLauncher
./packaging/appimage/build-appimage.sh
```

## 3. Remaining Unverified / Future Items (Honest)

1. **Production Release Signing Key:** Intentionally unconfigured until the maintainer generates offline Ed25519 release signing keys and sets `configuredProductionPublicKeyPem()`.
2. **Remote Second-Peer ZeroTier WAN Multiplayer:** Local non-destructive discovery verified; remote WAN peer-to-peer testing awaits an authorized test ZeroTier network + remote second machine.
3. **Flatpak Bundle Compilation:** Manifest audited with least-privilege permissions (`packaging/flatpak/org.hikolauncher.hikoLauncher.yml`), awaiting a host with `flatpak-builder` + `org.kde.Sdk//6.8` for local Flatpak bundle generation.
4. **Future Scope (Only When Requested):** Microsoft OAuth device-code authentication, player management GUI (`ops`/`whitelist`/`bans`), CurseForge live API testing with personal key, and public GitHub release / AUR / Flathub publication upon user approval.
