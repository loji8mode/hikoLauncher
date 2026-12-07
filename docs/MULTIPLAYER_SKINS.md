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

## Experimental Vanilla Skin Support

Unmodified Vanilla Minecraft clients enforce Mojang's `YggdrasilMinecraftSessionService` RSA-SHA1 signature check (against Mojang's bundled public key) and `.minecraft.net` / `.mojang.com` texture domain allowlist. Without a client mod (like CustomSkinLoader) or an external JVM authlib agent, unmodified Vanilla clients cannot load arbitrary local PNG skin URLs.

- hikoLauncher includes an opt-in **Settings → Accounts → Experimental Vanilla Skins** toggle (default **Off**) displaying the warning:
  > *Experimental: Skin visibility may not work on all Minecraft versions or servers.*
- hikoLauncher never injects unverified closed-source binaries or falsifies Mojang signatures. For reliable multiplayer custom skins, use **Fabric, Forge, or NeoForge** with CustomSkinLoader.
