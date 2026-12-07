# Signed Native Arch Linux `pacman` Repository for hikoLauncher

This directory contains the tooling to publish and verify an official GPG-signed `pacman` repository so Arch Linux users can install and update `hikoLauncher` natively via `sudo pacman -S hikolauncher`.

## Maintainer Workflow (Publishing)

1. Build the native Arch package (`hikolauncher-<ver>-1-x86_64.pkg.tar.zst`) cleanly with `makepkg`.
2. Generate and GPG-sign the repository database and package using your release signing key:
   ```bash
   ./packaging/pacman-repo/build-pacman-repo.sh \
       --pkg archives/packages-m5.2/hikolauncher-0.5.2-1-x86_64.pkg.tar.zst \
       --out-dir /path/to/published/repo/x86_64 \
       --gpg-key "<RELEASE_GPG_KEY_FINGERPRINT>"
   ```
3. Host the `x86_64/` directory over HTTPS (e.g., GitHub Releases / static HTTPS mirror) alongside `hikolauncher-signing-key.asc`.
4. Never commit private GPG signing keys to Git.

## End-User Installation (Once Published)

1. Import and locally sign the official hikoLauncher repository GPG key (verify fingerprint on the GitHub Releases page first):
   ```bash
   curl -fsSL https://loji8mode.github.io/hikoLauncher/repo/x86_64/hikolauncher-signing-key.asc -o /tmp/hikolauncher.asc
   sudo pacman-key --add /tmp/hikolauncher.asc
   sudo pacman-key --lsign-key <PUBLISHED_KEY_FINGERPRINT>
   ```
2. Add the signed repository to `/etc/pacman.conf`:
   ```ini
   [hikolauncher]
   SigLevel = Required DatabaseRequired
   Server = https://loji8mode.github.io/hikoLauncher/repo/$arch
   ```
3. Synchronize and install:
   ```bash
   sudo pacman -Syu hikolauncher
   ```
