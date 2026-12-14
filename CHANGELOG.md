# Changelog

## [0.7.0] — 2026-12-14 — Milestone 7.0: Edition Separation & Production Release Preparation

### Changed & Enforced — Official Microsoft-Only Primary Edition (`org.hikolauncher.hikoLauncher`)
- **Core Microsoft-Only Account & Entitlement Enforcement (`AccountRepository.cpp`, `MinecraftLaunchBuilder.h/.cpp`, `MinecraftLauncherService.cpp`, `SettingsPage.cpp`, `MainWindow.cpp`):**
  - Removed local/offline account creation (`+ Add Local Account` and local skin/Experimental Vanilla Skin UI removed; `AccountRepository::createLocalAccount()` unconditionally disabled).
  - Enforced genuine Microsoft authentication + verified Minecraft: Java Edition entitlement (`microsoftOwnsJava == true`, valid 32-hex Mojang UUID, valid non-`"0"` access token) at the core `MinecraftLaunchBuilder` and `MinecraftLauncherService` levels across GUI, CLI, and imported databases — zero settings flag, environment variable, hidden menu, or imported SQLite record can bypass ownership verification.
  - Unconditionally stripped all `-Dminecraft.api.*` overrides from JVM launch arguments and removed local `VanillaSkinSessionService` authlib invocation from the launch path.
  - Preserved explicit verified offline singleplayer continuity strictly for a previously genuinely authenticated & entitled Microsoft account (`ownsMinecraftJava == true` + `microsoftLastVerifiedAt`).
- **Configured Registered Microsoft Entra Public Client ID (`MicrosoftAuthService.h/.cpp`):**
  - Configured primary edition with hikoLauncher's dedicated registered Entra public native Client ID (`2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`) and RFC 8252 loopback redirect path (`/oauth/callback`), with **zero embedded client secret** and full PKCE (`S256`) + constant-time `state` protection. *(Mojang Game Service API review approval remains the external blocker prior to live production sign-in.)*
- **Non-Destructive `v0.6.0` Data Migration (`AccountRepository.cpp`, `SettingsPage.cpp`):**
  - Existing `v0.6.0` SQLite local profile rows, Minecraft instances, worlds, mods, presets, dedicated servers, and backups are preserved completely untouched. Legacy local accounts appear read-only (`Legacy local profile (read-only) — Microsoft authentication required to launch`) alongside an amber migration banner in **Settings → Accounts**, and are never silently deleted or converted into Microsoft accounts.
- **Enhanced Linux Keyring Diagnostics (`SecretStore.cpp`, `docs/TROUBLESHOOTING.md`):**
  - Improved desktop environment (`$XDG_CURRENT_DESKTOP`) and Flatpak portal diagnostics for GNOME Keyring, KDE KWallet, KeePassXC Secret Service, minimal window managers, and custom sessions (such as KohikoDE). Never stores refresh tokens in plaintext and never auto-installs or reconfigures user daemons.

### Added — Edition Separation, CI/CD, Maintenance & Production Packaging
- **Separate Private Local-Profile Edition (`hikoLauncher Local`, `org.hikolauncher.Local`, private repo `loji8mode/hikoLauncher-Local`):**
  - Created an isolated independent local-profile development edition (`hikoLauncher-local`, `hikoServerSupervisor-local`, `~/.local/share/hikoLauncher-Local`, `~/.config/hikoLauncher-Local`, distinct amber/slate icon) with all Microsoft OAuth, Xbox Live, XSTS, Minecraft Services, `SecretStore`, and Entra Client ID code removed; verified side-by-side coexistence with zero collisions.
- **GitHub Actions CI & Maintainer-Authorized Release Workflows (`.github/workflows/ci.yml`, `.github/workflows/release.yml`, `.github/ISSUE_TEMPLATE/`, `.gitleaks.toml`):**
  - Added minimal-permission CI workflow running Ubuntu 24.04 GCC Release build + `ctest` (backend + GUI), Clang ASan+UBSan, Gitleaks history scanning, and DEB candidate artifact checksums.
  - Replaced tag-triggered release workflow with explicit `workflow_dispatch`-only release candidate / draft release workflow keeping offline Ed25519 signing keys outside the repository.
- **Documentation & Mojang API Review Readiness:**
  - Added `docs/MOJANG_APPID_REVIEW_DRAFT.md`, `docs/TROUBLESHOOTING.md`, `docs/RELEASE_PROCESS.md`, and `docs/SECURITY_AUDIT_v0.7.0.md`; updated `README.md`, `SECURITY.md`, `PRIVACY.md`, `CONTRIBUTING.md`, `docs/INSTALLATION.md`, `docs/LINUX_COMPATIBILITY.md`, `docs/THIRD_PARTY_NOTICES.md`, and AppStream `metainfo.xml`.
  - Prepared local official website Downloads page (`downloads.html`, updated `index.html` & `sitemap.xml` in `~/hikoLauncher-website`, held locally prior to publication).
- **Complete Multi-Distro Production Packages (`archives/packages-m7.0/`):**
  - Optimized `packaging/rpm/hikolauncher-opensuse.spec` (`%global debug_package %{nil}`, Release build, `strip --strip-unneeded`, `xvfb-run` `%check`), shrinking the openSUSE Leap 15.6 RPM from **54 MB → 2.9 MB**.
  - Built and cross-distribution verified all production artifacts: Universal `GLIBC_2.34` AppImage (`33 MB`), Portable `.tar.gz`, native Arch `.pkg.tar.zst`, AUR `hikolauncher` & `hikolauncher-bin` recipes, GPG-signed custom `pacman` repository (verified via isolated `fakeroot pacman`), Debian 12 `.deb` (`2.9 MB`), Ubuntu 24.04 LTS `.deb` (`3.3 MB`), Fedora 41 `.rpm` (`2.7 MB`), openSUSE Leap 15.6 `.rpm` (`2.9 MB`), Flatpak bundle + Flathub-ready manifest, verified corresponding source archive, and `SHA256SUMS.txt`.
- **Expanded Verification (`193/193` Suites + `hiko_gui_test`):**
  - Added Suites 190–193 covering Microsoft-only core enforcement, legacy `v0.6.0` non-destructive migration, registered Client ID & keyring diagnostics, and edition coexistence isolation — **100% passing** under GCC 16.2.1 Release, GCC 16.2.1 ASan+UBSan, Clang 23.1.7 ASan+UBSan, and all 4 KVM distro VMs (`0` warnings, `0` sanitizer errors, `0` Gitleaks leaks).

## [0.6.0] — 2026-12-13 — Milestone 6.0: Microsoft Authentication, ZeroTier Skin Synchronization & Universal Linux Support

### Added — Genuine Microsoft / Minecraft Java Edition Authentication & Credential Security
- **Complete Official Authentication Pipeline (`MicrosoftAuthService.h/.cpp`, `AccountRepository.*`, `Database.cpp` Schema v13):**
  - Implemented RFC 7636 OAuth 2.0 Authorization Code + PKCE (`S256`) using RFC 8252 ephemeral `127.0.0.1:0` loopback callback in the real system browser (zero embedded login webview, zero password collection, zero embedded secrets, zero third-party client IDs).
  - Full chain: Microsoft OAuth 2.0 token exchange → Xbox Live (`user.auth.xboxlive.com`) → XSTS (`xsts.auth.xboxlive.com` with explicit `XErr` codes `2148916233`/`2148916235`/`2148916236`/`2148916238`) → Minecraft Services (`login_with_xbox`, with actionable HTTP `403` application-approval handling) → Java Edition entitlement verification (`/entitlements/mcstore`) → Official Profile/UUID/skin/cape retrieval (`/minecraft/profile`) → Automatic silent refresh → Official skin upload (`POST /minecraft/profile/skins`, Classic & Slim) with explicit confirmation.
  - Authored complete owner registration guide in `docs/MICROSOFT_APP_REGISTRATION.md`. *(Verified end-to-end against controlled loopback OAuth/XBL/XSTS/MC Services fixtures in Suite 187; live production sign-in and `online-mode=true` multiplayer remain pending owner Entra Client ID + Mojang Game Service API review.)*
- **Secure Linux Credential Storage (`SecretStore.h/.cpp`):**
  - Implemented `LibSecret` (`libsecret-1`), `KWalletDBus` (`Qt6::DBus`), and explicit **`SessionOnlySecretStore` (strictly in-memory)** fallback with `OPENSSL_cleanse` memory wiping — zero plaintext tokens in SQLite, `settings.ini`, logs, exports, or backups.
- **Complete Account Management UI (`MicrosoftAuthDialog.h/.cpp`, `SettingsPage.cpp`) & Official Launch Isolation (`MinecraftLaunchBuilder.*`, `MinecraftLauncherService.*`):**
  - Added `+ Sign in with Microsoft…`, browser-authorization progress/cancel dialog, keyring storage indicator, account-state badges (`Authenticated`, `Expired`, `No Java Entitlement`, `Local / Offline`), `Reauthenticate`, `Upload Official Skin…`, and `Remove Account` (wiping `SecretStore`).
  - Official Microsoft launches use `userType=msa`, genuine UUID/access token/XUID, strictly enforce verified Java Edition entitlement, unconditionally strip `-Dminecraft.api.*` overrides, never touch `VanillaSkinSessionService` or `LocalSkinService`, and mask sensitive arguments in logs.

### Added — ZeroTier Encrypted TLS Cosmetic Sync & `Vanilla + hiko Cosmetic Support`
- **Encrypted Cosmetic Distribution (`ServerSkinSyncService.h/.cpp`, `CosmeticSyncBridge.h/.cpp`):**
  - Upgraded `ServerSkinSyncService` to `QSslServer` TLS 1.2/1.3 with persisted per-server ECDSA P-256 X.509 certificates (`0600` private keys) and strict constant-time SHA-256 certificate fingerprint pinning.
  - Refuses wildcard `0.0.0.0`/`::` binds (explicit private/ZeroTier interface selection only).
  - Added authenticated UUID & username cosmetic lookup/texture endpoints (`/hiko/v1/cosmetics/by-uuid/...`, `/by-name/...`, `/textures/...`, `/list`, `PUT /hiko/v1/skins/...` with `X-Hiko-Player-Uuid`) gated by scoped per-player HMAC-SHA256 credentials, ±120 s timestamps, nonce replay protection, and revocation.
  - Added loopback-only `CosmeticSyncBridge` (`127.0.0.1:0`) gated by per-launch `X-Hiko-Bridge-Token` + loopback `Host:` validation and SHA-256 verified PNG caching.
