# Release Signing, Checksums & Publishing Workflow

## 1. Release Artifact Checksums (`SHA256SUMS.txt`)

Every public release includes a `SHA256SUMS.txt` covering:
- `hikoLauncher-<ver>-x86_64.AppImage`
- `hikoLauncher-<ver>-linux-x86_64.tar.gz`
- `hikolauncher-<ver>-1-x86_64.pkg.tar.zst`
- `hikolauncher-bin-<ver>-1-x86_64.pkg.tar.zst`

Verify downloaded artifacts before running or installing:
```bash
sha256sum -c SHA256SUMS.txt --ignore-missing
```

## 2. Automatic Updater Ed25519 Manifest Signing

hikoLauncher's built-in updater (`LauncherUpdateService`) verifies release manifests using **Ed25519** (`EVP_PKEY_ED25519` via OpenSSL 3/4):
- Private signing keys are kept offline by the maintainer and **never** committed to Git.
- Manifests enforce strict SemVer 2.0.0 validation, HTTPS-only public download URLs, exact SHA-256 verification before archive extraction, and atomic binary + SQLite DB rollback on failure.
- System-package-managed (`pacman`/AUR) and Flatpak installations automatically disable self-replacement and defer updates to the host package manager.

## 3. Signed Arch Linux `pacman` Repository

Generate and GPG-sign the native `pacman` repository using an offline maintainer GPG key:
```bash
./packaging/pacman-repo/build-pacman-repo.sh \
    --pkg archives/packages-m5.1/hikolauncher-0.5.1-1-x86_64.pkg.tar.zst \
    --out-dir /path/to/repo/x86_64 \
    --gpg-key "<MAINTAINER_GPG_FINGERPRINT>"
```
Both package signatures (`.pkg.tar.zst.sig`) and database signatures (`hikolauncher.db.sig`, `hikolauncher.files.sig`) are generated and verified with `SigLevel = Required DatabaseRequired`.

## 4. Exact Public Release Checklist (Manual Maintainer Action)

Nothing is published automatically during local verification. To publish `v0.5.1`:
1. Push commits and tag `v0.5.1` to GitHub (`git push origin main && git tag -a v0.5.1 -m "hikoLauncher v0.5.1" && git push origin v0.5.1`).
2. Refresh `packaging/aur/hikolauncher/PKGBUILD` SHA-256 against the published GitHub tag tarball (`updpkgsums && makepkg --printsrcinfo > .SRCINFO`).
3. Create the GitHub Release for `v0.5.1` attaching the verified artifacts and `SHA256SUMS.txt`.
4. Push `packaging/aur/hikolauncher/` and `packaging/aur/hikolauncher-bin/` to AUR.
5. Sign the `pacman` repo with your production GPG key and publish the `gh-pages` website update from your local `gh-pages` checkout (`~/hikoLauncher-website`).
