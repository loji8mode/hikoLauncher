# Third-Party Notices & Attribution

hikoLauncher is licensed under the **GNU General Public License v3.0 only (`GPL-3.0-only`)**. See [`LICENSE`](../LICENSE) for the full license text.

## Original Project Inspiration & Attribution

- **Prism Launcher / MultiMC:** Architectural inspiration for clean multi-instance isolation, library deduplication, and Linux-first Minecraft launcher ergonomics. hikoLauncher is an independent C++20/Qt 6 codebase written from scratch and does not share or borrow credentials, settings, or API keys from Prism Launcher.
- **Mojang / Microsoft Notice:** Minecraft is a trademark of Mojang Synergies AB. hikoLauncher is an independent community project and is **not** affiliated with, endorsed by, or approved by Mojang or Microsoft.

## Core Native Libraries & Runtime Dependencies

| Component | License | Purpose in hikoLauncher |
|---|---|---|
| **Qt 6** (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network`, `DBus`) | LGPL-3.0 / GPL-3.0 | Native Linux GUI, SQLite driver, networking, IPC, KWallet D-Bus integration |
| **libsecret (`libsecret-1`)** | LGPL-2.1-or-later | FreeDesktop Secret Service (`org.freedesktop.secrets`) secure credential storage |
| **OpenSSL** (`libcrypto`, `libssl`) | Apache-2.0 | Ed25519 updater signature verification, HMAC-SHA256 skin auth, TLS |
| **zlib** | Zlib | Compression & archive support |
| **minizip / minizip-ng** | Zlib | Native safe ZIP extraction & backup creation |
| **libxml2** | MIT | Native bounded HTML DOM parsing & description sanitization |
| **SQLite** (via Qt Sql) | Public Domain | Local profile, account, server, backup, and cache database |

## Optional Integrations & Third-Party Ecosystem Services

- **Microsoft Identity Platform / Xbox Live / Minecraft Services**: Official OAuth 2.0 + PKCE authentication and Minecraft Java Edition entitlement/profile verification using hikoLauncher's dedicated public native Client ID (`2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`, zero embedded client secret).
- **Modrinth API v2**: Open Minecraft mod/pack catalog used for browsing, updates, and dependency resolution.
- **CurseForge**: Opened directly in the user's system browser via the compact `CurseForge ↗` button for manual download and local import (zero scraping, zero embedded API keys).
- **Adoptium Eclipse Temurin**: Official OpenJDK builds installed on demand into isolated user storage.
- **CustomSkinLoader** (`GPL-3.0-only`): Optional client-side Minecraft mod for CustomSkinAPI server sync (installed on demand from official Modrinth releases; not bundled inside hikoLauncher binaries).
- **ZeroTier One** (`BSL-1.1` / optional system tool): Optional private virtual networking integration invoked strictly via local CLI when installed by the user.
- **AppImage `appimagetool` (`1.9.1`)**: Build-time packaging tool (`MIT`) verified by SHA-256 during AppImage creation.