- **Optional Lightweight Pure-Java Cosmetic Agent (`java/cosmetic-agent/` → `hiko-cosmetic-agent.jar`, 8.7 KB):**
  - Opt-in per-profile (`Vanilla + hiko Cosmetic Support`) zero-dependency Java instrumentation agent that intercepts ONLY `getPackedTextures` & `unpackTextures` (preserving official capes/elytras and leaving authentication, official JARs, and mod loaders 100% untouched).
  - **Live Two-Client Verification (12/12 Screenshots in `archives/screenshots-m6.0/`):** Visually verified mutual Classic (4px) / Slim (3px) rendering, live skin update propagation, and full TLS/Minecraft server restart recovery across **Minecraft `26.4`, `26.3`, and `1.21.4`** bound to local ZeroTier interface `10.235.134.45`. *(Physical second-machine ZeroTier test honestly reported as pending an authorized second host.)*

### Added & Verified — Universal Linux Portability, All 9 Package Formats & Cross-Distro VM Verification
- **Portability & Desktop Integration:**
  - Audited and generalized `DirectoryOpener` (Flatpak portal-first, neutral DE file managers, strict `http`/`https` allowlist, clean child environment stripping AppImage `LD_LIBRARY_PATH`), `JavaRuntimeService` (added `/app/jre`, `/usr/lib/sdk`), headless `--version` fast path (`main.cpp`), Qt 6.4.2 compatibility (`QTimeZone(0)`, `colorScheme()` version guard, `RetryingHttpGet` transfer-timeout normalization), OpenSSL 3.x/4.x portability (`X509_NAME_new()`), and Fedora `DEFAULT` crypto-policy `SHA1withRSA` PKCS#1 v1.5 fallback (`VanillaSkinSessionService.cpp`).
- **All 9 Linux Packaging Formats (`packaging/`, `archives/packages-m6.0/`):**
  1. Universal `GLIBC_2.34` / `GLIBCXX_3.4.21` **AppImage** (built on Debian 12 with X11 + Wayland Qt6 plugins, verified cross-distro on Debian 12, Ubuntu 24.04 LTS, Fedora 41, Arch Linux, and openSUSE via `--appimage-extract-and-run`).
  2. Portable Linux `.tar.gz` archive.
  3. Native Arch Linux `.pkg.tar.zst` (`makepkg`).
  4. AUR source recipe (`packaging/aur/hikolauncher/{PKGBUILD,.SRCINFO}`).
  5. AUR binary recipe (`packaging/aur/hikolauncher-bin/{PKGBUILD,.SRCINFO}`).
  6. Native Debian 12 & Ubuntu 24.04 LTS `.deb` packages (built & lifecycle-verified inside KVM VMs).
  7. Native Fedora 41 `.fc41.x86_64.rpm` (built with `rpmbuild -bb` including `%check` 189+GUI tests & `dnf` lifecycle-verified inside KVM VM).
  8. Native openSUSE `.rpm` (`packaging/rpm/hikolauncher-opensuse.spec`).
  9. Least-privilege **Flatpak** bundle (`org.kde.Platform//6.10`, `openjdk21//25.08`, built, tested `189/189` + `hiko_gui_test` inside SDK, installed & GUI-verified under `xvfb-run`).
- **Tests, Sanitizers & Security Audit:**
  - Expanded backend suite to **189/189 suites** (Suites 187–189 covering Microsoft OAuth+PKCE+SecretStore+launch isolation, ZeroTier TLS+cert-pinning+HMAC+CosmeticSyncBridge, and Linux portability/URL validation) + `hiko_gui_test`.
  - **100% passing** under BOTH **GCC 16.2.1 ASan+UBSan** AND **Clang 23.1.7 ASan+UBSan**, plus **Gitleaks `0` leaks**. Documented in `docs/SECURITY_AUDIT_v0.6.0.md` and `docs/LINUX_COMPATIBILITY.md`.

## [0.5.4] — 2026-12-13 — Milestone 5.4: Bug Fixes, Runtime Reliability & Final Security Stabilization

### Fixed — Preset Dialog Crash, GUI Lifetime Audit & Preset Usability
- **Fixed Reproducible `SIGSEGV` in `ApplyTemplatePreviewDialog` (`TemplateEditorDialog.h/.cpp`, `PresetService.h/.cpp`, `PresetModels.h`, `DependencyResolver.cpp`):**
  - Root cause: `ApplyTemplatePreviewDialog::onPreviewTreeChanged()` synchronously invoked `startResolution()` → `m_tree->clear()` inside `QTreeWidgetItem::setData` (`qtreewidget.cpp:1811`) before Qt's parent tristate propagation loop finished, causing an immediate use-after-free (`p = 0xb`). Additionally, `DependencyResolutionCoordinator::checkDoneAndSolve()` emitted `resolutionFinished` synchronously on warm cache hits.
  - Replaced synchronous tree rebuilding with a coalesced `QTimer` (`scheduleResolution()`, `25 ms`), stable `(profileId, entryKey)` identifiers, `m_expectedGeneration` staleness guards, manual parent tri-state checkbox updates (`& ~Qt::ItemIsAutoTristate`), and `Qt::QueuedConnection` terminal signals across `DependencyResolutionCoordinator` and `PresetApplicationCoordinator`.
  - **Audit & Remediation of 6 Additional Synchronous Destruction / Re-Entrant GUI Lifetime Bugs:** Fixed deferred recalculation/destruction in `MissingDependenciesDialog::onTreeItemChanged`, `DependencyDialog::onTreeItemChanged`, `ContentUpdateDialog::onItemCheckChanged`, `CreateServerWizard::onModTableItemChanged` (deferring modal `QMessageBox` + `setRowCount(0)`), `SettingsPage` (`m_accountsList::itemDoubleClicked`), and `HomePlayPage` (`m_profileList::itemDoubleClicked`). Also removed a leftover CurseForge API key hint in `ModpackInstallDialog.cpp`.
- **Preset Usability & Editor Layout Polish (`PresetService.*`, `TemplateEditorDialog.*`):**
  - Replaced opaque Modrinth project IDs (e.g. `AANobbMI`, `gvQqBUqZ`) with real human-readable project titles resolved from verified Modrinth metadata and cached offline via `ProviderCache` (`modrinth:project:<id>`), with explicit `Modrinth Project (<id>)` fallback only when no title is available.
  - Added `PresetItemPlanStatus::ExcludedByUser` so unchecked incompatible mods remain visible and re-checkable in the preview tree while being excluded from dependency resolution — automatically removing dependencies exclusive to excluded mods while preserving shared dependencies.
  - Disabled **Apply Preset** while blocked or recalculating, added full tooltips across every column, widened the preview dialog (`1080×680`), and fixed clipped `"Compatible"` `QComboBox` text in the Preset Editor (`TemplateEditorDialog`) with `38 px` row height, compact cell combo padding, dynamic column width (`>= 144 px`), and async Modrinth title resolution.

### Added & Improved — Bounded Network Retries & Download Recovery
- **Shared Bounded Retry Policy (`NetworkRetryPolicy.h/.cpp`):**
  - Implemented a single shared retry classifier & cancellation-safe `RetryingHttpGet` helper with bounded exponential backoff (`1 s`, `2 s`, `4 s`; max 3 retries), HTTP `Retry-After` honoring (delta-seconds & RFC 1123 HTTP-date), per-request transfer timeouts, and URL credential/query sanitization in logs.
  - Covers transient DNS failures (`QNetworkReply::HostNotFoundError`), temporary network/connection resets, timeouts, HTTP `429`, and transient HTTP `5xx` (`500`/`502`/`503`/`504`). Never retries explicit cancellation, TLS/SSL errors, or permanent 4xx errors; never bypasses TLS validation or hardcodes DNS/IPs.
  - Applied across `DownloadManager`, `MinecraftVersionService`, `MinecraftLauncherService` (version JSON & asset index), `JavaInstallerService`, `LoaderMetadataService`, and `ServerInstallerService`, with retry status reported to `TaskManager` and actionable `Retry` callbacks on failed installs that reuse already-verified shared cache files.

### Security — Targeted `VanillaSkinSessionService` Audit & Hardening
- **Hardened `VanillaSkinSessionService` (`VanillaSkinSessionService.h/.cpp`, `MinecraftLaunchBuilder.cpp`, `MinecraftLauncherService.cpp`):**
  - Enforced `peerAddress().isLoopback()`, capped concurrent connections (`32`) and registered players (`64`), added HTTP `Host:` header validation (`403` on non-loopback hosts to prevent browser DNS rebinding), rejected `Transfer-Encoding` & duplicate/invalid `Content-Length` (`400`/`413`), unsupported methods (`405`), and path traversal / null bytes (`400`).
  - Enforced strict 64-hex SHA-256 texture IDs (`400` on malformed IDs), `DataPaths::isPathStrictlyInside` + symlink refusal on texture reads/cache writes, orphan texture pruning, and fail-closed `join`/`hasJoined` (`403`/`204` by default unless explicitly opted in for controlled testing, rejecting non-`"0"` `accessToken`, single-use 30 s TTL join records).
  - Stripped `-Dminecraft.api.*` properties unconditionally when `accountType != AccountType::Local` so official Microsoft accounts never interact with the local loopback skin service.
  - Documented `SHA1withRSA` strictly as a legacy Mojang `authlib` protocol compatibility requirement.

### Verified
- **Live Vanilla `26.4` Skin Verification:** Verified Classic (4px), updated Classic, Slim (3px), outer 3D layers, and disabled default skin in genuine native Minecraft `26.4` F5/F2 screenshots (`archives/screenshots-m5.4/v054_mc264_*.png`) against the hardened `VanillaSkinSessionService` (complementing existing `26.3` and `1.21.4` F5/F2 verification).
- **Automated & Real Qt GUI Stress Testing:** Expanded `hiko_models_test` to **186/186 suites** (adding hardened Vanilla security, controlled-fixture network retry/recovery, preset title/exclusion, and modded 4-loader regression suites) AND added a new real Qt GUI test binary **`hiko_gui_test`** executing **120 rapid preset checkbox toggles**, parent/child tri-state toggles, multi-profile switches, and mid-flight dialog destruction — **100% passing** under both **GCC 16.2.1 (`0` warnings)** and **Clang 23.1.5 ASan+UBSan (`halt_on_error=1`, `0` errors)**!

## [0.5.3] — 2026-12-13 — Milestone 5.3: Experimental Vanilla Skin Support

