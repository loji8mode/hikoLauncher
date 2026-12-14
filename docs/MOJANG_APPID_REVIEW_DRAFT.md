# Mojang Minecraft: Java Edition Game Service API — AppID Review Submission Draft

> **Purpose:** Ready-to-review draft prepared for the project owner to submit personally via Microsoft / Mojang's official Java Edition Game Service API review form (`https://aka.ms/mce-reviewappid`).  
> **Approval Status:** **NOT YET APPROVED** (last real owner test reached `api.minecraftservices.com/authentication/login_with_xbox` and received `HTTP 403 Invalid App Registration`, as expected prior to Mojang review approval).

---

## 1. Application Registration Summary

- **Application Name:** `hikoLauncher`
- **Project Type:** Free, open-source, independent, unofficial Linux-first Minecraft: Java Edition launcher (C++20 / Qt 6 Widgets)
- **License:** GNU General Public License v3.0 only (`GPL-3.0-only`)
- **Public Repository:** `https://github.com/loji8mode/hikoLauncher`
- **Project Website:** `https://loji8mode.github.io/hikoLauncher/`
- **Microsoft Entra Application (Client) ID:** `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`
- **Application Type:** Public Native Desktop Client (Mobile and desktop applications; public client flows enabled; **zero embedded client secret**)
- **Registered Redirect URI:** `http://127.0.0.1/oauth/callback` (RFC 8252 loopback dynamic ephemeral port)
- **Target Platform:** Linux (`x86_64`)

---

## 2. Authentication Flow & Ownership Enforcement (Primary Public Edition `v0.7.0`)

1. **Official System-Browser OAuth 2.0 + PKCE (`S256`):**
   - `hikoLauncher` never collects Microsoft passwords, never embeds a webview or fake login form, and never embeds any confidential application secret.
   - Authentication uses RFC 7636 PKCE (`S256`, 48-byte `RAND_bytes` verifier) and constant-time (`CRYPTO_memcmp`) OAuth `state` validation over an ephemeral loopback listener strictly bound to `127.0.0.1:0` (`http://127.0.0.1:<port>/oauth/callback`).
2. **Official Microsoft → Xbox Live → XSTS → Minecraft Services Pipeline:**
   - Exchanges authorization code at `https://login.microsoftonline.com/consumers/oauth2/v2.0/token` (`scope=XboxLive.signin offline_access`).
   - Authenticates with Xbox Live (`https://user.auth.xboxlive.com/user/authenticate`) and XSTS (`https://xsts.auth.xboxlive.com/xsts/authorize`, handling `XErr` codes `2148916233`, `2148916235`, `2148916236`, `2148916238`).
   - Exchanges XSTS token with `https://api.minecraftservices.com/authentication/login_with_xbox`.
   - Verifies Minecraft: Java Edition ownership via `GET https://api.minecraftservices.com/entitlements/mcstore` (strictly requiring `product_minecraft` or `game_minecraft`).
   - Retrieves official profile UUID, username, skin, and cape metadata via `GET https://api.minecraftservices.com/minecraft/profile`.
   - Supports authenticated official skin uploads (`POST https://api.minecraftservices.com/minecraft/profile/skins`) only with explicit user confirmation.
3. **Strict Core-Level Ownership Enforcement:**
   - Local/offline account creation is **removed** from `hikoLauncher`.
   - `AccountRepository::createLocalAccount()`, `MinecraftLaunchBuilder::buildCommand()`, and `MinecraftLauncherService` unconditionally reject any non-Microsoft account, unentitled Microsoft account (`ownsMinecraftJava == false`), invalid UUID, or missing/expired token across GUI, CLI, and imported profiles.
   - No settings flag, environment variable, hidden menu, or imported SQLite record can bypass Java Edition ownership verification.
   - All `-Dminecraft.api.*` authlib override properties are unconditionally stripped from JVM launch arguments; official launches always use official Mojang session/authentication servers (`--userType msa`).
   - Legacy `v0.6.0` SQLite local profile records are preserved strictly read-only so existing user worlds and instances are never lost, while strictly requiring an entitled Microsoft account before launching the full game.
   - Optional offline singleplayer play is permitted exclusively for a previously genuinely authenticated and entitled Microsoft account (verified Mojang UUID + prior Mojang verification timestamp), never allowing arbitrary offline usernames or unentitled access.

---

## 3. Credential Security & User Privacy

- **Zero Plaintext Credential Storage:** OAuth refresh tokens and Minecraft access tokens are stored exclusively in the Linux desktop keyring (`libsecret-1` Freedesktop Secret Service or KDE KWallet D-Bus).
- **Explicit Session-Only Mode:** On Linux sessions without an active desktop keyring (such as minimal window managers or custom desktop environments), `hikoLauncher` operates transparently in strict in-memory `SessionOnly` mode and **never** writes refresh or access tokens to SQLite, `settings.ini`, logs, exports, or backups.
- **Memory & Log Sanitization:** Sensitive buffers are scrubbed with `OPENSSL_cleanse`; launch command summaries redact `--accessToken`, `--xuid`, `--clientId`, and `--session`.
- **No Telemetry, Ads, or Monetization:** `hikoLauncher` is 100% free and open-source (`GPL-3.0-only`) with zero advertisements, zero tracking telemetry, and zero third-party credential relaying.

---

## 4. Full Transparency: Project History & Separate Private Local-Profile Edition

To provide complete transparency to Mojang's API review team:

- Earlier pre-release development milestones (`v0.1.0`–`v0.6.0`, prior to public production release) included local offline profile workflows during initial launcher prototyping.
- In **`v0.7.0`**, the project was formally separated into two completely independent codebases with distinct application identities:
  1. **Primary Public Edition (`hikoLauncher`, `org.hikolauncher.hikoLauncher`, public repo `loji8mode/hikoLauncher`):** Strictly enforces genuine Microsoft authentication and verified Minecraft: Java Edition entitlement across all launch paths and uses the dedicated public Client ID `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`.
  2. **Separate Private Local-Profile Development Edition (`hikoLauncher Local`, `org.hikolauncher.Local`, private repo `loji8mode/hikoLauncher-Local`):** Kept strictly private for isolated local development/testing. It has **all** Microsoft OAuth, Xbox Live, XSTS, Minecraft Services API code, credential storage, and Client ID `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087` completely removed, uses separate binaries and XDG directories, and is not publicly distributed.
- `hikoLauncher` is an independent, unofficial open-source project inspired by Prism Launcher (`GPL-3.0-only`) and MultiMC (`Apache-2.0`), clearly identifying itself as unofficial and not affiliated with or endorsed by Mojang Synergies AB or Microsoft Corporation.
