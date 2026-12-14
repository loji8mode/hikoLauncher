# hikoLauncher `v0.7.0` — Comprehensive Security, Edition Separation & Regression Audit Report

**Date:** 2026-12-14  
**Version / Tag:** `v0.7.0` (`milestone-7.0-production-edition`)  
**Scope:** Primary public edition (`org.hikolauncher.hikoLauncher`) transition to official Microsoft-only accounts with core ownership enforcement, Microsoft Entra public Client ID configuration (`2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`), non-destructive `v0.6.0` database migration, enhanced Linux keyring diagnostics, edition separation from private `hikoLauncher Local` (`org.hikolauncher.Local`), CI/CD security hardening, signed updater & multi-distro packaging, plus full preservation of all prior `v0.5.1`–`v0.6.0` security remediations.

---

## 1. Audited Launch Entry Points & Core Ownership Enforcement (§5, §7, §18)

Every Minecraft client launch entry point in `src/` was audited (`rg` across `MinecraftLaunchBuilder::buildCommand`, `startInstallAndPlay`, `QProcess::startDetached`):

| Entry Point | Enforcement Mechanism | Verified Behavior |
|---|---|---|
| **Account Creation (`AccountRepository::createLocalAccount`, `AppState::addLocalAccount`)** | Unconditionally disabled in primary edition | Returns empty ID + clear Microsoft-account error; never writes an offline account row (Suite 190). |
| **Launch Command Builder (`MinecraftLaunchBuilder::buildCommand`)** | Core invariant enforced for ALL callers (GUI, CLI, verification harnesses, imported DBs) | Unconditionally rejects `AccountType::Local` (even if `allowVerifiedOfflinePlay=true`), rejects `microsoftOwnsJava == false`, rejects invalid 32-hex UUIDs, rejects missing/sentinel `"0"` access tokens when online, unconditionally strips ALL `-Dminecraft.api.*` JVM properties, and enforces `--userType msa` (Suites 187, 190). |
| **Launch Orchestrator (`MinecraftLauncherService::beginWorkflow` & `stepPrepareAndLaunch`)** | Enforced before downloads/launch and again before `QProcess::start` | Blocks missing, legacy local, unentitled, or unauthenticated accounts; never invokes `VanillaSkinSessionService` local authlib override; permits explicit verified offline singleplayer continuity strictly for a previously genuinely authenticated & entitled Microsoft account (`ownsMinecraftJava == true` + `microsoftLastVerifiedAt`) (Suites 190, 191). |
| **CLI & Alternate Flags (`src/main.cpp`, `Verify*.cpp`)** | All client launches route through `MinecraftLauncherService` / `MinecraftLaunchBuilder` | Zero CLI flag, settings flag, environment variable, hidden menu, or imported SQLite record can bypass Java Edition ownership verification. |
| **Legacy `v0.6.0` Database Migration (`AccountRepository`, `SettingsPage`)** | Non-destructive read-only preservation | Existing `v0.6.0` `AccountType::Local` rows, profiles, worlds, mods, presets, dedicated servers, and backups remain untouched. Legacy rows are marked `Legacy local profile (read-only) — Microsoft authentication required to launch`, never silently deleted, and never converted into Microsoft accounts (Suite 191). |

---

## 2. Microsoft Entra Identity & Linux Credential Security (§7, §10)

- **Dedicated Public Client ID:** `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087` (`MicrosoftAuthService::kRegisteredPublicClientId`), redirect URI `http://127.0.0.1/oauth/callback` (RFC 8252 dynamic loopback port), RFC 7636 PKCE (`S256`, 48-byte `RAND_bytes`), constant-time `CRYPTO_memcmp` OAuth `state` validation, **zero embedded client secret**, zero borrowed third-party Client IDs (Suite 192).
- **Zero Plaintext Credential Storage:** `SecretStore` uses Freedesktop Secret Service (`libsecret-1` — GNOME Keyring, KDE KWallet 6, KeePassXC) or KDE KWallet D-Bus (`Qt6::DBus`) scoped strictly to `org.hikolauncher.hikoLauncher`. When no active desktop keyring is detected (e.g., KohikoDE, Sway, Hyprland, i3, minimal WMs), `SecretStore` falls back transparently to **`SessionOnlySecretStore`** (strictly in-memory with `OPENSSL_cleanse` wiping on exit) and displays actionable `$XDG_CURRENT_DESKTOP`/Flatpak-aware guidance without auto-installing or reconfiguring user daemons.
- **Redaction:** `--accessToken`, `--xuid`, `--clientId`, `--session`, OAuth codes, and refresh tokens are redacted from all logs, exports, and backups; raw SQLite file scans confirm zero tokens persisted in DB (Suite 187).

---

## 3. Edition Separation & Private Repository Audit (§3, §4, §8, §18)

