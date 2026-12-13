# hikoLauncher `v0.6.0` — Targeted Security & Regression Audit Report

**Date:** 2026-12-13  
**Scope:** Milestone 6.0 additions (`SecretStore`, `MicrosoftAuthService`, `MicrosoftAuthDialog`, official launch integration, `ServerSkinSyncService` TLS + UUID cosmetic endpoints, `CosmeticSyncBridge`, `hiko-cosmetic-agent.jar`, DEB/RPM/AppImage/Flatpak packaging scripts & permissions) plus preservation of all 18 `v0.5.1` remediations and `v0.5.4` `VanillaSkinSessionService` hardening.

---

## 1. Audited Components & Verified Security Invariants

| Component | Threat Model / Requirement | Verified Implementation & Controls |
|---|---|---|
| **OAuth 2.0 + PKCE (`MicrosoftAuthService`)** | CSRF, code interception, fake login phishing, embedded secrets | RFC 7636 PKCE (`S256`, 48-byte `RAND_bytes` verifier), RFC 8252 ephemeral `127.0.0.1:0` loopback callback server, constant-time `CRYPTO_memcmp` OAuth `state` check, non-loopback peer rejection, 8 KiB callback header cap, CSP `default-src 'none'`, real system browser only (never embedded webview), zero embedded client secrets, zero third-party client IDs. |
| **Credential Storage (`SecretStore`)** | Plaintext token leaks in SQLite, `settings.ini`, logs, exports, or backups | Primary: Freedesktop Secret Service (`libsecret-1`); Secondary: KDE KWallet (`Qt6DBus`); Fallback: **explicit `SessionOnlySecretStore` (strictly in-memory)** — zero plaintext disk fallback. All sensitive `QByteArray` buffers wiped with `OPENSSL_cleanse`. Suite 187 scans raw SQLite bytes to verify zero OAuth/Minecraft tokens persist in DB. |
| **Token Refresh & Entitlements (`MicrosoftAuthService`, `MinecraftLaunchBuilder`)** | Entitlement bypass, expired token fallback to offline account | Strictly verifies `product_minecraft`/`game_minecraft` in `GET /entitlements/mcstore`. `MinecraftLaunchBuilder` refuses Microsoft launch if `!microsoftOwnsJava`, invalid 32-hex UUID, or missing/sentinel `"0"` access token. Never silently converts failed Microsoft sign-in into a local offline account. |
| **Official Account Isolation (`MinecraftLaunchBuilder`, `MinecraftLauncherService`)** | Credential exfiltration to local services, authlib downgrade | Unconditionally strips `-Dminecraft.api.*` from both `extraJvmArguments` and user `jvmArguments` when `accountType != AccountType::Local`. Official launches never start `VanillaSkinSessionService` and never invoke `LocalSkinService` local skin overrides. `redactSensitiveArguments()` masks `--accessToken`, `--xuid`, `--clientId`, `--session`, and `-Dhiko.cosmetic.bridgeToken=...`. |
| **ZeroTier Encrypted Cosmetic Sync (`ServerSkinSyncService`, `CosmeticSyncBridge`)** | Cleartext LAN/ZeroTier interception, MITM, wildcard internet exposure, unauthorized overwrites, replay attacks, DNS rebinding | `QSslServer` TLS 1.2/1.3 with persisted per-server ECDSA P-256 X.509 cert (`0600` private key) and strict constant-time SHA-256 certificate fingerprint pinning (fails closed on mismatch; never disables TLS verification). Refuses wildcard `0.0.0.0` / `::` binds. Requires scoped per-player HMAC-SHA256 credentials (`X-Hiko-Key-Id`, `X-Hiko-Timestamp` ±120 s, `X-Hiko-Nonce` replay cache, `X-Hiko-Signature`) on both writes AND cosmetic reads — ZeroTier membership alone is never treated as proof of authorization. `CosmeticSyncBridge` binds strictly to `127.0.0.1:0`, validates loopback `Host:` (`403`), requires per-launch random `X-Hiko-Bridge-Token` (`403`), and validates content-addressed SHA-256 PNGs. |
| **Optional Cosmetic Agent (`java/cosmetic-agent/`)** | Auth tampering, official JAR mutation | Open-source GPL-3.0-only 8.7 KB pure-Java agent loaded ONLY on explicit user opt-in (labeled `Vanilla + hiko Cosmetic Support`). Intercepts ONLY `getPackedTextures` & `unpackTextures`; preserves official capes/elytras; NEVER intercepts `joinServer`, `hasJoinedServer`, `fetchProfile`, or `accessToken`; NEVER modifies official Minecraft JARs on disk. |
| **Packaging Scripts & Flatpak Permissions (`packaging/`)** | Over-broad sandbox permissions, personal data loss on package removal, conflicting self-updates | DEB `postinst`/`postrm` and RPM `%post`/`%postun` touch only system desktop/icon caches — never `~/.local/share/hikoLauncher`. Flatpak manifest uses least-privilege Wayland-first + `fallback-x11`, `dri`, `pulseaudio`, `network`, portals (`OpenURI`, `FileChooser`, `Secret`), `org.freedesktop.secrets`, strictly NO `--filesystem=host`. `LauncherUpdateService` disables in-place self-updates for Flatpak and `/usr` system-managed (Arch/DEB/RPM) packages. |

---

## 2. Findings Identified & Resolved During v0.6.0 Verification

