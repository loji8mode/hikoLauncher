# Privacy Policy

hikoLauncher is a free, open-source, local-first Linux desktop application (`GPL-3.0-only`).

## Zero Telemetry & Zero Advertising

- hikoLauncher collects **zero analytics, zero telemetry, zero advertising trackers, zero crash-reporting beacons, and zero user-tracking identifiers**.
- hikoLauncher operates no backend account server, no analytics server, and no third-party ad network.
- No background network requests are sent unless triggered by explicit user actions (e.g., signing in with Microsoft, refreshing Minecraft versions, browsing Modrinth, installing Java/loaders, or checking for updates when enabled).
- Offline Mode disables all outbound launcher network requests.

## Microsoft Authentication & Credential Handling

- hikoLauncher **never asks for, sees, or stores your Microsoft password**.
- Signing in opens Microsoft's official OAuth 2.0 login page in your own system web browser using PKCE (S256) and a localhost loopback redirect (`http://127.0.0.1:<port>/oauth/callback`).
- Microsoft refresh tokens are stored exclusively in your Linux desktop keyring via FreeDesktop Secret Service (`org.freedesktop.secrets`, e.g. GNOME Keyring, KDE KWallet 6, KeePassXC) or KDE KWallet D-Bus, namespaced to `org.hikolauncher.hikoLauncher`.
- Refresh tokens are **never** written to plaintext files or SQLite databases. If no desktop keyring is active in your session, credentials remain strictly in process memory for the current session and are discarded when the launcher exits.
- Access tokens, refresh tokens, Xbox Live/XSTS tokens, and authorization codes are automatically redacted from logs, crash reports, exports, and backups.

## Local Data Storage

- Clean installations of the primary edition store all mutable launcher data exclusively in `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`), configuration in `$XDG_CONFIG_HOME/hikoLauncher`, and cache in `$XDG_CACHE_HOME/hikoLauncher`.
- Existing pre-release `~/.local/share/hikoLauncher-dev` installations are preserved non-destructively without moving or deleting files.
- If you also run the separate private `hikoLauncher Local` development edition (`org.hikolauncher.Local`), it uses completely isolated directories (`~/.local/share/hikoLauncher-Local`, `~/.config/hikoLauncher-Local`) and never shares credentials or overwrites primary-edition files.
- hikoLauncher never reads, modifies, or borrows credentials from `~/.minecraft`, `~/.tlauncher`, or Prism Launcher.
- Sensitive local files (such as per-server skin sync credentials) are stored locally with owner-only `0600` permissions and are excluded from profile exports, backups, and diagnostic logs.

## Third-Party Services & Network Requests

When you actively use online features, hikoLauncher connects directly from your machine to the official upstream endpoints:
- **Microsoft / Xbox Live / Minecraft Services** (`login.microsoftonline.com`, `user.auth.xboxlive.com`, `xsts.auth.xboxlive.com`, `api.minecraftservices.com`) *only* during explicit Microsoft sign-in, token refresh, entitlement verification, and official profile/skin loading.
- **Mojang / Piston Meta** (`piston-meta.mojang.com`, `resources.download.minecraft.net`) for Minecraft manifests, JARs, and assets.
- **Fabric / Forge / NeoForge** official metadata and Maven repositories for mod loaders.
- **Adoptium Eclipse Temurin API** (`api.adoptium.net`) when installing managed Java runtimes.
- **Modrinth API v2** (`api.modrinth.com`) for content browsing and dependency resolution.
- **CurseForge**: Clicking the compact `CurseForge ↗` button opens `curseforge.com` in your web browser for manual download and local import — hikoLauncher never scrapes CurseForge pages and requires zero embedded API keys.
- **ZeroTier** (`zerotier-one`) *only* when you explicitly configure a local dedicated server to bind to an existing ZeroTier interface.
- **GitHub Releases** (`github.com/loji8mode/hikoLauncher`) when checking for launcher updates.
