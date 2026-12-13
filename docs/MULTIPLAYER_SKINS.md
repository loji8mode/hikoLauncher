# Multiplayer Local-Account Skin Synchronization (v0.5.1)

hikoLauncher provides mutual custom skin visibility (Classic 4px, Slim 3px, and full 3D outer jacket/hat/sleeve/pants layers) for local accounts on local and private multiplayer servers.

## Verified Mod Loaders (Live Two-Client F2 Verification)

All four target modded Minecraft environments were live-verified in Milestone 5.1B using **two independent Minecraft clients** (`HikoSkinA` Classic Magenta/Gold + `HikoSkinB` Slim Cyan/Lime) joining a background `hikoServerSupervisor`-hosted dedicated server, including live skin updates (`Red/White`), GUI-exit supervisor survival, and full server-restart persistence:

| Loader & Minecraft Version | Verified Client Skin Mod | Status |
|---|---|---|
| **Fabric `26.3`** | `CustomSkinLoader_Fabric-15.1.jar` | **Live-Verified (2 clients + F2 screenshots)** |
| **Fabric `1.21.1`** | `CustomSkinLoader_Fabric-15.1.jar` | **Live-Verified (2 clients + F2 screenshots)** |
| **Forge `1.20.1`** | `CustomSkinLoader_ForgeV2-14.28.jar` (Java 17) | **Live-Verified (2 clients + F2 screenshots)** |
| **NeoForge `1.21.1` (`21.1.268`)** | `CustomSkinLoader_Universal-14.28.jar` | **Live-Verified (2 clients + F2 screenshots)** |

> **NeoForge Technical Note:** In Milestone 5.1B, [`MinecraftLaunchBuilder`](../src/core/MinecraftLaunchBuilder.cpp) was enhanced to expose Forge/NeoForge's resource-only `client-<mc>-<form>-extra.jar` (zero `.class` files) on `-cp` while appending its filename to `-DignoreList`, enabling `ClassLoader.getSystemClassLoader().getResource("version.json")` for CustomSkinLoader and other standard mods without JPMS split-package conflicts.

## Security & Authorization Model (Hardened in v0.5.1)

- **Strict Role Separation:**
  1. **Public Read-Only CustomSkinAPI:** `GET /csl/{USERNAME}.json`, `GET /csl/textures/{SHA256}`, `GET /hiko/v1/extralist`, `GET /hiko/v1/health` (scoped strictly to the server's chosen bind interface: Localhost, LAN, or ZeroTier).
  2. **Narrowly Scoped Per-Player Credentials:** Stored owner-only (`0600`) in `<serverRoot>/skin_sync/credentials.json` and bound to a specific player username & server-assigned owner ID. Ordinary players never receive a server-wide admin credential.
  3. **HMAC-SHA256 Signed Requests (Zero Cleartext Secrets on Wire):** Upload/delete endpoints authenticate using OpenSSL `HMAC(EVP_sha256(), ...)` over `METHOD\nPATH\nTIMESTAMP\nNONCE\nSHA256(BODY)` (`X-Hiko-Key-Id`, `X-Hiko-Timestamp` ±120 s window, `X-Hiko-Nonce` bounded replay cache, `X-Hiko-Signature`). Legacy cleartext `X-Hiko-Skin-Token` requests are explicitly rejected (`401`).
  4. **Single-Use Expiring Invite Registration:** `POST /hiko/v1/register` allows players to claim a per-player credential without sharing an admin key.
  5. **Secret-Free Server Invitations:** Server invitation cards never embed tokens or secrets.
- **Offline-Mode Identity Honesty:** For offline-mode servers (`online-mode=false`), cosmetic skin registration is explicitly distinguished from Mojang/Microsoft authentication — an offline username does not cryptographically prove a player's Minecraft account identity.

## Experimental Vanilla Skin Support (v0.5.3)

Starting in **v0.5.3**, the opt-in **Settings → Accounts → Experimental Vanilla Skin Support** toggle (default **Off**) is backed by a real loopback-only (`127.0.0.1`, ephemeral port) local `authlib` session & texture service ([`VanillaSkinSessionService`](../src/core/VanillaSkinSessionService.h)):

- **How it works (zero JAR edits, zero mod loaders, zero external uploads):**
  - Generates an ephemeral in-memory **RSA-2048** keypair (`EVP_RSA_gen(2048)`) served via `GET /publickeys` and signs Base64 `textures` properties with `SHA1withRSA`.
  - **Minecraft `26.x+` (`authlib 10+`):** Passes `-Dminecraft.api.discovery.host=http://127.0.0.1:<port>/discovery` using Mojang's built-in `MinecraftServicesDiscoveryService` (with loopback `validUris`).
  - **Minecraft `1.20`–`1.21.x` (`authlib 6.x`):** Passes `-Dminecraft.api.env=custom` + loopback host properties and pre-populates `<assetsDir>/skins/<guavaSha1[0..2]>/<guavaSha1>` (Guava `Hashing.sha1().hashUnencodedChars`, UTF-16LE SHA-1) so Vanilla's `SkinTextureDownloader` reads the local PNG directly from disk without contacting Mojang servers.
- **Verified In-Game Matrix (Genuine Minecraft F2 Screenshots):**

| Scenario | Verified Result | Notes |
|---|---|---|
| **Local player in Vanilla Singleplayer (`26.3` & `1.21.4`)** | **Works (Classic 4px, Slim 3px, 3D outer layers, skin updates, disable-revert)** | Verified in native F5/F2 screenshots (`archives/screenshots-m5.3/`). Zero JAR edits, zero mods, keeps accounts/profiles/resource packs independent. |
| **Local player on a standard `online-mode=false` Vanilla multiplayer server** | **Default skins shown** | Unmodified offline-mode Vanilla servers send empty `GameProfile` properties for every player, overriding local client profile properties on join. |
| **Two hikoLauncher Vanilla clients on a shared-session `online-mode=true` Vanilla server** | **Works mutually (Classic & Slim verified on `26.3`)** | Requires both clients and the dedicated server to share the same `VanillaSkinSessionService` via `join`/`hasJoined` (`SESSION/verify`). Because hikoLauncher binds `VanillaSkinSessionService` strictly to `127.0.0.1` loopback by default for security, this is not enabled across LAN/ZeroTier automatically. |
| **Unmodified Vanilla peer (not using hikoLauncher / custom authlib session)** | **Cannot see local custom skins** | Unmodified Vanilla clients trust only Mojang's hardcoded RSA public keys and `textures.minecraft.net`; hikoLauncher never forges Mojang signatures or uploads skins externally without consent. |

- **Recommendation for Multiplayer:** For reliable, authenticated mutual multiplayer skin visibility across LAN/ZeroTier without external skin uploads, continue using **Fabric, Forge, or NeoForge** with **CustomSkinLoader** and hikoLauncher's hardened **`ServerSkinSyncService`**.
