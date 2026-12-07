# Privacy Policy

hikoLauncher is a local-first, open-source Linux desktop application (`GPL-3.0-only`).

## Zero Telemetry

- hikoLauncher collects **zero analytics, zero telemetry, zero crash-reporting beacons, and zero tracking identifiers**.
- No background network requests are sent unless triggered by explicit user actions (e.g., refreshing Minecraft versions, browsing Modrinth, installing Java/loaders, checking for updates when enabled).
- Offline Mode disables all outbound launcher network requests.

## Local Data Storage

- Clean installations store all mutable launcher data exclusively in `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`) and settings in `$XDG_CONFIG_HOME/hikoLauncher`.
- Existing pre-release `~/.local/share/hikoLauncher-dev` installations are preserved non-destructively without moving or deleting files.
- hikoLauncher never reads, modifies, or borrows credentials from `~/.minecraft`, `~/.tlauncher`, or Prism Launcher.
- Sensitive local files (such as optional user-provided CurseForge API keys and per-server skin credentials) are stored locally with owner-only `0600` permissions and are excluded from profile exports, backups, and diagnostic logs.

## Third-Party Services & Network Requests

When you actively use online features, hikoLauncher connects directly from your machine to the official upstream endpoints:
- **Mojang / Piston Meta** (`piston-meta.mojang.com`, `resources.download.minecraft.net`) for Minecraft manifests, JARs, and assets.
- **Fabric / Forge / NeoForge** official metadata and Maven repositories for mod loaders.
- **Adoptium Eclipse Temurin API** (`api.adoptium.net`) when installing managed Java runtimes.
- **Modrinth API v2** (`api.modrinth.com`) for content browsing and dependency resolution.
- **CurseForge Core API v1** (`api.curseforge.com`) *only* if you explicitly configure your own personal CurseForge API key in Settings → Content Sources. Without a key, hikoLauncher respects Overwolf/CurseForge Terms of Use and never scrapes CurseForge pages or embeds third-party keys.
- **ZeroTier** (`zerotier-one`) *only* when you explicitly configure a local dedicated server to bind to an existing ZeroTier interface.
- **GitHub Releases** (`github.com/loji8mode/hikoLauncher`) when checking for launcher updates.
