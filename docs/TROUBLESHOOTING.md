# hikoLauncher Troubleshooting & Linux Keyring Guide (`v0.7.0`)

## 1. Credential Storage & Linux Desktop Keyrings (§10)

`hikoLauncher` **never** writes Microsoft refresh tokens or Minecraft access tokens to plaintext files, SQLite databases, logs, or backups.

When a supported keyring is active, your Microsoft session persists securely across restarts:
1. **GNOME / GTK Desktops (Ubuntu, Fedora Workstation, Linux Mint, Pop!_OS):** Uses Freedesktop Secret Service (`org.freedesktop.secrets`) via `gnome-keyring-daemon`. Ensure `gnome-keyring` is unlocked at login (PAM unlock).
2. **KDE Plasma (Arch, Fedora KDE, openSUSE, SteamOS Desktop, Bazzite):** Uses KDE KWallet (`org.kde.kwalletd6` / `org.kde.kwalletd5`, or KWallet 6's Secret Service API). Open **System Settings → KDE Wallet** and ensure a default wallet is enabled.
3. **KeePassXC (Any Desktop / Window Manager):** Open KeePassXC → **Settings → Secret Service Integration** → enable Secret Service integration and expose a dedicated unlocked database group.
4. **Lightweight Window Managers & Custom Desktop Environments (KohikoDE, Sway, Hyprland, i3, Openbox, XFCE without keyring):**
   - If no keyring daemon is running, `hikoLauncher` automatically and transparently runs in **Session-Only (Memory Only)** mode. You can sign in and play normally during the session, and tokens are scrubbed from RAM on exit (`OPENSSL_cleanse`).
   - `hikoLauncher` never installs or reconfigures desktop daemons automatically. If you want persistent sign-in, start `gnome-keyring-daemon --start --components=secrets`, `kwalletd6`, or KeePassXC Secret Service in your session startup script.
5. **Flatpak Sandbox (`org.hikolauncher.hikoLauncher`):**
   - Uses `xdg-desktop-portal` (`Secret` portal) and `org.freedesktop.secrets`. Ensure `xdg-desktop-portal` and a host keyring daemon are running on the host desktop session.

---

## 2. Microsoft Authentication Errors

- **HTTP `403 Invalid App Registration` from `api.minecraftservices.com`:**
  - Microsoft Entra OAuth succeeded, Xbox Live and XSTS succeeded, and Minecraft Services rejected the application Client ID because Mojang's Java Edition Game Service API review is still pending approval. No client workaround can or should bypass Mojang API approval.
- **Xbox Error `2148916233` (No Xbox Live Profile):** Sign in once at `https://xbox.com` to create a free Xbox gamertag, then retry signing in.
- **Xbox Error `2148916235`:** Xbox Live is unavailable in the account's configured country/region.
- **Xbox Error `2148916236` / `2148916237`:** Adult age verification is required on `https://xbox.com`.
- **Xbox Error `2148916238` (Child Account):** Add the account to a Microsoft Family group by an adult organizer.
- **No Minecraft: Java Edition Entitlement:** The signed-in Microsoft account does not own Minecraft: Java Edition (or active Game Pass PC entitlement). Sign in with the Microsoft account that owns the game.

---

## 3. Upgrading from `v0.6.0` (Legacy Local Profiles)

- `v0.7.0` preserves all existing Minecraft instances, worlds, mods, presets, backups, and legacy account rows read-only — **nothing is deleted**.
- Open **Settings → Accounts**, click **+ Sign in with Microsoft…**, and sign in with an entitled Microsoft account. Your existing instances and worlds can immediately be launched with that account.

---

## 4. AppImage, Wayland, X11 & Graphics

- **AppImage fails with `dlopen(): error loading libfuse.so.2`:**
  - Run FUSE-free: `./hikoLauncher-0.7.0-x86_64.AppImage --appimage-extract-and-run` (or export `APPIMAGE_EXTRACT_AND_RUN=1`).
- **Wayland vs X11:**
  - Both `wayland` and `xcb` Qt 6 platform plugins are bundled. Force X11 if needed with `QT_QPA_PLATFORM=xcb`.
- **System Tray Missing (e.g., stock GNOME without AppIndicator):**
  - `hikoLauncher` detects missing tray support and refuses to hide the only accessible launcher window.
- **Java Runtime Missing:**
  - Open **Settings → Java & Performance** to discover system JVMs (`/usr/lib/jvm`, `/usr/lib64/jvm`, `/app/jre`, `~/.jdks`, `~/.sdkman`) or install managed Eclipse Temurin Java 8/17/21/25 runtimes directly inside `hikoLauncher`.