### Added & Verified
- **Real Local Experimental Vanilla Skin Support (`VanillaSkinSessionService.h/.cpp`, `MinecraftLaunchBuilder.*`, `MinecraftLauncherService.*`, `LocalSkinService.*`, `SettingsPage.cpp`):**
  - Replaced the previously nonfunctional Settings toggle with a genuine, widget-free loopback-only (`127.0.0.1`, ephemeral port) local `authlib` session & texture service inside `hiko_core`.
  - Generates an ephemeral in-memory **RSA-2048** keypair per launcher session (`EVP_RSA_gen(2048)`), exports X.509 SPKI DER Base64 on `GET /publickeys`, and signs Base64 `textures` properties with `SHA1withRSA` (`EVP_sha1()`) — never forging Mojang keys, never patching official shared Minecraft JARs, never converting profiles to Fabric/Forge/NeoForge, and never uploading skins externally.
  - **Dual-protocol Vanilla support:**
    - **Minecraft `26.x+` (`authlib 10+`):** Launches with `-Dminecraft.api.discovery.host=http://127.0.0.1:<port>/discovery` serving `/discovery` (with loopback `validUris` and `SESSION/verify`), `/publickeys`, `/session/minecraft/profile/{profileId}`, and `/textures/{sha256}`.
    - **Minecraft `1.20`–`1.21.x` (`authlib 6.x`):** Launches with `-Dminecraft.api.env=custom` + loopback host properties and pre-populates `<assetsDir>/skins/<guavaSha1[0..2]>/<guavaSha1>` (exact Guava UTF-16LE SHA-1 hash used by `SkinManager$TextureCache`) so `SkinTextureDownloader` loads the local custom PNG directly from disk with zero external Mojang requests.
  - **Live In-Game F5/F2 Verification:** Visually verified in genuine native Minecraft F2 screenshots across **both Vanilla `26.3` and Vanilla `1.21.4`** for Classic (4px arms), updated Classic skin on relaunch, Slim (3px arms), transparent 3D outer Hat/Jacket/Sleeve/Pants layers, and clean restoration to native default Vanilla skins when disabled.
  - **Vanilla Multiplayer Investigation:** Empirically tested two independent unmodified Vanilla `26.3` clients against both a standard `online-mode=false` Vanilla server (server sends empty `GameProfile` properties → default skins) and a shared-session `online-mode=true` Vanilla server pointed at `VanillaSkinSessionService` (mutual Classic & Slim rendering proven with zero mods!). Documented exact multiplayer boundaries honestly in `docs/MULTIPLAYER_SKINS.md` and `Settings → Accounts` (keeping feature clearly labeled **Experimental**).
  - **Modded Skin Preservation:** Existing Fabric, Forge, and NeoForge CustomSkinLoader + `ServerSkinSyncService` behavior remains 100% untouched.
  - **Tests:** Expanded automated suite from 182 to **183 suites** (Suite 183 covering `VanillaSkinSessionService` RSA-2048 sign/verify, live loopback HTTP endpoints, protocol selection, Guava UTF-16LE cache, and `LocalSkinService::evaluateProfileSkinSupport`).

## [0.5.2] — 2026-12-07 — Milestone 5.2: Release Cleanup, Stability & Real Download Queue

### Removed & Cleaned Up
- **Abandoned CurseForge Scraping & Removed API-Key Clutter:** Deleted `CurseForgeWebProvider`, removed CurseForge from automatic catalog searches, removed the CurseForge API key input section from Settings → Content Sources, and removed 6 `NotImplemented (Planned)` roadmap placeholders from `ContentProviderRegistry` while preserving compatibility with existing CurseForge modpack manifests, historical provenance attribution, and explicit GitHub/GitLab/Direct HTTPS URL/local-file imports.
- **Removed ALL Remaining Prototype / Mock Elements:** Deleted `MockData.h/.cpp` (extracting the real read-only probe into `SystemProbe.h/.cpp`), `BackendBoundary.h`, dead mock `ServerManagerDialog`, `ServerModAnalysisDialog`, `BackupManagerDialog`, `ServerModImportDialog`, `SelectContentVersionDialog`, `UpdateDialog`, `BackupCreateDialog`, and `BackupRestoreDialog`; removed `+ Queue Mock Download`, simulated speeds/progress, `Show 'GUI Prototype / Mock' indicators`, fake `(Planned)` languages, clickable `Sign in with Microsoft (Planned)`, `Backup... (Planned)` (replaced with real `BackupService`), and `GUI Prototype v0.1.0` diagnostics text.
- **Removed Routine Launch Tray Notifications:** Removed `TrayManager::showAutoHideNotice()` and `showBackgroundNotice()` desktop/tray balloon popups so hikoLauncher silently hides to the system tray when Minecraft launches without interrupting gameplay.

### Added & Fixed
- **Compact `CurseForge ↗` Website Button (`ContentBrowserPage`, `HtmlSanitizer`):** Added a compact button with the CurseForge icon and external-link indicator (`↗`) in Browse opening the official CurseForge Minecraft website (or corresponding search query URL) in the default browser — zero embedded browser, zero HTML fetching, zero API keys.
- **Fixed Indefinite Browse Loading (`ContentBrowserManager`, `ModrinthProvider`, `ContentBrowserPage`):** Fixed the synchronous warm-cache/unsupported emit race where `unifiedSearchFinished` arrived before `m_expectedRequestId` was assigned; added `Qt::QueuedConnection` terminal delivery, explicit 6-state `SearchTerminalState` (`Success`, `Empty`, `Failed`, `TimedOut`, `Cancelled`, `Unsupported`), `12s` transfer timeout + `16s` search deadline timer, and actionable Retry UI. Verified across **120 controlled rapid category-switch / warm-cache / cancel / timeout stress sequences** and live Modrinth searches across Mods, Resource Packs, Shaders, Modpacks, and Data Packs.
- **Direct One-Click Mod Installation (`DependencyModels.h`, `ContentBrowserPage`):** Clicking **Install** on a compatible Modrinth mod, resource pack, shader pack, or data pack now immediately resolves and installs required compatible dependencies (never optional deps) via `ContentTransactionService` without showing a redundant confirmation dialog. Confirmation is retained only when a genuine decision is needed (conflicts, reinstalling/replacing files, pinned changes, unverified/incompatible artifacts, external-only downloads, or modpacks).
- **Real Application-Wide Download & Task Queue (`TaskManager`, `AppState`, `DownloadsManagerDialog`, `MainWindow`):** Built a widget-free `TaskManager` in `hiko_core` connected to Minecraft installs, Java runtime installs, content/dependency transactions, modpacks, dedicated server installs, backups/restores, and launcher updates, paired with a modeless `DownloadsManagerDialog` showing honest bytes/indeterminate progress, computed-only ETAs, safe `QPointer`-guarded cancellation/retry, non-destructive `Clear Completed`, and a clean `No active tasks` empty state.
- **Tests:** Expanded automated suite from 177 to **182 suites** (Suites 178–182 covering `TaskManager`, 120-sequence Browse stress & timeout verification, direct-install confirmation policy, silent tray policy, and live 5-category Modrinth verification) — **182/182 passing** under GCC 16.2.1 (`0` warnings) and Clang 23.1.5 ASan+UBSan (`halt_on_error=1`, `0` errors).

## [0.5.1] — 2026-12-07 — Milestone 5.1: Public Release, Full Security Audit, 4-Loader Skins, Unified Content & Linux Distribution

### Security Hardening (18/18 Audit Findings Remediated)
- **Multiplayer Skin Sync Authorization Redesign (`ServerSkinSyncService`, `ServerNetworkDialogs` — `HIKO-SEC-001`, `009`):** Replaced shared server tokens with separated roles (public read-only CustomSkinAPI vs narrowly scoped per-player credentials stored `0600` vs local host admin), OpenSSL **HMAC-SHA256** request signing (`X-Hiko-Key-Id`, `X-Hiko-Timestamp` ±120 s window, `X-Hiko-Nonce` bounded replay cache, `X-Hiko-Signature` — zero cleartext secret on wire; legacy `X-Hiko-Skin-Token` rejected `401`), single-use expiring invite registration (`POST /hiko/v1/register`), credential revocation & admin rotation, server-authoritative owner derivation, bounded reads, HTTP smuggling header rejection, LRU rate-limit eviction, symlink rejection, `X-Content-Type-Options: nosniff`, and 100% secret-free server invitations.
- **Supervisor IPC Safety (`ServerSupervisorDaemon`, `ServerSupervisorProtocol`, `ServerSupervisorClient` — `HIKO-SEC-002`, `017`):** Fixed re-entrant `m_clients` iterator UAF with `QPointer<QLocalSocket>`, capped receive buffers & concurrent clients (max 32), and switched runtime leaf directory creation to atomic `::mkdir(native, 0700)`.
- **Backup & Recovery Hardening (`BackupService`, `AppState` — `HIKO-SEC-004`, `005`, `006`, `014`):** Switched `BackupScope::Database` to WAL-safe SQLite `VACUUM INTO` (`0600`), persisted `pausedServerId` in crash journals before `save-off` so `recoverInterruptedBackups()` & supervisor reconnect restore `save-on`, added restore crash journals, enforced valid 64-char hex SHA-256 and 1-to-1 ZIP completeness in `verifyBackupArchive()`, strictly scoped `deleteBackup()` to non-symlink `.hikobackup.zip` files inside `effectiveDestinationDir()`, blocked overwriting profiles locked by detached clients, and refined secret exclusion patterns + `settings.ini` secret scrubbing.
- **Updater, Archive & Network Hardening (`LauncherUpdateService`, `ContentArchiveReader`, `ArchiveExtractor`, `DataPaths`, `RemoteMediaCache`, `LocalSkinService`, `DownloadManager`, `MinecraftLauncherService` — `HIKO-SEC-003`, `007`, `008`, `010`, `011`, `012`, `013`):** Enforced strict SemVer 2.0.0 validation, `EVP_PKEY_ED25519` key-type check, staging containment, internal package-manager guard, streaming bounded downloads, pre-update DB snapshot rollback, unsigned `quint64` ZIP/NBT bounds, Unix special-file rejection, native `minizip` extraction replacing external `unzip`, multi-level ancestor symlink canonicalization, `isPublicRemoteHttpsUrl()` SSRF blocker, and persistent `/proc`-verified detached-client running-profile locks.
- **Native `libxml2` HTML Sanitizer & AppImage Isolation (`CurseForgeProvider`, `CurseForgeWebProvider`, `ProcessSignalGuard`, `packaging/` — `HIKO-SEC-015`, `016`, `018`):** Replaced regex HTML stripping with bounded `libxml2` DOM parsing (`HTML_PARSE_NONET`), pinned `appimagetool 1.9.1` with SHA-256 verification in `0700` cache, preserved/restored `HIKO_ORIG_LD_LIBRARY_PATH` & `HIKO_ORIG_QT_PLUGIN_PATH` for child processes, and added non-destructive XDG `hikoLauncher` vs legacy `hikoLauncher-dev` root resolution.