1. **`QSslServer` Signal Dispatch & Leaf Cert Pinning (`ServerSkinSyncService.cpp`):** Initial TLS test revealed `QSslServer` emits `pendingConnectionAvailable()` (not `QTcpServer::newConnection()`) post-handshake and `QNetworkReply::sslErrors` carries the peer cert in `errors.first().certificate()`. Fixed immediately; Suite 188 verified both mismatch fail-closed and exact-pin success.
2. **OpenSSL 4.x `X509_NAME` Const-Correctness (`ServerSkinSyncService.cpp`):** Replaced mutable `X509_get_subject_name()` mutation with portable `X509_NAME_new()` / `X509_set_subject_name()` / `X509_set_issuer_name()` / `X509_NAME_free()`, ensuring compilation across OpenSSL 3.x (Debian/Ubuntu/Fedora/openSUSE/Flatpak) and OpenSSL 4.x (Arch).
3. **Authlib `SkinManager` Hook Point (`HikoCosmeticAgent.java`):** Live Minecraft `26.4` visual inspection caught that `SkinManager.get()` calls `getPackedTextures()` + `unpackTextures()` rather than `getTextures()`. Re-architected agent to clone originals privately (`hiko$orig$*`) and wrap `getPackedTextures` + `unpackTextures` cleanly; live verified across MC `26.4`, `26.3`, and `1.21.4`.
4. **URL Scheme Validation (`DirectoryOpener::openExternalUrl`):** Enforced strict `http`/`https` allowlist, rejecting `file://` and `javascript:` URLs (verified in Suite 189).
5. **Clang ASan Heap-Use-After-Free & Defensive Copy (`AppState.cpp`, `tests/test_models.cpp`):** Clang 23.1.7 ASan caught a dangling `savedMs->id` reference after `removeAccount()` mutated `AccountRepository`'s vector; fixed the test and added a defensive by-value `accountId` copy in `AppState::removeAccount()`.
6. **Synchronous `QNetworkReply` Teardown (`ServerSkinSyncService.cpp`):** Hardened all 5 synchronous TLS/HTTP client helpers to check `reply->isOpen()` before `readAll()` and synchronously `disconnect()`/`abort()`/`delete reply` before stack `QNetworkAccessManager` destruction.
7. **Qt 6.4 Transfer-Timeout Misclassification (`NetworkRetryPolicy.cpp`):** Real Debian 12 (`Qt 6.4.2`) VM testing revealed Qt 6.4 reports `setTransferTimeout()` aborts as `OperationCanceledError`; normalized non-cancelled transfer timeouts to `TimeoutError` in `RetryingHttpGet::onReplyFinished()` while preserving non-retry for explicit user cancellations.
8. **Fedora `DEFAULT` Crypto-Policy `SHA1withRSA` Interoperability (`VanillaSkinSessionService.cpp`):** Real Fedora 41 VM testing revealed Red Hat's `rh-allow-sha1-signatures = no` blocks `EVP_sha1()` signatures; added an RFC 8017 §9.2 PKCS#1 v1.5 DigestInfo fallback over `RSA_PKCS1_PADDING` with constant-time `CRYPTO_memcmp` verification strictly for local-only experimental Authlib skin metadata, without altering system crypto policies.
9. **AppImage Cross-Distro Excludelist (`packaging/appimage/build-appimage.sh`):** Running the Debian 12-built AppImage on Arch Linux (`glibc 2.41`) exposed host `libgio-2.0.so.0` symbol conflicts against bundled `libmount.so.1`/`libpcre2-8.so.0`; expanded `should_skip_lib()` so the single `GLIBC_2.34` AppImage executes cleanly across Arch, Debian 12, Ubuntu 24.04 LTS, Fedora 41, and openSUSE.

---

## 3. Sanitizer, Static & Secret-Scan Verification

- **GCC 16.2.1 Release (`-Wall -Wextra`) & GCC 16.2.1 ASan+UBSan (`-fsanitize=address,undefined`, `halt_on_error=1`):** `0` compiler warnings and `0` sanitizer errors across all `189/189` `hiko_models_test` suites + `hiko_gui_test` (`38.21 s`).
- **Clang 23.1.7 ASan + UBSan (`-fsanitize=address,undefined`, `halt_on_error=1`):** `0` errors across BOTH `189/189` `hiko_models_test` suites AND `hiko_gui_test` (`27.30 s`).
- **Gitleaks Full-History Scan:** `0` secrets/leaks across the complete Git history.

---

## 4. Known Honest Limitations

- **Live Microsoft Login Pending Owner Client ID & Mojang Approval:** Complete OAuth 2.0 PKCE + XBL + XSTS + Minecraft Services + Entitlements + Profile + Official Skin Upload + Silent Refresh code is implemented and verified end-to-end against controlled loopback fixtures (Suite 187). Real live sign-in against Microsoft/Mojang production servers and live `online-mode=true` authenticated multiplayer require the owner's registered Entra Client ID and Mojang Game Service API approval (`docs/MICROSOFT_APP_REGISTRATION.md`).
- **Process Command-Line Token Exposure (Linux `/proc/<pid>/cmdline`):** Official Minecraft Java Edition requires passing `--accessToken <token>` on the JVM command line (Mojang protocol design). hikoLauncher minimizes additional exposure by redacting all logs, wiping in-memory buffers immediately after `QProcess::start`, and never persisting tokens in SQLite or config files.
- **Physical Second-Machine Remote ZeroTier Test:** Live two-client mutual Classic/Slim skin sync over pinned TLS + HMAC-SHA256 was verified on the host's local ZeroTier interface (`10.235.134.45`) across MC `26.4`, `26.3`, and `1.21.4`; testing across two physically separate computers remains pending availability of an authorized second peer machine.
