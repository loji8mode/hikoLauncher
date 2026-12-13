# hikoLauncher — Microsoft / Minecraft: Java Edition Application Registration Guide

To authenticate official Microsoft accounts with Minecraft: Java Edition, hikoLauncher uses a **public native-client OAuth 2.0 Authorization Code + PKCE (`S256`)** flow with a loopback redirect (`http://127.0.0.1:<ephemeral-port>/oauth/callback`).

> **Policy & Security Commitments**
> - hikoLauncher **never** reuses or embeds Prism Launcher, MultiMC, Lunar Client, or official Minecraft Launcher client IDs without explicit authorization.
> - hikoLauncher **never** embeds a confidential OAuth client secret in the desktop binary.
> - hikoLauncher **never** bypasses Mojang's Minecraft: Java Edition Game Service API application approval or entitlement checks.
> - Without Mojang application approval, `POST https://api.minecraftservices.com/authentication/login_with_xbox` returns **HTTP 403 (`Invalid app registration`)**, which hikoLauncher surfaces transparently in `MicrosoftAuthDialog`.

---

## Step 1: Register a hikoLauncher Application in Microsoft Entra (Azure Portal)

1. Sign in to the [Microsoft Entra Admin Center / Azure Portal](https://portal.azure.com/#view/Microsoft_AAD_RegisteredApps/ApplicationsListBlade) using the project owner's Microsoft account.
2. Select **App registrations → New registration**.
3. Configure the registration:
   - **Name:** `hikoLauncher`
   - **Supported account types:** **Personal Microsoft accounts only** (`consumers` tenant — required for consumer Xbox Live / Minecraft Java Edition accounts).
   - **Redirect URI:**
     - Platform: **Public client/native (mobile & desktop)**
     - URI: `http://127.0.0.1` *(RFC 8252 permits any ephemeral loopback port for native desktop apps)*.
4. Click **Register**, then copy the **Application (client) ID** (standard UUID format, e.g. `xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx`).
5. Under **Authentication**:
   - Confirm **Allow public client flows** is enabled (`Yes`).
   - Confirm **NO** client secret is created under **Certificates & secrets** (desktop apps are public native clients and rely on PKCE `S256`, never embedded secrets).
6. Under **API permissions**:
   - Ensure delegated permissions cover `XboxLive.signin` and `offline_access` (requested dynamically in the OAuth `scope` parameter).

---

## Step 2: Submit the Client ID for Official Mojang Game Service API Review

Per Mojang's official policy (*[New Java Edition Game Service API Review or Application Process](https://help.minecraft.net/hc/en-us/articles/16254801392141-New-Java-Edition-Game-Service-API-Review-or-Application-Process)*):

1. Open Mojang's official application review form linked from the article (`https://aka.ms/mce-reviewappid`).
2. Provide:
   - **Application Name:** `hikoLauncher`
   - **Application Type:** Native open-source Linux Minecraft launcher (`GPL-3.0-only`)
   - **Microsoft Entra Application (Client) ID:** The UUID obtained in Step 1
   - **Repository / Website URL:** `https://github.com/loji8mode/hikoLauncher`
   - **Authentication Flow Description:** System-browser OAuth 2.0 Authorization Code + PKCE (`S256`) with loopback redirect (`http://127.0.0.1`), Linux Secret Service (`libsecret-1`) / KDE KWallet credential storage (with explicit session-only fallback), zero password collection, zero embedded secrets, strict `entitlements/mcstore` Java Edition ownership verification.
3. Wait for approval confirmation from Mojang Enforcement. Until Mojang whitelists the Client ID, Xbox Live + XSTS will succeed, and Minecraft Services (`/authentication/login_with_xbox`) will return HTTP `403`.

---

## Step 3: Configure the Approved Client ID in hikoLauncher

You can configure the approved UUID in either of two ways:

### Option A — Build-Time Configuration (Official Builds)
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DHIKO_MS_CLIENT_ID="<your-approved-client-id-uuid>"
cmake --build build
```

### Option B — Runtime Environment Variable (Testing / Personal Builds)
```bash
HIKO_MS_CLIENT_ID="<your-approved-client-id-uuid>" ./build/hikoLauncher
```

> **Note:** A public native OAuth Client ID is **not** a secret (unlike a client secret or refresh token), and must still be a valid UUID owned by hikoLauncher. Refresh tokens and Minecraft access tokens are stored exclusively in the OS keyring (`libsecret` / `KWallet`) or explicit session-only memory — never in SQLite, `settings.ini`, logs, or backup archives.
