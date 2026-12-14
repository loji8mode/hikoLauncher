# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-14  
**Current Milestone:** Milestone 7.0 — Edition Separation & Production Release Preparation (`v0.7.0`, tag `milestone-7.0-production-edition`, built atop sealed `v0.6.0` `milestone-6.0-universal-linux` and `v0.5.2`–`v0.5.4`)  
**Status:** Complete & Cross-Distribution Verified (Held Locally Pending Publication Authorization & Mojang API Approval) — Primary public edition (`org.hikolauncher.hikoLauncher`) enforces official Microsoft accounts + verified Minecraft: Java Edition ownership across core repository, launch-builder, and launch-service layers (GUI, CLI, imported DBs), configured with registered Microsoft Entra public native Client ID `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087` (zero client secret, PKCE `/oauth/callback`; live sign-in awaits Mojang Game Service API review after real owner test reached `api.minecraftservices.com` → `HTTP 403 Invalid App Registration`). Separate private isolated edition (`hikoLauncher Local`, `org.hikolauncher.Local`) created at `/home/nelyvant/hikoLauncher-Local`, audited (`0` Microsoft symbols, `0` Gitleaks leaks, `189/189` + GUI passing), and pushed to verified **PRIVATE** GitHub repo `loji8mode/hikoLauncher-Local` (`c5a6b89`, zero releases/binaries). Primary edition passes **193/193 `hiko_models_test` suites + `hiko_gui_test`** under **GCC 16.2.1 Release**, **GCC 16.2.1 ASan+UBSan**, **Clang 23.1.7 ASan+UBSan**, Arch Linux (`makepkg`), Debian 12 VM, Ubuntu 24.04 LTS VM, Fedora 41 VM, and openSUSE Leap 15.6 VM (`0` warnings, `0` sanitizer errors, `0` Gitleaks leaks). All 13 production artifacts built & verified in `archives/packages-m7.0/` (including optimized `2.9 MB` openSUSE RPM down from `54 MB` and isolated `fakeroot pacman`-verified GPG-signed `pacman` repo), local website Downloads page prepared in `~/hikoLauncher-website`, and Mojang AppID review draft written in `docs/MOJANG_APPID_REVIEW_DRAFT.md`. Nothing pushed publicly!

---