### Added & Improved
- **4-Loader Multiplayer Skin Support:** Live-verified mutual Classic/Slim + 3D outer layer + live skin update + supervisor survival + restart persistence across **Fabric `26.3`**, **Fabric `1.21.1`**, **Forge `1.20.1`**, and **NeoForge `1.21.1` (`21.1.268`)** (fixed Forge/NeoForge `BootstrapLauncher` `client-<mc>-<form>-extra.jar` + `-DignoreList` classpath exposure so `SystemClassLoader.getResource("version.json")` succeeds for CustomSkinLoader).
- **Experimental Vanilla Skin Option:** Added opt-in **Settings → Accounts → Experimental Vanilla Skins** toggle (default Off) with explicit limitation warning.
- **Individual Provider Icons & Badges (`IconFactory`, `ContentBrowserPage`, `ContentDetailDialog`):** Replaced `Modrinth +1` provider-count badges with compact individual **`[Icon] Name`** provider pills (Modrinth green `#1BD96A`, CurseForge orange `#F16436`, neutral others) and added provider icons to source selectors; removed internal `(M3.2)` tag from modpack cards.
- **CurseForge Keyless Architecture (`CurseForgeWebProvider`):** Added native `libxml2` HTML catalog/details/files parser tested on local fixtures, honoring Overwolf/CurseForge Terms of Use (live scraping disabled by default) with one-click **Search CurseForge Web** + local import fallback alongside official user-key `CurseForgeProvider`.
- **Distribution & Release Infrastructure:** Stripped `46 MB` x86_64 AppImage, `5.5 MB` portable Linux tarball, `3.2 MB` native Arch `.pkg.tar.zst`, AUR `hikolauncher` & `hikolauncher-bin` recipes (`PKGBUILD` + `.SRCINFO`), GPG-signed `pacman` repository tooling (`packaging/pacman-repo/`), verified `minizip-ng 4.0.7` Flatpak checksum, pinned GitHub Actions CI/release workflow, and full public release documentation (`SECURITY.md`, `PRIVACY.md`, `CONTRIBUTING.md`, `docs/`).
- **Tests:** Expanded from 165 to **177 automated suites** passing under both GCC 16.2.1 (`0` warnings) and Clang 23.1.5 ASan+UBSan (`halt_on_error=1`, `0` errors).

## [0.5.0] — 2026-12-07 — Milestone 5.0: Multiplayer Skin Synchronization, Backups, Signed Updates, Optimization & Linux Distribution

### Added
- **Multiplayer Local Account Skin Synchronization (`ServerSkinSyncService.h/.cpp`, `LocalSkinService.*`, `ServerProcessManager.*`, `ServerSupervisorDaemon.*`, `AppState.*`, `ServerNetworkDialogs.*`, `LocalServersPage.*`, `CreateServerWizard.*`, SQLite Schema v11):**
  - Added additive transactional SQLite **schema v10 → v11** migration adding `skin_sync_enabled`, `skin_sync_port`, and per-server random `skin_sync_token` to `dedicated_servers` while preserving all existing data.
  - Built widget-free per-server **`ServerSkinSyncService`** hosted inside `ServerProcessManager` / headless **`hikoServerSupervisor`** (surviving GUI exit and server restarts), bound strictly to the server's configured network address (Localhost / LAN / ZeroTier — never publicly exposed by default), implementing CustomSkinLoader's exact `CustomSkinAPI` (`GET /csl/{USERNAME}.json`, `GET /csl/textures/{SHA256}`), secret-free `GET /hiko/v1/extralist` for external compatible launchers, `GET /hiko/v1/health`, and token-authenticated `PUT`/`DELETE /hiko/v1/skins/{USERNAME}` with constant-time token checks, `ownerAccountId` anti-hijack locking (`403`), bounded `2 MiB` PNG validation, Classic/Slim metadata preservation, per-IP rate limiting, path-traversal protection, orphan texture GC, and persistent `<serverRoot>/skin_sync/` storage.
  - Wired `LocalSkinService::prepareProfileLaunchSkins(..., multiplayerSkinSyncRootUrl)` to configure CustomSkinLoader with the server's `CustomSkinAPI` endpoint ahead of `LocalSkin`, plus immediate live skin republishing (`AppState::syncAccountSkinToRunningServers()`) and explicit UI configuration in `CreateServerWizard`, `LocalServersPage`, and `ServerInvitationDialog` (`Share...`).
  - Documented unmodified Vanilla observer limitations honestly (`authlib` enforces Mojang RSA signatures and `*.minecraft.net` URLs).
- **Native Backup & Recovery System (`BackupService.h/.cpp`, `SettingsPage.cpp`, `AppState.*`, SQLite Schema v12):**
  - Added additive transactional SQLite **schema v11 → v12** migration adding the `backups` table plus `BackupPreferences` and `UpdatePreferences`.
  - Built widget-free `.hikobackup.zip` engine supporting 8 scopes (Singleplayer World, Client Profile, Dedicated Server Full/World-Only, Skins & Accounts metadata, Presets, Launcher Settings, WAL-safe SQLite DB Snapshot, and Full User Data) while strictly excluding shared downloaded binaries and all credentials/tokens/API keys/ZeroTier secrets.
  - Implemented live dedicated server consistent backup (`save-off` → `save-all flush` → staged archive → guaranteed RAII `save-on`), SHA-256 archive integrity verification, disk-space & cancellation checks, startup crash recovery, configurable retention count and total storage caps, unsafe Minecraft world downgrade guards (`level.dat` NBT), non-destructive default restoration, rollback-protected overwrite restoration, and a real **Settings → Backups** management UI.
- **Secure Automatic Launcher Updates (`LauncherUpdateService.h/.cpp`, `src/main.cpp`, `AppState.*`, `SettingsPage.cpp`):**
  - Linked `OpenSSL::Crypto` into `hiko_core` and implemented `EVP_PKEY` Ed25519 manifest & SHA-256 artifact signature verification (production signing key intentionally left unconfigured until official release signing infrastructure exists; isolated ephemeral test keypairs used in automated tests).
  - Enforced HTTPS URLs, version downgrade blocking, OS/architecture matching, pre-update SQLite DB snapshot, atomic dual-binary (`hikoLauncher` + `hikoServerSupervisor`) swap with rollback backup, running-game/server update deferral, package-manager ownership detection (`/usr/bin`, AppImage, Flatpak), pre-GUI apply/re-exec in `src/main.cpp`, post-update health confirmation/rollback on startup, and a real **Settings → Updates** UI.
- **Measured Performance Optimization & Reference-Safe Storage Audit (`MainWindow.*`, `SettingsPage.*`, `StorageAuditService.h/.cpp`):**
  - Implemented lazy construction for secondary tabs (`ContentBrowserPage`, `LocalServersPage`, `SettingsPage`) and all 15 Settings sub-pages, eliminating synchronous startup ZeroTier probes and reducing cold `MainWindow` construction **4.1× (`385 ms → 94 ms`)**, cold `FirstShowTotal` **2.4× (`510 ms → 213 ms`)**, and initial `VmRSS` by **`-21.3%` (`89,628 KB → 70,524 KB`)**.
  - Built widget-free 13-category **`StorageAuditService`** and wired **Settings → Storage** with live breakdown and reference-safe cache/staging/unreferenced-shared-version cleanup respecting running locks.
- **Linux Packaging & Distribution (`packaging/`):**
  - Bumped active application version to **`0.5.0`** across `CMakeLists.txt` and `src/`.
  - Added [`packaging/appimage/build-appimage.sh`](packaging/appimage/build-appimage.sh), [`packaging/arch/PKGBUILD`](packaging/arch/PKGBUILD), [`packaging/linux/org.hikolauncher.hikoLauncher.metainfo.xml`](packaging/linux/org.hikolauncher.hikoLauncher.metainfo.xml), [`packaging/flatpak/org.hikolauncher.hikoLauncher.yml`](packaging/flatpak/org.hikolauncher.hikoLauncher.yml), and [`packaging/flatpak/README.md`](packaging/flatpak/README.md).
- **Automated Tests & Live Verification Harnesses (`tests/test_models.cpp`, `src/VerifyM50A.h/.cpp`):**
  - Expanded automated suite from 150 to **165 suites** (`0` compiler warnings, `0` runtime warnings).
  - Added `--verify-m50a`, `--verify-m50f`, and `--benchmark-startup` runners.

### Fixed
- Fixed 3 literal `&&` strings in non-mnemonic `QLabel` titles (`Backups && Recovery`, `Storage && Cleanup`, `Disk Usage && Cleanup`) in `src/pages/SettingsPage.cpp` caught during Stage 5.0F screenshot inspection.
- Updated `packaging/appimage/build-appimage.sh` to convert the SVG application icon to a `256×256` PNG `.DirIcon` when `rsvg-convert` or `magick` is present.

### Verified Live (Arch Linux / KohikoDE — 7 New Visually Inspected Screenshots)
- **Live Two-Client Mutual Skin Visibility (`--verify-m50a`):** Two independent Minecraft `26.3` Fabric clients (`HikoSkinA` Classic Magenta/Gold, `HikoSkinB` Slim Cyan/Lime) joined a background Fabric `26.3` server in `hikoServerSupervisor` with `ServerSkinSyncService`; captured genuine native F2 screenshots showing mutual Classic & Slim skins (`m50a_01`, `m50a_02`), live SHA-256 skin update to Bright Red/White visible to Player B (`m50a_03`), headless survival across complete GUI #1 termination, and persisted skins surviving full server restart.
- **Live Consistent Server Backup & Restored World (`--verify-m50f`):** Placed `minecraft:diamond_block` in live Vanilla `1.21.4` server, created verified live consistent backup (`consistentLive=1`, `save-off`/`save-all flush`/RAII `save-on`, `22` files), destroyed the original block, restored into a new server, and confirmed `/execute if block 0 101 0 minecraft:diamond_block` passed in-world.
- **Real Linux Packages Built & Live-Executed:** Built and ran **`hikoLauncher-0.5.0-x86_64.AppImage`** (`121 MB`, via `APPIMAGE_EXTRACT_AND_RUN=1`) and **`hikolauncher-0.5.0-1-x86_64.pkg.tar.zst`** (`3.2 MB`, native `makepkg`) passing `--benchmark-startup`, `--verify-tray-notray`, and `--verify-sigchld`.
- Independently extracted `archives/hikoLauncher-milestone5.0-src.tar.gz` into a clean temporary directory and verified full clean CMake/Ninja build (0 warnings, both binaries) and `165/165` passing automated tests.
- Archived all 7 verified `v0.5.0` screenshots in `archives/screenshots-m5.0/` and built Linux packages in `archives/packages-m5.0/`.

