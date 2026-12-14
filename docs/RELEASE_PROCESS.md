# hikoLauncher Release, Maintenance & Reproducible Build Process (`v0.7.0`)

## 1. Supported-Version Policy

- Only the **latest stable minor release** (`0.7.x`) receives security fixes, dependency updates, and packaging maintenance.
- Minimum supported Linux runtime baseline for universal AppImage builds: **`x86_64`, `glibc >= 2.34`, `libstdc++ >= GLIBCXX_3.4.21`** (built on Debian 12 Bookworm).
- Supported native Linux package targets: Arch Linux (`.pkg.tar.zst` / AUR / custom `pacman` repo), Debian 12+, Ubuntu 24.04 LTS+, Fedora 41+, openSUSE Leap 15.6+, and Flatpak (`org.kde.Platform//6.10`).

---

## 2. Reproducible Clean-Source Build

```bash
tar -xzf hikoLauncher-0.7.0-src.tar.gz
cd hikoLauncher-0.7.0
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
HIKO_OFFLINE_ONLY=1 xvfb-run -a ctest --test-dir build --output-on-failure
```

Required build dependencies: C++20 compiler (`GCC >= 12` or `Clang >= 16`), `cmake >= 3.21`, `ninja`, `pkg-config`, `Qt 6` (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network`, `Test`, optional `DBus`), `OpenSSL >= 3.0`, `zlib`, `minizip` / `minizip-ng`, `libxml2`, `libsecret-1`, and `JDK >= 17` (`javac`/`jar` for `hiko-cosmetic-agent.jar`).

---

## 3. Maintainer Production Signing Key Workflow (Offline Ed25519)

Private Ed25519 release signing keys must **never** be committed to Git, stored in CI secrets for automated push builds, or bundled in release archives.

1. Generate an offline Ed25519 signing keypair on an air-gapped or hardware-backed maintainer machine:
   ```bash
   openssl genpkey -algorithm ED25519 -out hiko-release-ed25519-private.pem
   chmod 0600 hiko-release-ed25519-private.pem
   openssl pkey -in hiko-release-ed25519-private.pem -pubout -out hiko-release-ed25519-public.pem
   ```
2. Store `hiko-release-ed25519-private.pem` strictly offline (encrypted hardware token / offline vault).
3. Embed ONLY the public key PEM (`hiko-release-ed25519-public.pem`) into `LauncherUpdateService::configuredProductionPublicKeyPem()` prior to tagging a public production release.
4. For each release, build all artifacts, generate `SHA256SUMS.txt`, construct the JSON manifest (`version`, `channel`, `os`, `arch`, `artifactUrl`, `sha256`, `sizeBytes`, `minSupervisorProtocol`), and sign the canonical payload offline:
   ```bash
   openssl pkeyutl -sign -inkey hiko-release-ed25519-private.pem -rawin -in manifest.json | base64 -w0 > manifest.sig.b64
   ```
5. Verify the signature locally against the embedded public key before publishing any release or update manifest.

---

## 4. Release Authorization Checklist

- [ ] CI workflow (`.github/workflows/ci.yml`) green across Release build, `ctest` (backend + GUI), Clang ASan+UBSan, and Gitleaks (`0` leaks).
- [ ] Local GCC ASan+UBSan and Clang ASan+UBSan both green (`halt_on_error=1`).
- [ ] All 13 distribution artifacts generated and verified (`SHA256SUMS.txt`).
- [ ] Universal AppImage verified on Debian 12 baseline (`GLIBC_2.34`) and tested with `--appimage-extract-and-run` across target distributions.
- [ ] Maintainer explicitly invokes `.github/workflows/release.yml` (`workflow_dispatch`) and reviews draft release before public publication.
- [ ] AUR (`hikolauncher`, `hikolauncher-bin`), custom `pacman` repo, Flathub PR, and website Downloads page published only after maintainer approval.