## 1. Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (KohikoDE), AMD Ryzen 3 3200G (4 cores / 4 threads, Radeon Vega 8 iGPU), 16 GB RAM (`13.9 GB` usable after iGPU reservation)
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), Clang 23.1.7 (`-fsanitize=address,undefined`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network`, `DBus`, `Test` + OpenSSL TLS), `OpenSSL::Crypto`, `zlib`, `minizip`, `libxml2 2.15.4`, `libsecret-1`, JDK 21 (`javac`/`jar` for `hiko-cosmetic-agent.jar`)
- **Executables & Artifacts Built:**
  - `build/hikoLauncher` — Native Qt 6 Widgets desktop launcher (`v0.6.0`)
  - `build/hikoServerSupervisor` — Headless native C++20 background server supervisor (`ldd` verified: **zero** `Qt6Widgets`, `Qt6Gui`, `libX11`, or Wayland dependencies)
  - `build/hiko-cosmetic-agent.jar` — Lightweight 8.7 KB pure-Java opt-in cosmetic agent (`Vanilla + hiko Cosmetic Support`, zero external dependencies)
- **Test Results:** **189/189 backend suites (`hiko_models_test`) + `hiko_gui_test` (real Qt GUI interaction & 120-toggle preset stress test) passed** (`0` warnings in GCC; `0` ASan/UBSan errors under BOTH GCC 16.2.1 ASan+UBSan AND Clang 23.1.7 ASan+UBSan):
  - Suites 187–189 (**Milestone 6.0 Verification**):
    - Suite 187: Controlled loopback Microsoft OAuth 2.0 + PKCE (`S256`) + XBL + XSTS + Minecraft Services fixture (state tampering rejection, HTTP `403` app-approval handling, missing entitlement fail-closed, full happy path, zero tokens in raw SQLite byte scan, silent refresh, official skin upload, `MinecraftLaunchBuilder` official isolation & `-Dminecraft.api.*` stripping, `SecretStore` wipe on removal).
    - Suite 188: ZeroTier encrypted TLS `ServerSkinSyncService` (wildcard `0.0.0.0`/`::` bind refusal, ECDSA P-256 cert persistence, pinned SHA-256 mismatch fail-closed & match success, invite redemption, HMAC-SHA256 UUID cosmetic upload/read, cross-user `403`, revocation `401`, server restart recovery, loopback `CosmeticSyncBridge` `403` token/Host enforcement & `hiko-cosmetic-agent.jar` discovery).
    - Suite 189: Universal Linux portability (`DirectoryOpener::openExternalUrl` strict `http`/`https` scheme allowlist, Flatpak/system install-mode detection, portable supervisor & JVM discovery).
  - `hiko_gui_test` (**Milestone 5.4 Real Qt GUI Regression & Stress Test**): Reproduces the 11-mod `"Оптимізація"` Fabric `26.3` preset with opaque Modrinth IDs + incompatible mod, verifies human-readable cached/resolved titles (`Sodium`, `Lithium`, etc.), unchecking & re-checking via real `QTreeModel::setData`/`QTest`, exclusive dependency removal & shared dependency preservation, **120 rapid parent+child checkbox toggles**, multi-profile toggling, mid-flight recalculation toggles + immediate dialog destruction, and `TemplateEditorDialog` unclipped policy combo layout.
  - Suites 183–186 (**Milestone 5.4 Hardening & Regression**):
    - Suite 183 (Hardened): `VanillaSkinSessionService` loopback enforcement, DNS-rebinding `Host:` rejection (`403`), `Transfer-Encoding`/duplicate `Content-Length` smuggling rejection (`400`), malformed texture ID rejection (`400`), fail-closed `join`/`hasJoined` (`403`/`204`), non-`"0"` `accessToken` rejection (`403`), single-use join tokens, orphan texture GC, and `-Dminecraft.api.*` stripping for non-local accounts.
    - Suite 184: `NetworkRetryPolicy` & `RetryingHttpGet` + `DownloadManager` controlled-fixture tests (transient DNS/connection error, HTTP `503` recovery, HTTP `429` with `Retry-After`, timeout recovery, permanent `404` non-retry, explicit cancellation during retry backoff, corrupt checksum recovery, and verified shared cache reuse).
    - Suite 185: Preset human-readable title resolution from offline `ProviderCache`, explicit `Modrinth Project (<id>)` fallback, `ExcludedByUser` visibility retention, and automatic exclusive-dependency pruning.
    - Suite 186: Modded 4-loader (Fabric `26.3`, Fabric `1.21.1`, Forge `1.20.1`, NeoForge `1.21.1`) CustomSkinLoader + HMAC/replay/revocation non-regression verification.
  - Suites 1–177: All Milestone 2.0–5.1 suites retained and passing (updated Suite 45/51/172/174 for Modrinth-only catalog, `HtmlSanitizer`, and queued async Browse completion).
  - Suites 178–182 (**Milestone 5.2 Release Cleanup & Stability**):
    - Suite 178: Real `TaskManager` lifecycle, zero mock tasks on fresh `AppState`, measurable bytes/indeterminate `-1`, computed-only ETA, `QPointer`-guarded cancel/retry callbacks, and non-destructive `clearCompleted()`.
    - Suite 179: **120 controlled Browse stress sequences** (warm cache synchronous emits, rapid category switches across Mods/Resource Packs/Shaders/Modpacks/Data Packs/unsupported WorldMap, rapid superseding cancels, out-of-order delayed responses, empty results, failures, and deterministic deadline timeout) — **0** stuck states, **0** stale overwrites.
    - Suite 180: Direct one-click mod installation confirmation policy (`requiresInstallConfirmation` — automatic required deps proceed with zero dialog; optional deps, replacements, conflicts, unverified/external artifacts still confirm).
    - Suite 181: Silent hide-to-tray policy verification (multi-game tracking, silent auto-hide, automatic exit restoration, guaranteed error restoration on launch failure).
    - Suite 182: Live Modrinth search regression check across all 5 supported categories (Mods, Resource Packs, Shaders, Modpacks, Data Packs).
  - Suites 1–150: All Milestone 2.0–4.2 client, accounts/skins, `SIGCHLD`, Java, Mojang/Fabric/Forge/NeoForge, local content, multi-provider browsing, dependency solver, transactions, updates/pins, modpacks, presets, 3D skin preview, tray visibility policy, dedicated server hosting, evidence-based server mod classification, real-time `/proc` monitoring, persistent `hikoServerSupervisor` IPC, and ZeroTier networking suites retained and passing.
  - Suites 151–155 (**Stage 5.0A — Multiplayer Local Account Skin Synchronization**):
    - Suite 151: Additive SQLite **Schema v10 → v11** migration (`skin_sync_enabled`, `skin_sync_port`, `skin_sync_token` on `dedicated_servers`) preserving all existing servers, accounts, skins, and profiles.
    - Suite 152: `ServerSkinSyncService` CustomSkinAPI endpoints (`GET /csl/{USERNAME}.json`, `GET /csl/textures/{SHA256}`, `GET /hiko/v1/extralist`, `GET /hiko/v1/health`), Classic vs Slim metadata, SHA-256 cache-invalidation on skin update, and persistent `<serverRoot>/skin_sync/` reload across restarts.
    - Suite 153: Security hardening — constant-time bearer token enforcement (`401`), `ownerAccountId` anti-hijack lock (`403`), path-traversal rejection, bounded `2 MiB` PNG validation, per-IP rate limiting, and orphan texture GC.
    - Suite 154: `LocalSkinService::prepareProfileLaunchSkins` CustomSkinLoader loadlist generation prioritizing server `CustomSkinAPI` while preserving `LocalSkin` offline fallback.
    - Suite 155: Headless `hikoServerSupervisor` end-to-end skin sync integration surviving client GUI disconnect.
  - Suites 156–160 (**Stage 5.0B — Native Backup & Recovery System**):
    - Suite 156: Additive SQLite **Schema v11 → v12** migration (`backups` table + `BackupPreferences`/`UpdatePreferences`) and `.hikobackup.zip` creation/verification across scopes.
    - Suite 157: Strict credential/secret and shared-binary exclusion verification (verifying zero OAuth tokens, API keys, `authtoken.secret`, supervisor tokens, or `shared/` JARs enter archives).
    - Suite 158: Non-destructive default restore, rollback-protected overwrite restore, and unsafe Minecraft world downgrade protection (`level.dat` NBT version inspection).
    - Suite 159: Retention count & total storage cap pruning + startup crash journal recovery.
    - Suite 160: Live dedicated server consistent backup (`save-off` → `save-all flush` → RAII `save-on` guaranteed even on cancellation/error).
  - Suites 161–162 (**Stage 5.0C — Secure Automatic Launcher Updates**):
    - Suite 161: OpenSSL `EVP_PKEY` Ed25519 signature verification (isolated ephemeral test keypairs verifying valid signatures, tampered manifests, wrong public keys, version downgrades, wrong OS/arch, and rejected non-HTTPS URLs; confirming production signing key is unconfigured by default).
    - Suite 162: Dual-binary (`hikoLauncher` + `hikoServerSupervisor`) atomic swap, DB pre-update snapshot, running-game/server deferral, package-manager ownership detection, and post-update health rollback recovery.
  - Suites 163–164 (**Stage 5.0D — Performance Optimization & Storage Audit**):
    - Suite 163: `StorageAuditService` 13-category usage audit accuracy across real isolated directory layouts.
    - Suite 164: Reference-safe cleanup preserving shared Minecraft version JARs referenced by any profile or server while safely reclaiming unreferenced versions, caches, and abandoned staging (and respecting running locks).
  - Suite 165 (**Stage 5.0E — Linux Packaging & Portable Discovery**):
    - Suite 165: Portable/installed `hikoServerSupervisor` discovery across sibling build/AppImage/system paths and clean resource resolution.

---

## 2. Live Stage 5.0A Two-Client Mutual Skin Verification (`Exit Code 0`)

Executed in completely isolated `--data-dir` temporary storage across isolated `Xvfb` displays (`:90`, `:91`, `:92`) under inherited `SIGCHLD=SIG_IGN` (never touching `:0` or personal Minecraft/launcher directories):

| Verification Check | Observed Live Result | Status |
|---|---|---|
| **Background Fabric `26.3` Server + Headless SkinSync** | Launched inside `hikoServerSupervisor` with `ServerSkinSyncService` on `http://127.0.0.1:25791/csl/`; both accounts (`HikoSkinA` Classic 4px Magenta/Gold, `HikoSkinB` Slim 3px Cyan/Lime) published via token-authenticated `PUT` | **PASS** |
| **Client A Sees Player B's Custom Slim Skin** | Independent Minecraft `26.3` Fabric process (`HikoSkinA`) captured native F2 screenshot (`m50a_01_clientA_sees_playerB_slim_cyan.png`) showing Player A's Classic Magenta hand viewing **HikoSkinB's Slim Cyan/Lime custom skin** | **PASS** |
| **Client B Sees Player A's Custom Classic Skin** | Independent Minecraft `26.3` Fabric process (`HikoSkinB`) captured native F2 screenshot (`m50a_02_clientB_sees_playerA_classic_magenta.png`) showing Player B's Slim Cyan hand viewing **HikoSkinA's Classic Magenta/Gold custom skin** | **PASS** |
| **Live Skin Update & Cache Invalidation** | Updated `HikoSkinA` to Bright Red/White (`PUT` new SHA-256), reconnected Client A; Client B captured native F2 screenshot (`m50a_03_clientB_sees_playerA_updated_red.png`) showing **HikoSkinA's updated Bright Red/White skin** | **PASS** |
| **Headless Persistence After GUI Exit & Server Restart** | Verified GUI #1 completely terminated (`kill -0` failed) while `hikoServerSupervisor` continued serving both skins; fresh GUI #2 reconnected, restarted the Fabric `26.3` server, and confirmed persisted `<serverRoot>/skin_sync/` served both skins immediately after restart | **PASS** |

- All 3 visually inspected F2 screenshots are archived in `archives/screenshots-m5.0/`.

---

## 3. Live Stage 5.0F Consistent Server Backup & Restored World Verification (`Exit Code 0`)

Executed in isolated `--data-dir` storage against a real running **Vanilla `1.21.4`** dedicated server (`--verify-m50f`):

1. Started Vanilla `1.21.4` server and placed a verifiable marker block in-world (`/setblock 0 101 0 minecraft:diamond_block`).
2. Executed `BackupService::createServerBackupSync` while the server was **live** (`consistentLive=1`, real `save-off` → `save-all flush` → `22` archived files, `level.dat=1.21.4`, SHA-256 verified, RAII `save-on` restored).
3. Mutated the original server world (`/setblock 0 101 0 minecraft:air`) to prove restoration was genuine.
4. Restored the `.hikobackup.zip` archive non-destructively into a brand-new independent server, booted the restored server, and verified `/execute if block 0 101 0 minecraft:diamond_block` succeeded in-world (`Test passed`).

---

## 4. Measured Startup Performance Optimization (Stage 5.0D — Actual BEFORE vs AFTER)

Measured identically via `hikoLauncher --benchmark-startup` under `Xvfb` with an isolated populated data directory:

| Metric | BEFORE (`v0.4.2` Eager Tabs & Settings) | AFTER (`v0.5.0` Lazy Tabs & 15 Lazy Settings Sub-Pages) | Improvement |
|---|---|---|---|
| **Cold `MainWindow` Construction** | `385 ms` | **`94 ms`** | **4.1× faster** (`-75.6%`) |
| **Cold `FirstShowTotal` (to painted window)** | `510 ms` | **`213 ms`** | **2.4× faster** (`-58.2%`) |
| **Cold Initial `VmRSS`** | `89,628 KB` (`87.5 MB`) | **`70,524 KB` (`68.9 MB`)** | **`-19.1 MB` (`-21.3%`)** |
| **Warm `MainWindow` Construction** | `323–366 ms` | **`92–109 ms`** | **~3.4× faster** |
| **Warm `FirstShowTotal`** | `440–484 ms` | **`204–220 ms`** | **~2.2× faster** |
| **Warm Initial `VmRSS`** | `89,936–90,080 KB` | **`70,744–70,980 KB`** | **`-19.1 MB` (`-21.3%`)** |

---

## 5. Verified Linux Packaging & Distribution Artifacts (Stage 5.0E)

Built and live-executed locally on Arch Linux (`x86_64`) — stored separately in `archives/packages-m5.0/` (excluded from Git and source archives):

| Package Target | Artifact & Size | Build & Live Execution Verification |
|---|---|---|
| **x86_64 AppImage** | `archives/packages-m5.0/hikoLauncher-0.5.0-x86_64.AppImage` (`121 MB`) | Built via `packaging/appimage/build-appimage.sh` (bundles `hikoLauncher`, `hikoServerSupervisor`, Qt 6 plugins/libs, `.desktop`, `metainfo.xml`, PNG `.DirIcon`). Live-executed via `APPIMAGE_EXTRACT_AND_RUN=1` passing `--benchmark-startup`, `--verify-tray-notray`, and `--verify-sigchld`. |
| **Arch Linux Package** | `archives/packages-m5.0/hikolauncher-0.5.0-1-x86_64.pkg.tar.zst` (`3.2 MB`) | Built natively via `makepkg` from `packaging/arch/PKGBUILD`. Verified clean package tree (`usr/bin/hikoLauncher`, `usr/bin/hikoServerSupervisor`, `.desktop`, `metainfo.xml`, SVG icon, `LICENSE`), extracted, and live-executed `usr/bin/hikoLauncher --benchmark-startup` (`AppState=13 ms \| MainWindow=98 ms \| FirstShowTotal=217 ms \| VmRSS=69,844 KB`). |
| **AppStream Metadata** | `packaging/linux/org.hikolauncher.hikoLauncher.metainfo.xml` | Validated schema fields, release `0.5.0`, license `GPL-3.0-only`, and desktop ID match (`org.hikolauncher.hikoLauncher`). |
| **Flatpak Manifest** | `packaging/flatpak/org.hikolauncher.hikoLauncher.yml` + `README.md` | Least-privilege manifest audited; sandbox constraints honestly documented. *Not locally built* because `flatpak-builder` and `org.kde.Sdk//6.8` are not installed on this host. |

---

## 6. Visual Inspection & UI Polish (Stage 5.0F)

Inspected all 7 new `v0.5.0` screenshots archived in `archives/screenshots-m5.0/` (`m50a_01..03.png` + `m50_04_settings_backups.png`, `m50_05_settings_updates.png`, `m50_06_settings_storage_audit.png`, `m50_07_server_config_skinsync_1024x640.png`). Visual review caught and fixed 3 literal `&&` strings in non-mnemonic `QLabel` titles (`Backups && Recovery`, `Storage && Cleanup`, `Disk Usage && Cleanup`) in `src/pages/SettingsPage.cpp`.

---

## 7. Known Remaining Limitations (Honest)

- **Unmodified Vanilla Client Observers (Custom Skins):** Unmodified Vanilla Minecraft Java Edition enforces Mojang RSA signatures (`yggdrasil_session_pubkey.der`) and `*.minecraft.net` URLs inside `authlib`. Displaying arbitrary private local PNGs to an unmodified Vanilla client is technically impossible without uploading personal skins to a public third-party signing service (such as MineSkin), which breaks offline LAN/ZeroTier privacy. Mutual skin visibility works across CustomSkinLoader-supported Fabric (`26.3`, `1.21.1`), Forge (`1.20.1`), NeoForge (`1.21.1`) profiles and compatible external launchers (`ExtraList`).
- **Remote Second-Peer ZeroTier WAN Multiplayer:** Local non-destructive ZeroTier detection, Arch Linux `0600 authtoken.secret` respect, `zt*` interface discovery, strict bind validation, and secret-free invitations are verified. A live remote second-peer WAN join over an authorized test ZeroTier network remains **unverified** because no authorized test ZeroTier network and second remote machine were available without altering personal ZeroTier memberships.
- **Production Ed25519 Signing Key Intentionally Unconfigured:** `LauncherUpdateService` ships with an intentionally empty production public key so no test or unprovisioned key can ever be trusted by accident. All Ed25519 signature verification, tamper rejection, downgrade protection, and dual-binary rollback paths are verified with isolated ephemeral test keypairs in Suites 161–162.
- **Flatpak Local Build Not Executed:** `flatpak-builder` and `org.kde.Sdk//6.8` are not installed on this Arch Linux host; the Flatpak manifest is provided with least-privilege permissions and documented sandbox limits in `packaging/flatpak/README.md`, while AppImage and Arch Linux `.pkg.tar.zst` were built and live-executed.
- **Persistent Hosting Session Scope:** `hikoServerSupervisor` runs strictly inside the current Linux user session without root privileges or silent `loginctl enable-linger` changes.
- **Post-5.0 Roadmap:** Microsoft OAuth device-code sign-in, player management UI (`ops`/`whitelist`/`bans`), production release signing key provisioning, remote second-peer ZeroTier testing, and CurseForge live API verification once personal API access is configured.
