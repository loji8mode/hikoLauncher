# Installing hikoLauncher (v0.5.1)

hikoLauncher is a native C++20 / Qt 6 Linux Minecraft launcher and local dedicated server manager.

## 1. Arch Linux — AUR (Recommended Once Published)

### Build from Source (`hikolauncher`)
```bash
yay -S hikolauncher
# or: paru -S hikolauncher
```

### Prebuilt Binary (`hikolauncher-bin`)
```bash
yay -S hikolauncher-bin
# or: paru -S hikolauncher-bin
```

> Both AUR package names (`hikolauncher` and `hikolauncher-bin`) have been verified available and their `PKGBUILD` + `.SRCINFO` recipes live under `packaging/aur/`.

## 2. Arch Linux — Signed Native `pacman` Repository (Once Published)

1. Import and verify the official repository GPG signing key:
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
3. Install natively via `pacman`:
   ```bash
   sudo pacman -Syu hikolauncher
   ```

## 3. Arch Linux — Local `.pkg.tar.zst` Package

Download `hikolauncher-0.5.1-1-x86_64.pkg.tar.zst` and `SHA256SUMS.txt` from GitHub Releases, verify its SHA-256 checksum, and install:
```bash
sha256sum -c SHA256SUMS.txt --ignore-missing
sudo pacman -U hikolauncher-0.5.1-1-x86_64.pkg.tar.zst
```

## 4. Portable Linux AppImage (All x86_64 Distros)

Download `hikoLauncher-0.5.1-x86_64.AppImage`, verify its SHA-256 checksum, mark executable, and run:
```bash
chmod +x hikoLauncher-0.5.1-x86_64.AppImage
./hikoLauncher-0.5.1-x86_64.AppImage
```
If your system does not have FUSE2 installed:
```bash
APPIMAGE_EXTRACT_AND_RUN=1 ./hikoLauncher-0.5.1-x86_64.AppImage
```
All user data stays cleanly inside `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`), never inside the AppImage.

## 5. Building from Source

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

## Data Directory & Upgrade Continuity

- **Fresh installations (`v0.5.1+`):** Use standard XDG `$XDG_DATA_HOME/hikoLauncher` (`~/.local/share/hikoLauncher`) and `$XDG_CONFIG_HOME/hikoLauncher`.
- **Pre-release upgrades (`v0.2.x`–`v0.5.0`):** If `~/.local/share/hikoLauncher-dev/database/hiko.sqlite` already exists and `~/.local/share/hikoLauncher` does not yet exist, hikoLauncher continues using `~/.local/share/hikoLauncher-dev` non-destructively so existing profiles, accounts, skins, and servers remain intact. To move to `~/.local/share/hikoLauncher`, create a full backup in **Settings → Backups** and restore it into a fresh profile root or pass `--data-dir`.
- **Flatpak:** Manifest (`packaging/flatpak/org.hikolauncher.hikoLauncher.yml`) is prepared with least-privilege portals and verified `minizip-ng 4.0.7` checksum; local Flatpak builds require `flatpak-builder` (CI/Flathub-ready).