## [0.4.2] — 2026-12-07 — Milestone 4.2: ZeroTier Networking, Persistent Background Hosting & Real-Time Resource Monitoring

### Added
- **Real-Time Dedicated Server Resource Monitoring (`ServerMetricsService.h/.cpp`, `ServerResourceGraphWidget.h/.cpp`, `LocalServersPage.h/.cpp`):**
  - Implemented widget-free Linux `/proc` process metrics collection in `hiko_core` tracking PID, PID-reuse-safe `startTimeTicks`, **Process Core CPU %** (`100% = 1 full core`) vs **Host Total CPU %**, **Process RSS** vs configured `-Xms`/`-Xmx` (never falsely presenting RSS or `-Xmx` as live JVM heap consumption), child process aggregation, uptime, thread count, and server filesystem free disk space.
  - Added non-intrusive player tracking via server log parsing + local Minecraft Server List Ping (SLP) status probes (`127.0.0.1`/bound IP) and explicit user-triggered `/tick query` TPS/MSPT sampling (`Sample TPS/MSPT (/tick query)`), displaying honest `Unavailable` whenever TPS/MSPT is unmeasured (zero fabricated metrics, zero console spam).
  - Replaced legacy fake sine-wave graph timer with bounded 1-hour (`3,600`-sample) ring buffers, debounced multi-condition resource warnings (CPU saturation, low available RAM, excessive heap allocation, low TPS / high MSPT, low disk space, simultaneous client+server memory pressure), and 4 native `QPainter` charts (**CPU Usage**, **Process RSS vs `-Xmx`**, **Server TPS**, **Tick Time (MSPT)**) in **Local Servers → Monitoring** with `1m / 5m / 15m / 1h` range selectors and **0 hidden repaints** when the GUI is hidden or minimized.
- **Persistent Background Server Hosting (`src/supervisor/*`, `ServerSupervisorProtocol.h/.cpp`, `ServerSupervisorClient.h/.cpp`, `ServerProcessManager.*`, `MainWindow.*`, `TrayManager.*`, `MinecraftLauncherService.*`):**
  - Built independent headless native C++20 supervisor executable **`hikoServerSupervisor`** reusing `hiko_core` with **zero `Qt6::Widgets`, `Qt6::Gui`, or `X11` dependencies** and early `SIGCHLD` normalization.
  - Secured local IPC with a `0700` runtime directory, `0600` Unix-domain socket, Linux `SO_PEERCRED` same-user UID authentication, single-supervisor lock (`supervisor.lock`), versioned bounded (`≤1 MiB`) JSON framing, and a strict command allowlist (zero root privileges required).
  - Added clear launcher exit choices when dedicated servers are running (**Keep Servers Running & Exit**, **Stop Servers & Exit**, **Cancel**), detached active Minecraft client sessions cleanly on `Keep Servers Running & Exit` (`detachRunningGameForGuiExit()`) so live clients stay connected across GUI exit, and implemented automatic GUI reconnection restoring server PIDs, advancing uptime, live console history, bounded resource graph history, and running-server locks.
  - Added **Persistent Background Hosting** settings and reactive live **Supervisor Status** in **Settings → Local Servers**, plus `[Background]` badges in the system tray menu.
- **Optional ZeroTier Private Virtual Networking & Multiplayer Workflows (`ZeroTierService.h/.cpp`, `ServerNetworkDialogs.h/.cpp`, SQLite Schema v10, `LocalServersPage.*`, `SettingsPage.*`):**
  - Added additive transactional SQLite **schema v9 → v10** migration adding `network_mode`, `zerotier_network_id`, and `zerotier_interface` to `dedicated_servers` while preserving all existing data.
  - Implemented non-destructive Linux ZeroTier discovery respecting Arch Linux's `0600 zerotier-one` `authtoken.secret` protection (never weakening permissions, reading `authtoken.secret`, running `sudo` automatically, or modifying user memberships), reading `0644 identity.public` and live `zt*` & LAN interfaces read-only, with explicit user-confirmed `pkexec` Join/Leave actions in **Settings → Network & ZeroTier**.
  - Added 4-mode server network binding (**Localhost**, **LAN**, **ZeroTier**, **Manual**) with strict pre-launch bind validation (refusing silent `0.0.0.0` fallback if a configured ZeroTier/LAN IP disappears), explicit `online-mode=false` warnings when hosting beyond localhost, secret-free **`ServerInvitationDialog`** (`Share...`), and advisory **`ConnectToServerDialog`** (`Connect`) with Quick Play support (`--quickPlayMultiplayer`).
- **Automated Tests & Live Two-Process Verification Harness (`tests/test_models.cpp`, `src/VerifyM42.h/.cpp`):**
  - Expanded automated suite from 133 to **150 suites** (`0` compiler warnings, `0` runtime warnings).
  - Added `--verify-m42-phase1 <dir>` and `--verify-m42-phase2 <dir>` two-process persistent background hosting, monitoring, ZeroTier discovery, and reconnection verification runners.

### Fixed
- Fixed UI polish & privacy items caught by visual inspection (`SettingsPage` `&&` Work Offline mnemonic escaping, reactive Supervisor Status label, `ztTable` max height keeping ZeroTier buttons visible, compact `LocalServersPage` header buttons & `ServerResourceGraphWidget` minimum hints, minimized-window UI suspension, and clean screenshot redaction of local Node ID / `zt*` & LAN IPs).

### Verified Live (Arch Linux / KohikoDE — 9 Visually Inspected Screenshots)
- Verified separate idle & active performance: `hikoLauncher` Visible Idle **`0.00%` host CPU** (`94.8 MB` RSS), Hidden Idle **`0.00%` host CPU** (`94.8 MB` RSS), `hikoServerSupervisor` Idle **`0.00%` host CPU** (`25.8 MB` RSS), Active supervising 2 live Minecraft servers **`0.00%`–`0.11%` host CPU** (`26.7 MB` RSS), and **`0` hidden graph repaints** over `2.5 s`.
- Verified real simultaneous **Vanilla `1.21.4`** (`743.8 MiB` RSS vs independent `ps` `743.9 MiB` = `0.0%` diff, `41/41` threads, `20.0 TPS` / `10.8 ms/tick`) and **Fabric `26.3`** (`796.5 MiB` RSS, `41` threads, `20.0 TPS` / `3.6 ms/tick`) background servers + live connected **Vanilla `1.21.4` client** surviving complete GUI #1 termination and reconnecting seamlessly in fresh GUI #2 with preserved PIDs, advancing uptime, restored graph & console history, live command delivery, and graceful shutdown.
- Verified non-destructive Arch Linux ZeroTier discovery (`zerotier-one` active, `0600 authtoken.secret` respected, `2` live `zt*` interfaces + `1` LAN interface discovered read-only). *Honest limitation:* remote second-peer WAN ZeroTier multiplayer was not live-tested due to absence of an authorized test ZeroTier network + remote second host.
- Independently extracted `archives/hikoLauncher-milestone4.2-src.tar.gz` into a clean directory and verified full clean CMake/Ninja build (0 warnings, both binaries) and `150/150` passing automated tests.
- Archived all 9 verified screenshots in `archives/screenshots-m4.2/`.

## [0.4.1] — 2026-12-06 — Milestone 4.1: Automatic Server Mod Classification, Dependency Resolution & Compatibility Validation

### Added
- **Evidence-Based Server Mod Classification Engine (`ServerModClassifier.h/.cpp`, `ContentMetadataParser.cpp`, `ModrinthProvider.h/.cpp`):**
  - Replaced legacy hardcoded client-only mod ID list (`kKnownClientOnlyModIds`) with a strictly evidence-based, zero-hardcoded-list classifier supporting all **8 outcomes** (`ConfirmedClientOnly`, `ConfirmedServerOnly`, `ClientAndServerCompatible`, `ServerCompatibleClientOptional`, `EmbeddedDependency`, `UnknownEnvironment`, `Incompatible`, `Conflicting`), **3 confidence levels** (`High`, `Medium`, `Low`), structured `ClassificationEvidence` audit trails, and explicit contradictory-evidence exposure with conservative defaults.
  - Upgraded static JAR metadata inspection (`parserVersion = 3`) for **Fabric** (`fabric.mod.json` `environment`, `entrypoints`, bounded mixin JSON config `mixins`/`client`/`server` inspection, `depends`/`recommends`/`suggests`/`breaks`/`conflicts`, `provides`, nested `jars`) and **Forge/NeoForge** (`mods.toml`/`neoforge.mods.toml` `clientSideOnly`, advisory `displayTest`, dependency `side`/`type`, `jarjar`, Maven ranges) without ever executing mod code.
  - Added batched, SQLite `ProviderCache`-backed Modrinth lookups (`POST /v2/version_files` + `GET /v2/projects?ids=[...]`, chunked ≤100 per request, verified by exact SHA-512 hash, offline-capable with `0` network requests on cache hit).
- **Environment-Aware Server Dependency Planning, Transactional Execution, Server Audit & Startup Diagnostics (`ServerCompatibilityService.h/.cpp`, `AppState.h/.cpp`):**
  - Re-evaluates dependencies strictly against the **planned server mod set**, ignoring client-only dependency edges and built-in loader components, honoring embedded JARs & Fabric `provides`, auto-resolving transitive server-only dependencies (e.g., `Balm` + `Shogi` for `Waystones` on Fabric `26.3`), blocking unresolved mandatory conflicts, and recommending only safe mod-linked server/common config files.
  - Implemented `QSaveFile`-journaled server install & repair transactions (`executeServerInstallPlanSync`, `executeServerRepairPlanSync`) with SHA-512/SHA-1 & ZIP/JAR checks, backup-before-replace rollback, and startup crash recovery (`recoverInterruptedServerTransactions`).
  - Implemented existing server compatibility audit (`analyzeExistingServer`) with confirmed repair plans (blocked on running servers), advisory client-to-server connection comparison (`analyzeClientServerCompatibility`), and 9-category server startup failure diagnostics (`analyzeStartupFailure`).
- **Upgraded Server Creation Wizard & Compatibility UI (`CreateServerWizard.*`, `ServerCompatibilityDialog.*`, `LocalServersPage.*`):**
  - Upgraded **Create from Existing Client Profile** with a live 7-column automatic analysis table, 7 filters, quick actions (`Select Recommended`, `Exclude Client-Only`, `Review Unknown`, `Resolve Missing Deps`, `Re-Analyze`), manual override warnings, safe config recommendations, and complete **Step 3 Installation Plan Confirmation** (copied mods, provider downloads, excluded client-only mods, configs, conflicts, estimated download & storage usage).
  - Added **`Analyze Compatibility`** (`ServerCompatibilityDialog`), **`Client Compatibility...`** (`ClientServerCompatDialog`), and the actionable **`ServerStartupDiagnostic`** banner in **Local Servers** without changing the approved 4-tab layout.