| Dimension | Primary Public Edition (`hikoLauncher`) | Private Local Edition (`hikoLauncher Local`) |
|---|---|---|
| **Application ID** | `org.hikolauncher.hikoLauncher` | `org.hikolauncher.Local` |
| **Binaries** | `hikoLauncher`, `hikoServerSupervisor` | `hikoLauncher-local`, `hikoServerSupervisor-local` |
| **XDG Data / Config** | `~/.local/share/hikoLauncher`, `~/.config/hikoLauncher` | `~/.local/share/hikoLauncher-Local`, `~/.config/hikoLauncher-Local` |
| **Supervisor Socket** | `$XDG_RUNTIME_DIR/hikoLauncher-<hash>/supervisor.sock` | `$XDG_RUNTIME_DIR/hikoLauncher-Local-<hash>/supervisor-local.sock` |
| **Microsoft OAuth / Client ID** | Present (`2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`, zero secret) | **100% Removed** (`rg` verified: zero OAuth/XBL/XSTS/MC Services/`SecretStore`/Client ID symbols in `src/`, `packaging/`, `CMakeLists.txt`) |
| **GitHub Visibility** | Public (`loji8mode/hikoLauncher`, `v0.7.0` NOT pushed yet) | **PRIVATE** (`loji8mode/hikoLauncher-Local`, `"isPrivate": true`, commit `c5a6b89`, zero releases/binaries) |
| **Live Coexistence Test** | Verified side by side in isolated XDG dirs (Suite 193 + live smoke test) | Verified side by side in isolated XDG dirs (`hikoLauncher-local 0.7.0-local`, `189/189` + `hiko_gui_test` PASS) |

---

## 4. Automated Test, Sanitizer & Secret-Scan Results (§18)

- **Primary Edition (`v0.7.0`) Release Build (GCC 16.2.1, `-Wall -Wextra`):** `0` compiler warnings; **`193/193` `hiko_models_test` suites (`23.19 s`) + `hiko_gui_test` (`1.40 s`) — 100% PASS**.
- **GCC 16.2.1 ASan + UBSan (`-fsanitize=address,undefined -fno-sanitize-recover=all`, `halt_on_error=1`):** `0` compiler warnings, `0` sanitizer errors across all `193/193` backend suites + `hiko_gui_test`.
- **Clang 23.1.7 ASan + UBSan (`-fsanitize=address,undefined -fno-sanitize-recover=all`, `halt_on_error=1`):** `0` errors across all `193/193` backend suites (`25.38 s`) + `hiko_gui_test` (`1.79 s`).
- **Cross-Distribution Verification (`193/193` + `hiko_gui_test`):** Passed natively on Arch Linux (`makepkg check()`), Debian 12 Bookworm VM, Ubuntu 24.04 LTS VM, Fedora 41 VM (`rpmbuild %check`), and openSUSE Leap 15.6 VM (`rpmbuild %check`).
- **Private Edition (`hikoLauncher Local`, `0.7.0-local`):** `0` compiler warnings; **`189/189` `hiko_models_test` suites (`26.23 s`) + `hiko_gui_test` (`1.43 s`) — 100% PASS**; Gitleaks full-history scan: **`0` leaks**.
- **Primary Edition Gitleaks Full-History Scan:** Verified **`0` leaks** (with narrow `.gitleaks.toml` allowlisting only the 3 public upstream Prism Launcher Git commit SHA-1 references cited in `ARCHITECTURE.md` / `CHANGELOG.md`).

---

## 5. Honest Remaining Limitations & External Blockers

1. **Mojang Game Service API Review Pending:** A real owner-initiated authentication attempt with Client ID `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087` succeeded through Microsoft OAuth, Xbox Live, and XSTS, and reached `api.minecraftservices.com/authentication/login_with_xbox`, which returned `HTTP 403 Invalid App Registration` as expected prior to Mojang review approval. Live entitled Microsoft gameplay is **not** declared complete until Mojang approves the application (`docs/MOJANG_APPID_REVIEW_DRAFT.md`) and a live authorized launch is executed.
2. **Production Ed25519 Release Signing Key:** Offline release signing keypair generation remains a maintainer-only step outside Git (`docs/RELEASE_PROCESS.md`).
3. **Headless VM vs Full Interactive Desktop Scope:** Cross-distribution KVM VM tests verified compilation, unit/GUI tests, package install/uninstall lifecycle, and `Xvfb` GUI startup; full interactive 3D GPU gameplay on non-Arch desktops (GNOME/KDE/XFCE/Wayland) and untested derived distributions (Mint, CachyOS, EndeavourOS, Manjaro, Pop!_OS, Nobara, Bazzite, SteamOS) are honestly distinguished in `docs/LINUX_COMPATIBILITY.md`.
