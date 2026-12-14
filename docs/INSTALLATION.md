# Installing hikoLauncher (`v0.7.0` — Official Microsoft Edition)

**hikoLauncher** (`org.hikolauncher.hikoLauncher`) is a lightweight, native C++20 / Qt 6 Widgets Linux Minecraft launcher and local dedicated server manager.

> **Official Account Requirement:** The primary public edition (`v0.7.0`) requires an official Microsoft account with verified **Minecraft: Java Edition** ownership to launch Minecraft. Existing `v0.6.0` worlds, instances, presets, dedicated servers, and backups are preserved non-destructively.

---

## 1. Universal Linux x86_64 AppImage (Recommended for Most Distros)

Built on Debian 12 Bookworm (`GLIBC_2.34` baseline) with bundled Qt 6 X11 + Wayland support. Verified on Arch Linux, Debian 12, Ubuntu 24.04 LTS, Fedora 41, and openSUSE Leap 15.6.

```bash
sha256sum -c SHA256SUMS.txt --ignore-missing
chmod +x hikoLauncher-0.7.0-x86_64.AppImage
./hikoLauncher-0.7.0-x86_64.AppImage

# Without FUSE2 (e.g., Ubuntu 24.04+, Fedora, containers):
APPIMAGE_EXTRACT_AND_RUN=1 ./hikoLauncher-0.7.0-x86_64.AppImage
```

---

## 2. Arch Linux — AUR (Source & Binary)

Recipes live in `packaging/aur/hikolauncher/` and `packaging/aur/hikolauncher-bin/` (once published to AUR):

```bash
# Build from source
yay -S hikolauncher

# Prebuilt binary package
yay -S hikolauncher-bin
```

---

## 3. Arch Linux — Signed Native `pacman` Repository

Once published by the maintainer:

1. Import and verify the repository GPG signing key:
   ```bash
   curl -fsSL https://loji8mode.github.io/hikoLauncher/repo/x86_64/hikolauncher-signing-key.asc -o /tmp/hikolauncher.asc
   sudo pacman-key --add /tmp/hikolauncher.asc
   sudo pacman-key --lsign-key <PUBLISHED_KEY_FINGERPRINT>
   ```
2. Add the repository to `/etc/pacman.conf`:
   ```ini
   [hikolauncher]
   SigLevel = Required DatabaseRequired
   Server = https://loji8mode.github.io/hikoLauncher/repo/$arch
   ```
3. Install natively:
   ```bash
   sudo pacman -Syu hikolauncher
   ```

---

## 4. Arch Linux — Local `.pkg.tar.zst` Package

```bash
sha256sum -c SHA256SUMS.txt --ignore-missing
sudo pacman -U hikolauncher-0.7.0-1-x86_64.pkg.tar.zst
```

---

## 5. Debian 12 & Ubuntu 24.04 LTS (`.deb`)

```bash
# Debian 12 Bookworm
sudo apt install ./hikolauncher_0.7.0-1_debian12_amd64.deb

# Ubuntu 24.04 LTS (and compatible derivatives such as Linux Mint 22 / Pop!_OS 24.04)
sudo apt install ./hikolauncher_0.7.0-1_ubuntu2404_amd64.deb
```

---

## 6. Fedora 41 & openSUSE Leap 15.6 (`.rpm`)

```bash
# Fedora 41 (and Nobara)
sudo dnf install ./hikolauncher-0.7.0-1.fc41.x86_64.rpm

# openSUSE Leap 15.6
sudo zypper install ./hikolauncher-0.7.0-1.opensuse156.x86_64.rpm
```

---

## 7. Flatpak (Sandboxed, Flathub-Ready)

App ID: `org.hikolauncher.hikoLauncher` (`org.kde.Platform//6.10` + `org.freedesktop.Sdk.Extension.openjdk21//25.08`, strictly zero `--filesystem=host`).

```bash
flatpak install --user ./hikoLauncher-0.7.0-x86_64.flatpak
flatpak run org.hikolauncher.hikoLauncher
```

---

## 8. Portable Linux Archive (`.tar.gz`)

```bash
sha256sum -c SHA256SUMS.txt --ignore-missing
tar -xzf hikoLauncher-0.7.0-linux-x86_64.tar.gz
cd hikoLauncher-0.7.0-linux-x86_64
./bin/hikoLauncher
```

---

## 9. Building from Source

Install CMake, Ninja, Qt 6 (`base`, `svg`, `sqlite`, `dbus`), `openssl`, `zlib`, `minizip`, `libxml2`, and `libsecret`, then run:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j"$(nproc)"
HIKO_OFFLINE_ONLY=1 ctest --test-dir build --output-on-failure
sudo cmake --install build
```

---

## Data Directories, Keyring & Upgrade Continuity

- **XDG Paths:** Mutable data lives in `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`), config in `$XDG_CONFIG_HOME/hikoLauncher`, cache in `$XDG_CACHE_HOME/hikoLauncher`, and supervisor socket in `$XDG_RUNTIME_DIR/hikoLauncher-<hash>/supervisor.sock`.
- **Upgrading from `v0.6.0`:** Existing worlds, instances, mods, presets, dedicated servers, and backups are preserved untouched. Legacy local profiles appear read-only with migration guidance; sign in with an entitled Microsoft account in **Settings → Accounts** to launch your existing worlds.
- **Persistent Sign-In Keyring:** Install/enable **GNOME Keyring**, **KDE KWallet**, or **KeePassXC Secret Service** for encrypted persistent Microsoft sign-in. Without an active keyring, hikoLauncher operates safely in RAM-only session mode and never writes plaintext refresh tokens to disk. See [`docs/TROUBLESHOOTING.md`](TROUBLESHOOTING.md) for window-manager setup guides.
- **Edition Coexistence:** The separate private `hikoLauncher Local` edition (`org.hikolauncher.Local`, executable `hikoLauncher-local`) uses completely isolated XDG directories and runtime sockets and never overwrites primary `hikoLauncher` data.