- **Automated Tests, Benchmarks & Verification Harness (`tests/test_models.cpp`, `src/VerifyM41.h/.cpp`):**
  - Expanded automated suite from 121 to **133 suites** (`0` compiler warnings, `0` runtime warnings), including large-profile benchmarks (**50 / 100 / 250 / 500 mods** — `30 ms` cold / `12 ms` warm at 500 mods) and Milestone 4.0 verification gap closures (Suite 133).
  - Added `--verify-m41` and `--verify-m41-gui` verification runners.

### Fixed
- Fixed UI polish items caught by visual inspection across Dark, Light, and `1024×640` layouts (`Confirm && Create Server` mnemonic escaping in `CreateServerWizard`, non-clipping two-row Mods toolbar in `LocalServersPage`, and hidden row-number gutters on analysis/audit/comparison tables).

### Verified Live (Arch Linux / KohikoDE — 7 Visually Inspected Screenshots)
- Verified actual visible vs hidden-to-tray launcher CPU (`0.00%` / `0.00%`, RSS `~96.5 MB`) and confirmed dedicated servers keep operating and answering console commands while hidden.
- Verified real-mod classification (zero hardcoded lists), automatic transitive dependency resolution, strict SHA-1 client profile isolation, server boot, and real Minecraft client multiplayer connections across **Fabric `26.3`** (10-mod mixed profile including `Distant Horizons` classified Server Client-Optional + `Waystones` auto-downloading `Balm` & `Shogi` + 4 client-only mods excluded + 1 unknown local mod flagged), **Fabric `1.21.1`**, **Forge `1.20.1`** (Managed Java 17), and **NeoForge `1.21.1`** (where real `Iris 1.8.14-beta.1+1.21.1-neoforge`'s own `[1.21,1.21.1)` `neoforge.mods.toml` typo was accurately caught as `Incompatible (High)`).
- Independently extracted `archives/hikoLauncher-milestone4.1-src.tar.gz` into a clean directory and verified full clean CMake/Ninja build (0 warnings) and `133/133` passing automated tests.
- Archived all 7 verified screenshots in `archives/screenshots-m4.1/`.

## [0.4.0] — 2026-12-06 — Milestone 4.0: Local Dedicated Server Management & Native System Tray Integration

### Added
- **Native Linux System Tray Integration & Automatic Gameplay Hiding (`TrayVisibilityPolicy.h`, `TrayManager.h/.cpp`, `MainWindow.h/.cpp`, `SettingsPage.cpp`):**
  - Native Qt 6 `QSystemTrayIcon` using the hikoLauncher logo (live-verified in Arch Linux / KohikoDE top bar under X11 and inherited `SIGCHLD=SIG_IGN`).
  - Automatic launcher hiding strictly after Minecraft's `QProcess::started` fires (never during downloads, mod installs, Java setup, or confirmation dialogs), keeping process supervision, downloads, and logging active while suspending idle UI refreshes (`AppState::setUiSuspendedForTray()`).
  - Automatic restoration on normal game exit (tracking multiple running games), launch failure, or crash; respects manual restore/hide actions; preserves window geometry/maximized state; avoids duplicate main windows; falls back safely to window minimization when no desktop tray exists; and prompts for confirmation before quitting while any game, dedicated server, or active transaction is running (never silently killing a dedicated server).
  - Native context menu (`Show/Hide hikoLauncher`, `Running Games`, `Local Servers`, `Running Servers`, `Downloads`, `Quit hikoLauncher`) and live tooltip.
  - 5 persistent tray settings in **Settings → General** (`Enable system tray integration` [ON], `Hide launcher to tray when Minecraft starts` [ON], `Restore launcher when Minecraft exits` [ON], `Minimize to tray` [OFF], `Close window to tray` [OFF]) with live tray availability diagnostics.
- **Widget-Free Dedicated Server Core Architecture (`ServerModels.h`, `ServerRepository.*`, `ServerConfigService.*`, `ServerInstallerService.*`, `ServerProcessManager.*`, SQLite Schema v9):**
  - Additive transactional SQLite **schema v8 → v9** migration adding `dedicated_servers` (preserving all existing accounts, skins, profiles, presets, and pins; never persisting stale `Running` state; recovering interrupted `Installing` journals on startup).
  - Strict client/server isolation under `<dataRoot>/servers/<server-uuid>/server/` with independently editable display names.
  - Official dedicated server installation for **Vanilla** (SHA-1 verified Mojang `server.jar`), **Fabric** (Mojang `server.jar` + official `fabric-server-launch.jar` + `fabric-server-launcher.properties`), **Forge** (`--installServer` processors + `unix_args.txt`), and **NeoForge** (`--installServer` processors + `unix_args.txt`).
  - Explicit Minecraft EULA enforcement (`https://aka.ms/MinecraftEULA`; never silently writes `eula=true`).
  - Safe defaults (`127.0.0.1` loopback binding, `online-mode=true`), `QTcpServer` pre-launch port conflict checks, round-trip `server.properties` preserving comments and unknown keys, Java selection + RAM headroom warnings, direct structured launch (`@unix_args.txt nogui` without shell wrapper scripts), `Done (...)! For help` readiness detection, interactive stdin console with bounded `1,500`-line ring buffer + persistent full disk logs, graceful `stop` shutdown, and explicit single-PID `Force Stop`.
  - World NBT inspection, unsafe-downgrade detection, isolated world copy import, multi-dimension `.zip` export, conservative profile-to-server mod/config copy analysis (flagging client-only mods unchecked by default), and independent server mod management (`+ Add Local JAR`, Modrinth search blocking `server_side=unsupported`, enable/disable, remove, and `Install Missing Dependencies`).
- **Local Servers Master-Detail GUI & 3-Mode Creation Wizard (`LocalServersPage.*`, `CreateServerWizard.*`):**
  - Replaced prototype server page with a real master-detail workspace featuring 6 management tabs (**Console**, **Configuration**, **Java & Memory**, **Worlds**, **Mods**, **Logs**).
  - Implemented 3-step `CreateServerWizard` supporting **From Scratch**, **From Existing Client Profile**, and **From Existing World** (profile world, folder, or `.zip`).
- **Client Quick Play Support & Verification Harnesses (`MinecraftLaunchBuilder.*`, `MinecraftLauncherService.*`, `VerifyM40A.*`, `VerifyM40D.*`):**
  - Added optional `--quickPlayMultiplayer` support for Minecraft 1.20+ client launches.
  - Expanded automated test suite from 107 to **121 suites** (`0` compiler warnings, `0` runtime warnings).
  - Added `--verify-tray`, `--verify-tray-notray`, and `--verify-m40d` verification harnesses.

### Fixed
- Dispatched `ServerInstallerService::startInstall()` asynchronously via `QTimer::singleShot(0, ...)` so warm-cached installs never emit `installFinished` re-entrantly before `startInstall()` returns.
- Fixed UI polish issues caught via visual inspection across Dark, Light, and `1024×640` layouts (`Java && Memory` tab escaping, high-contrast EULA hyperlink, two-row Mods toolbar, compact header/list layout).

### Verified Live (Arch Linux / KohikoDE — 18 Visually Inspected Screenshots)
- Verified real KohikoDE system tray icon, context menu, gameplay auto-hide/auto-restore, manual restore, failure visibility, disabled settings, and headless `Xvfb` no-tray fallback (`tray_01..05.png`).
- Verified 6 real dedicated servers and 5 real Minecraft client multiplayer connections end-to-end under inherited `SIGCHLD=SIG_IGN`: **Vanilla `1.21.4`** (with console mutations, restart persistence & F2 in-game screenshot), **Imported World (`1.21.4`)** (with unsafe downgrade guard, ZIP export & 22-file SHA-1 client isolation), **Fabric `26.3`** (`ferritecore`), **Fabric `1.21.1` from client profile** (`Sodium` excluded, `Waystones`+`Balm`+`Fabric API`, strict SHA-1 isolation & F2 in-game screenshot), **Forge `1.20.1`** (Managed Java 17 + `--installServer` + `@unix_args.txt` + `Waystones`+`Balm`), and **NeoForge `1.21.1`** (Java 21 + `--installServer` + `@unix_args.txt` + `Waystones`+`Balm`), with `0 bytes` leftover staging (`m40_01..13.png`).
- Archived all 18 verified screenshots in `archives/screenshots-m4.0/`.

## [0.3.4] — 2026-12-06 — Milestone 3.4: Accurate Minecraft Skin Rendering and Missing Dependency Installation

### Fixed
- **Replaced Inaccurate Skin Preview & Synthetic Fallback Steve (`SkinModelGeometry.h`, `SkinPreviewWidget.h/.cpp`, `LocalSkinService.h/.cpp`):**
  - Removed the synthetic generated Steve fallback texture entirely; default skins are now genuine official Minecraft textures extracted from locally installed or officially downloaded Minecraft client JARs (never redistributed in the GPL repository or source archives).
  - Replaced approximate `QPainter` projective quad drawing with a pure-C++20 **perspective-correct software Z-buffered 3D triangle rasterizer** (zero Qt WebEngine / OpenGL driver fragility).
  - Implemented exact Minecraft Java Edition `PlayerModel` geometry verified against official client bytecode: `Head 8×8×8`, `Torso 8×12×4`, `Classic arms 4×12×4` (`x = ±6`), `Slim arms 3×12×4` (`x = ±5.5`), `Legs 4×12×4` (`x = ±2`), base height = exact `32` units, `Hat +0.5/side`, `Jacket/Sleeves/Pants +0.25/side`, exact `ModelPart$Cube` 6-face UVs (including flipped Bottom V), 1:1 non-stretching perspective, nearest-neighbor sampling, and double-sided hollow outer layers.
- **Real Modrinth Version Constraint Matching (`DependencyResolver.cpp`):**
  - Normalized MC-prefixed and loader-suffixed Modrinth/CurseForge version strings (e.g., `mc26.3-0.9.3-fabric` → `0.9.3`, `mc1.21.1-0.8.13-fabric` → `0.8.13`) so real mods like Iris (`>=0.9.3-`) and Reese's Sodium Options (`=0.8.13+mc1.21.1`) match official Sodium releases accurately.
- **`AccountSkinDialog` Layout Polish:**
  - Widened dialog to `820×560`, tightened skin action button labels (`Import PNG...`, `Import URL...`, `Reset Default`), and simplified preview caption to prevent button clipping across narrow and HiDPI layouts.

### Added
- **Authentic 9-Character Official Default Minecraft Skins & Selection (`LocalSkinService`, `AccountSkinDialog`, SQLite Schema v8):**
  - Additive transactional SQLite **schema v7 → v8** migration adding `accounts.skin_source` (`auto_default` | `standard_default` | `custom`) and `accounts.default_skin_id`, migrating existing custom skins cleanly to `custom`.
  - Supports all 9 modern Minecraft default characters (`Steve`, `Alex`, `Ari`, `Efe`, `Kai`, `Makena`, `Noor`, `Sunny`, `Zuri`) in both `wide` (Classic 4px) and `slim` (Slim 3px) variants (18 total), extracted locally from official Minecraft client JARs into `<dataRoot>/skins/defaults/` (with on-demand acquisition via official Mojang manifest + `DownloadManager` when no local JAR is present).
  - Implemented Mojang's exact `DefaultPlayerSkin` UUID hash algorithm (`Math.floorMod(UUID.hashCode(), 18)` for `1.19.3+`/`26.x`, `hashCode & 1` for `<=1.19.2`).
  - Upgraded `AccountSkinDialog` with compact Skin Source selector (`Automatic Default (UUID)`, `Standard Minecraft Character`, `Custom PNG Skin`), 9-character selector, Classic/Slim Arm Model selector, `Fetch Official Minecraft Default Skins`, and `Front` / `3/4` / `Back` + `Show Outer Layers` controls.
  - Extended `CustomSkinLoader` offline `LocalSkin` sync to render explicitly chosen standard default characters as well as imported custom skins in supported modded profiles.
- **Browse `Install Missing Dependencies` (`MissingDependencyService.h/.cpp`, `MissingDependenciesDialog.h/.cpp`, `ContentBrowserPage.h/.cpp`):**
  - Reuses the existing `DependencyResolver`, `DependencyResolutionCoordinator`, `ContentMetadataParser`, and `ContentTransactionService` (no competing resolver).
  - Added profile-wide **`Install Missing Dependencies (N)`** button targeting the selected **Browse** profile, Bulk menu integration, per-mod context menu **`Install Missing Dependencies...`**, and rich multi-line dependency tooltips on `Missing Dep` / `Disabled Dep` items.
  - Skips built-in components (`minecraft`, `java`, `fabricloader`, `forge`, `neoforge`, `mixinextras`, `fmlcore`, `javafmllanguage`, `lowcodelanguage`, `mclanguage`), embedded JARs, Fabric `provides`, already-satisfied deps, and optional deps (unless explicitly selected).
  - Offers to re-enable compatible disabled installed dependencies (`EnableDisabledDependency`) without re-downloading, proposes compatible updates for outdated installed dependencies while respecting version pins (including path-based pins on manually imported mods), resolves identities authoritatively (never guessing by display name), reports unresolved items honestly, and executes atomically with rollback safety.
- **Verification Harness & Test Coverage:**
  - Expanded automated test suite from 98 to **107 suites** (`0` compiler warnings, `0` runtime warnings).
  - Added `--verify-m34 <dir>` (`src/VerifyM34.h/.cpp`) live verification runner.

### Verified Live (Arch Linux — 5 Real Minecraft Launches, Visually Inspected 10 Screenshots)
- Extracted all `18/18` authentic official Minecraft default skins into isolated managed storage and visually verified authentic Steve, Alex, Ari, Kai, Noor, Zuri + asymmetric Classic & Slim 4-view sheets (`skin_01..05`).
- Verified pixel-for-pixel agreement between `hikoLauncher`'s 3D `SkinPreviewWidget` and real Minecraft `1.21.1` in-game third-person F5/F2 screenshots for both Asymmetric Classic (`4px` arms) and Asymmetric Slim (`3px` arms) skins (`in_game_01..02`).
- Verified Browse **`Install Missing Dependencies`** end-to-end across **Fabric `26.3`** (Iris → Sodium, `browse_01..03`, real launch), **Fabric `1.21.1`** (shared Iris + Reese's → single Sodium + conflict protection preserving existing mods & configs + real launch), **Forge `1.20.1`** (Waystones → Balm + real launch), and **NeoForge `1.21.1`** (Waystones → Balm + real launch).
- Archived all 10 verified screenshots in `archives/screenshots-m3.4/`.

## [0.3.3] — 2026-12-06 — Milestone 3.3: Client Stabilization, Bug Fixes and Custom Local Account Skins

### Fixed
- **Permanent Linux `SIGCHLD` Handling (`src/core/ProcessSignalGuard.h/.cpp`, `src/main.cpp`):**
  - Normalized inherited `SIGCHLD` disposition (`SIG_IGN`, `SA_NOCLDWAIT`, custom handlers) and signal mask (blocked `SIGCHLD`) to `SIG_DFL` (unblocked) via POSIX `sigaction` / `sigprocmask` before `QApplication` or worker threads initialize, without altering unrelated signals or installing a competing child-reaping handler.
  - Eliminated false `"Java exited with code 0"` validation failures and empty-stderr `"Failed to inspect Java archive contents:"` failures when launched from desktop environments (such as KohikoDE) that inherit `SIGCHLD=SIG_IGN`.
- **Hardened `QProcess` Diagnostics & Managed Java Installer (`JavaRuntimeService`, `JavaInstallerService`, `ArchiveExtractor`, `ForgeInstallerProcessor`, `DirectoryOpener`, `MinecraftLauncherService`):**
  - Added clear failure classification (`FailedToStart`, timeout + process termination, `CrashExit`, non-zero exit code, stderr reporting), `QStorageInfo` pre-download disk space check, expected download byte-size check, RFC 1952 gzip header validation, and accurate intentional-stop tracking (`m_stopRequested`) so clicking Stop is never misreported as a game crash.
  - Confirmed stale cached invalid-runtime records recover cleanly upon revalidation.
- **False-Positive `Missing Dep` Dependency Warnings (`ContentArchiveReader`, `ContentMetadataParser`, `InstalledContentService`, `DependencyResolver`):**
  - Added bounded in-memory nested ZIP inspection (`readZipEntriesFromMemory` via `minizip` `unzOpen2_64`, zero temp files) parsing Fabric `"jars"` (`META-INF/jars/*.jar`) and Forge/NeoForge `META-INF/jarjar/metadata.json`.
  - Added Fabric `"provides"` alias support, built-in loader components (`mixinextras` on Fabric `>= 0.15` & NeoForge; `fmlcore`, `javafmllanguage`, `lowcodelanguage`, `mclanguage` on Forge/NeoForge), lenient JSON control-character sanitization (fixing `bclib`), trailing `-` pre-release constraint bounds (`~26.3-`), modern Minecraft `26.x` constraint matching, detailed per-dependency diagnostics, and `parserVersion = 2` automatic cache invalidation.
  - Verified read-only against 61 real Minecraft `26.3` Fabric mods (including Sodium `0.9.3+mc26.3` and Lithium `0.26.4+mc26.3`): `61/61 Compatible`, `0` false warnings.
- **Modpack Staging Cleanup (`ModpackService`, `ModpackInstallDialog`, `SettingsPage`):**
  - Automatically removes temporary downloaded archives in `cache/modpack_staging` after successful, failed, or cancelled installs while protecting active transactions and pending recovery journals (`purgeAbandonedStaging()`).
  - Exposed live `Modpack Staging` disk usage and a **`Clean Temporary Staging`** action in **Settings → Storage**.
- **Browse Preset Selector Clipping (`ContentBrowserPage`):**
  - Replaced raw `QComboBox` with `ElidingComboBox` (`Qt::ElideRight`, compact `sizeHint`/`minimumSizeHint`, right-arrow-safe painting, full-name tooltips, wide popup list) and updated stale button tooltips so long preset names remain legible in both Dark and Light themes even at narrow tiled widths.
- **Portable Test Fixture & License Completeness:**
  - Replaced hardcoded local source path in test Suite 89 with CMake `HIKO_SOURCE_DIR` compile definition.
  - Replaced short license notice in `LICENSE` with the full official GNU General Public License Version 3 (`GPL-3.0-only`) text.

### Added
- **Native Freedesktop Linux Desktop Integration (`packaging/linux/org.hikolauncher.hikoLauncher.desktop.in`, `CMakeLists.txt`, `scripts/install-desktop-entry.sh`):**
  - Portable `.desktop` template aligned with Qt's application ID (`org.hikolauncher.hikoLauncher`) to eliminate `xdg-desktop-portal` app-ID mismatch warnings, CMake `GNUInstallDirs` install targets, and a no-sudo user-local installer script (`--replace-legacy` migration support).
- **Custom Local Account Skins (`LocalSkinService`, `SkinPreviewWidget`, `AccountSkinDialog`, SQLite Schema v7):**
  - Additive transactional SQLite **schema v6 → v7** migration adding `skin_path`, `skin_model`, `skin_sha256`, `skin_updated_at` to `accounts` and `custom_skin_mode` to `profiles`.
  - Pure-zlib bounded PNG validator supporting modern `64×64` and legacy `64×32` skins (with exact Mojang UV conversion to `64×64`), atomic launcher-managed storage under `<dataRoot>/skins/<accountId>.png` with rollback on DB failure, safe HTTPS URL import, and crisp head avatars in Settings → Accounts and the persistent Bottom Launch Panel.
  - Lightweight pure-`QPainter` interactive rotatable 3D `SkinPreviewWidget` (Classic 4px / Slim 3px arms, outer overlay layers, Front/Back/Reset View) inside `AccountSkinDialog` (zero WebEngine/OpenGL bloat).
  - Real offline-capable in-game rendering on Fabric, Forge, and NeoForge via explicitly user-confirmed optional **CustomSkinLoader** (Modrinth `idMHQ4n2`, GPL-3.0-only) using `LocalSkin` (`LocalSkin/skins/classic/{USERNAME}.png` & `slim/{USERNAME}.png`) with loader-verified version selection (`15.1-Universal` on Fabric `1.21.1`/`26.3`, `14.28-ForgeV2` on Forge `1.20.1`, `14.27-ForgeV3` on NeoForge `1.21.1`), per-profile override in Profile Editor, and honest Vanilla/multiplayer visibility notices.
- **Verification Harness & Test Coverage:**
  - Expanded automated test suite from 84 to **98 suites** (`0` compiler warnings, `0` runtime warnings).
  - Added `--verify-sigchld [--test-managed-java25]` and `--verify-m33 <dir>` live verification runners.

### Verified Live (Arch Linux / KohikoDE — 8 Real Minecraft Launches, Under Inherited `SIGCHLD=SIG_IGN`)
- Direct executable launch with inherited `SIGCHLD=SIG_IGN` + blocked `SIGCHLD`: normalized cleanly, detected System Java 21 (`21.0.13.1`), 25 (`25.0.5.1`), 27 (`27.0.1.1`) in `104 ms`, and downloaded + SHA-256 verified + inspected + extracted + validated Eclipse Temurin Java 25 (`61.75 MB`) in `7.53 s`.
- Closed all historical verification gaps in one continuous live run (`--verify-m33`, 260.8 s, exit code 0):
  1. **Fabric `1.21.1` + Classic Custom Skin (`HikoClassic`) + Real World Creation (`New World`, 6.0 MB, real `level.dat`) + Third-Person F5 Screenshot**: verified in-game Classic skin & `CustomSkinLoader.log`.
  2. **Fabric `1.21.1` OFFLINE + Slim Custom Skin (`HikoSlim`) + Active Resource Pack (`Low Fire.zip`) + Active Lightweight Iris Shader (`miniature-shader-2.19.zip`) + Active Datapack (`HIKO_DATAPACK_ACTIVE_OK`) + Live Running-Profile Lock**: verified all active in-game and confirmed both `ContentTransactionService` and `Preset` applications blocked while Minecraft was running.
  3. **Real World Duplication / Export / Import / Re-Open** in an isolated second profile (`HIKO_DATAPACK_ACTIVE_OK` confirmed).
  4. **`.mrpack` Export → Re-Import into Brand-New Profile (`6 files`, `staging = 0 B`) → Real Launch**.
  5. **Minecraft `26.3` Fabric** (System Java 25 + Sodium `0.9.3+mc26.3` + Lithium `0.26.4+mc26.3` + CustomSkinLoader `15.1` — `3/3 Compatible`, `0` false warnings).
  6. **Forge `1.20.1`** (Managed Java 17 + Processors + CustomSkinLoader `14.28-ForgeV2`).
  7. **NeoForge `1.21.1`** (System Java 21 + Processors + CustomSkinLoader `14.27-ForgeV3`).
  8. **Vanilla `1.21.4` Regression + KohikoDE `DirectoryOpener` (`pcmanfm via pcmanfm.desktop`)**.
- Visually inspected 7 screenshots (5 GUI Dark/Light + 2 real in-game third-person custom skin screenshots) archived in `archives/screenshots-m3.3/`.

## [0.3.2] — 2026-12-02 — Milestone 3.2: Modpack Installation and Reusable Content Presets

### Added
- **Modpack formats (`ModpackModels.h`, `ModpackManifestParser`):** Modrinth `.mrpack`, CurseForge manifest `.zip` (needs user's own CurseForge API key), native `.hikoprofile.zip`; Prism/MultiMC, packwiz, Technic, ATLauncher, FTB and arbitrary ZIPs are identified and honestly rejected. Bounded, untrusted-archive-safe inspection.
- **`ModpackService`:** staged independent-profile creation, journaled rollback and startup crash recovery, provenance (`modpack_provenance`), `.hikoprofile.zip` and `.mrpack` export (worlds optional/off by default; no credentials or absolute paths).
- **Presets (`PresetService`, `PresetModels.h`):** persistent `presets`/`preset_entries` (SQLite **schema v6**), creation from profile or selection, edit/rename/duplicate/delete, `.hikopreset.zip` import/export, per-profile cross-version/cross-loader resolution via `DependencyResolver`, transactional application through `ContentTransactionService`, existing configs preserved unless overwrite is enabled. Presets never appear in the Home library.
- **UI (no new tabs):** `ModpackInstallDialog`, `ProfileExportDialog`, `TemplateEditorDialog` (preset editor), `ApplyTemplatePreviewDialog` (multi-profile), Browse Modpacks tab + preset bar, Home Import / Export Profile.
- Automated suites: 69 -> **84** (0 warnings).
- Live verification harness `--verify-m32 <dir>` (`src/VerifyM32.cpp`).

### Verified live (Arch Linux / KohikoDE)
Real Modrinth modpack "Simply Optimized & Up to Date" 1.21.1 (Fabric 0.18.4): 15 files + 22 overrides, 15.3 MB, launched (15/15 mod IDs in game log); local `.mrpack` import into isolated 2nd profile; native export (no worlds/credentials) -> re-import -> launch; `.mrpack` export re-parsed; preset applied to Forge 1.20.1 (FerriteCore; Lithium/Iris reported Unavailable) and Fabric 1.21.1 (Lithium + Iris + auto Sodium; pinned FerriteCore, existing config and world untouched) with real launches of both; invalid archive, 400/missing file and injected `Publishing` failure rolled back; Vanilla 1.21.4 regression; `DirectoryOpener`. 6 screenshots in `archives/screenshots-m3.2/`.

### Reference
Prism Launcher studied at `da6a4bb22b831e35ef7290f608e6a38c40039c4c` (`ModrinthInstanceCreationTask`, `ModrinthPackExportTask`, `Flame/PackManifest`); no upstream code or credentials copied.

## [0.3.1] — 2026-12-02 — Milestone 3.1: Automatic Dependency Resolution and Safe Content Updates

### Added
- **Deterministic Dependency Resolver (`src/core/DependencyModels.h`, `DependencyResolver.h/.cpp`):**
  - Unified normalized dependency model (`Required`, `Optional`, `Incompatible`, `Embedded`, `Unknown`), SemVer/Fabric and Maven version constraint matching, strict profile MC-version / loader / release-channel enforcement, and conservative provider-keyed matching (never matching solely by display name).
  - Bounded deterministic backtracking solver (`DependencyResolver::solve`) handling transitive chains, deduplicated diamonds, consistent cycles, already-installed compatible dependency reuse, explicit confirmation for disabled dependencies, version-pin conflict protection, explicit incompatibilities, duplicate `modId` detection, topological install ordering, and `findDependentInstalledMods()` removal/disable warnings.
  - Async BFS `DependencyResolutionCoordinator` wired to `ContentBrowserManager`.
- **Journaled Transactional Multi-File Content Engine (`src/core/ContentTransactionService.h/.cpp`):**
  - Reusable staged install/update transaction engine with per-profile lock, running-profile refusal, SHA-512/SHA-1 & ZIP/JAR archive validation, `QSaveFile` persistent journals (`cache/journals/txn-*.json`), backup-before-replace preserving `.jar.disabled` state, full automatic rollback on mid-commit failure, startup crash recovery (`recoverInterruptedTransactions()`), and post-commit verified SQLite attribution + `content_pins` path migration.
- **Safe Compatible Content Updates, Pinning & SQLite Schema v5 (`src/core/ContentUpdateService.h/.cpp`, `Database.h/.cpp`):**
  - Additive transactional SQLite **schema v4 → v5** migration adding `content_pins` and `content_update_cache`.
  - Pure deterministic `ContentUpdateService::evaluateItemUpdate` respecting profile MC version, loader, and global/per-item Release/Beta/Alpha channel preferences, ordering releases by authoritative ISO-8601 `publishedAt` (immune to lexicographic filename traps), preserving pins (`Pinned` status excludes item from bulk while surfacing newer releases), never silently switching providers, and honestly classifying `UnknownSource`, `ManualOnly`, `DistributionRestricted`, and `UnavailableOffline` (never claiming "Up to date" offline).
  - Unified `buildUpdateResolutionRequest()` resolving individual and bulk `Update All` changes together through `DependencyResolutionCoordinator` and `ContentTransactionService`.
- **Upgraded Native Qt Widgets UI (Zero Web Views):**
  - Upgraded `DependencyDialog`, added `ContentUpdateDialog`, wired `Check Updates` / `Update All (N)` / `[Pinned]` / release channels into Browse and Profile Editor, and added Default Update Release Channels in Settings → Content Sources.
- **Verification & M3.0 Gap Closures:**
  - Expanded automated test suite from 53 to **69 suites** (`0` compiler warnings, `0` runtime warnings); 5 real Minecraft launches live-verified.

## [0.3.0] — 2026-12-02 — Milestone 3.0: Real Unified Content Browser

### Added
- Unified `hiko_core` provider infrastructure, SQLite schema v4, Modrinth API v2, CurseForge Core API v1 adapter, GitHub/GitLab/Direct HTTPS sources, `RemoteMediaCache`, `ContentInstallService`, real Browse UI & Settings → Content Sources, 53 automated suites, and 8 live Minecraft launches.

## [0.2.4] — 2026-12-02 — Milestone 2.4: Real Installed Content Management

### Added
- Unified widget-free `InstalledContentService`, `ContentArchiveReader` (`zlib` + `minizip`), `ContentMetadataParser`, SQLite schema v3 `content_metadata_cache`, conservative local compatibility analyzer, real Mods/Resource Packs/Shader Packs/Texture Packs/NBT Worlds/World-Specific Data Packs management, `CopyContentDialog`, 44 automated test suites, and live Fabric enable/disable verification.

## [0.2.3] — 2026-12-01 — Milestone 2.3: Fabric, Forge & NeoForge Support

### Added
- Unified Fabric, Forge (`spec >= 1`), and NeoForge (`spec >= 1`) metadata, shared modern client installer processor engine (`ForgeInstallerProcessor`), Prism-informed component overlay merging, loader-aware Java constraints, manual mod JAR support, 32 automated test suites, and live end-to-end verification across all 4 targets.

## [0.2.2] — 2026-12-01 — Milestone 2.2: Real Vanilla Minecraft Installation & Launching

### Added
- Complete Mojang per-version metadata parser, bounded-concurrency `DownloadManager`, `ArchiveExtractor`, `MinecraftLaunchBuilder`, `MinecraftLauncherService`, offline relaunch, targeted repair, and 23 automated test suites.

## [0.2.1] — 2026-12-01 — Milestone 2.1: Real Account & Java Management + KohikoDE Directory Fix

### Added
- SQLite schema migration v1 → v2, real local accounts, non-blocking Linux Java discovery, verified Eclipse Adoptium Temurin installer, persistent launch config, centralized KohikoDE-safe `DirectoryOpener`, and 17 automated test suites.

## [0.2.0] — 2026-12-01 — Milestone 2.0: Real Profile Management & Minecraft Version Metadata

### Added
- Versioned SQLite persistence (`v1`), isolated XDG layout, real async Mojang `version_manifest_v2.json` caching, persistent unified `ProfileRepository`, validated custom icons/covers, independent Home vs Browse selection, and 10 automated test suites.

## [0.1.1-gui] — 2026-12-01 — Milestone 1.1: Complete GUI & UX Redesign

### Changed
- Consolidated GUI into 4 permanent tabs (**Home / Play**, **Browse**, **Local Servers**, **Settings**) plus persistent Bottom Launch Panel.

## [0.1.0-gui] — 2026-11-28 — Milestone 1: Complete GUI Foundation

### Added
- Initial C++20 / Qt 6 Widgets desktop application foundation, `hiko_core` boundary, themes, dialogs, and mock models.
