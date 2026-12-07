# hikoLauncher — Development Handoff (`HANDOFF.md`)

Use this document to resume development cleanly in any new conversation without re-reading the entire history.

## 1. Project Overview & Checkpoints

- **Repository:** `https://github.com/loji8mode/hikoLauncher` (official website maintained separately in `gh-pages`; **nothing pushed yet** pending user review)
- **Current Version & Tag:** **`v0.5.0`** — `milestone-5.0-stable`
- **Database Schema:** **Schema v12** (additive `v1 → v12` migrations)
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
