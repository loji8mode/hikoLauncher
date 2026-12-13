# Linux Compatibility & Cross-Distribution Verification Matrix (`v0.6.0`)

hikoLauncher is a **Linux-first, distribution-independent** native C++20 / Qt 6 Widgets application. All nine Linux packaging formats are built from a single canonical source tree (`packaging/`).

---

## 1. Empirically Verified Distributions (`v0.6.0`)

Every row marked **Verified** below was actually compiled, tested (`189/189` backend suites + `hiko_gui_test`), installed via its native package manager, launched graphically under `Xvfb` (`--benchmark-startup`), verified for `hikoServerSupervisor` + desktop entry + `hiko-cosmetic-agent.jar`, and uninstalled cleanly (confirming `~/.local/share/hikoLauncher` personal data is untouched).

| Distribution & Release | Baseline (`glibc` / Qt) | Package Format(s) | Build & `ctest` (`189` + GUI) | Install & Uninstall | GUI Startup (`FirstShowTotal` / `VmRSS`) | Universal AppImage (`--appimage-extract-and-run`) | Status & Limitations |
|---|---|---|---|---|---|---|---|
| **Arch Linux (x86_64, rolling)** | `glibc 2.41` / Qt `6.12.1` / OpenSSL `4.1.1` | Native `.pkg.tar.zst`, Portable `.tar.gz`, AUR `hikolauncher` & `hikolauncher-bin`, AppImage, Flatpak | **PASS** (GCC `16.2.1` Release + ASan+UBSan, Clang `23.1.7` ASan+UBSan) | **Verified** (`makepkg`, portable, Flatpak user install) | `~201–213 ms` / `~69 MiB` (live desktop + X11 KohikoDE) | **PASS** (`446 ms` / `73,180 KB`) | **Fully Verified** (host live desktop + live MC `26.4`/`26.3`/`1.21.4` + live servers + Mojang/Modrinth downloads) |
| **Debian 12 Bookworm** | `glibc 2.36` / Qt `6.4.2` / OpenSSL `3.0.22` | Native `hikolauncher_0.6.0-1_debian12_amd64.deb` (`2.9 MB`) + Universal AppImage builder (`33 MB`) | **PASS** (`189/189` + `hiko_gui_test` in KVM VM) | **PASS** (`apt install`, `--reinstall` upgrade, `apt remove`; personal data preserved) | **PASS** (`348 ms` / `51,084 KB`) | **PASS** (`160 ms` / `51,364 KB`) | **Verified in KVM VM (Headless Xvfb)** — Java 17 discovered (`/usr/lib/jvm`); full 3D GPU Minecraft launch not executed inside headless KVM guest |
| **Ubuntu 24.04.5 LTS (Noble Numbat)** | `glibc 2.39` / Qt `6.4.2` | Native `hikolauncher_0.6.0-1_ubuntu2404_amd64.deb` (`3.3 MB`) + Universal AppImage | **PASS** (`189/189` + `hiko_gui_test` in KVM VM) | **PASS** (`apt install`, `apt remove`; personal data preserved) | **PASS** (`157 ms` / `54,412 KB`) | **PASS** (FUSE-free extract-and-run verified) | **Verified in KVM VM (Headless Xvfb)** — Java 21 discovered; full 3D GPU Minecraft launch not executed inside headless KVM guest |
| **Fedora Linux 41** | `glibc 2.40` / Qt `6.8` / GCC `14.3.1` (hardened RPM flags + `DEFAULT` crypto-policy) | Native `hikolauncher-0.6.0-1.fc41.x86_64.rpm` (`2.7 MB`) + Universal AppImage | **PASS** (`rpmbuild -bb` `%check` `189/189` + `hiko_gui_test` in KVM VM) | **PASS** (`dnf install`, `dnf remove`; personal data preserved) | **PASS** (`269 ms` / `60,184 KB`) | **PASS** (`155 ms` / `49,732 KB`) | **Verified in KVM VM (Headless Xvfb)** — Java 21 discovered; RFC 8017 PKCS#1 v1.5 fallback passes under Fedora `rh-allow-sha1-signatures = no`; 3D GPU MC launch not executed inside headless KVM guest |
| **openSUSE Leap 15.6** | `glibc 2.38` / Qt `6.6` / GCC `13` (`g++-13`) | Native `hikolauncher-0.6.0-1.opensuse156.x86_64.rpm` + Universal AppImage | **PASS** (`rpmbuild -bb` `%check` `189/189` + `hiko_gui_test` in KVM VM) | **PASS** (`zypper install`, `rpm -e`; personal data preserved) | **PASS** (`137 ms` / `50,416 KB`) | **PASS** (`312 ms` / `46,852 KB`) | **Verified in KVM VM (Headless Xvfb)** — Java 21 discovered; 3D GPU MC launch not executed inside headless KVM guest |
| **Flatpak Sandbox (`org.kde.Platform//6.10`)** | Freedesktop `25.08` / KDE `6.10` / OpenJDK `21` extension | `hikoLauncher-0.6.0-x86_64.flatpak` (`3.0 MB`) | **PASS** (`189/189` + `hiko_gui_test` inside Flatpak SDK) | **PASS** (`flatpak install --user`, `flatpak run --user`, clean uninstall) | **PASS** (`290 ms` / `71,420 KB` inside sandbox) | N/A | **Verified in Isolated Flatpak Sandbox** — least-privilege permissions (Wayland-first + `fallback-x11`, `dri`, `pulseaudio`, `network`, OpenURI/FileChooser/Secret portals, strictly NO `--filesystem=host`). See §4 for documented sandbox boundaries. |

---

## 2. Derived & Additional Distributions (Honest Classification)

The following distributions were **not individually booted in VMs** during v0.6.0 verification and are explicitly classified as **Untested (Expected Compatible via Shared Base / AppImage / Flatpak)**:

- **Linux Mint 22 / Pop!_OS 24.04:** Share Ubuntu 24.04 LTS (`glibc 2.39`) package base → expected compatible with `hikolauncher_0.6.0-1_ubuntu2404_amd64.deb`, Universal AppImage, and Flatpak (**not directly tested**).
- **CachyOS / EndeavourOS / Manjaro:** Arch Linux derivatives → expected compatible with AUR `hikolauncher` / `hikolauncher-bin`, native Arch `.pkg.tar.zst`, Universal AppImage, and Flatpak (**not directly tested**).
- **Nobara / Bazzite / SteamOS (Immutable / Atomic):** Expected compatible via **`hikoLauncher-0.6.0-x86_64.flatpak`** (or FUSE-free `hikoLauncher-0.6.0-x86_64.AppImage --appimage-extract-and-run`); Nobara also shares Fedora RPM packaging (**not directly tested**).

---

## 3. Universal AppImage Runtime Baseline (§15)

`hikoLauncher-0.6.0-x86_64.AppImage` (`33 MB`) is built on **Debian 12 Bookworm** (NOT Arch Linux) with a strict AppImage host-library excludelist:

- **Verified Symbol Ceiling (`objdump -T`):** **`GLIBC_2.34`**, **`GLIBCXX_3.4.21`**
- **Minimum Supported Runtime:** Any x86_64 Linux distribution with `glibc >= 2.34` and `libstdc++ >= GCC 5.1` (Debian 12+, Ubuntu 22.04+, Fedora 36+, openSUSE Leap 15.6+, Arch Linux).
- **Bundled Components:** `hikoLauncher`, `hikoServerSupervisor`, `hiko-cosmetic-agent.jar`, Qt 6.4.2 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network`, `DBus`, `OpenGL`, `WaylandClient`), **both X11 (`xcb`) and Wayland (`wayland`, `wayland-egl`)** Qt platform plugins, `libsecret-1`, `minizip`, `libxml2`, `sqlite3`, `OpenSSL 3`, desktop entry, icon, AppStream metainfo, and GPL-3.0 `LICENSE`.
- **FUSE-Free Execution:** Verified via `--appimage-extract-and-run` across all 5 tested distributions (Arch, Debian 12, Ubuntu 24.04 LTS, Fedora 41, openSUSE Leap 15.6).
- **Child Process Isolation (`AppRun` + `ProcessSignalGuard`):** `AppRun` preserves `HIKO_ORIG_LD_LIBRARY_PATH` and `HIKO_ORIG_QT_PLUGIN_PATH`, and `ProcessSignalGuard::cleanChildEnvironment()` restores them before launching Minecraft, Java runtimes, dedicated servers, browsers, or file managers so bundled AppImage libraries never interfere with host tools.

---

## 4. Desktop Environment & Sandbox Integration (§13, §17)

| Capability | Implementation & Verification |
|---|---|
| **X11 & Wayland** | Both `xcb` and `wayland`/`wayland-egl` Qt 6 platform plugins included in AppImage, Flatpak (`--socket=wayland` + `--socket=fallback-x11`), and native packages (`qt6-wayland` dependency). Live X11 desktop verified on KohikoDE; Xvfb verified across Debian 12, Ubuntu 24.04 LTS, Fedora 41, openSUSE Leap 15.6, and Flatpak. Full live interactive desktop sessions on KDE Plasma, GNOME, and XFCE were **not** booted as full GUI VMs and rely on standard Qt 6 / Freedesktop portal APIs. |
| **No-Tray Safety** | `TrayManager` checks `QSystemTrayIcon::isSystemTrayAvailable()`; never hides the only accessible launcher window when a system tray is unavailable (e.g., stock GNOME without AppIndicator extension). |
| **Browser & File Manager (`DirectoryOpener`)** | Flatpak sandbox uses `xdg-open` (portal-first); native Linux uses `xdg-open` with neutral DE fallbacks (`dolphin`, `nautilus`, `thunar`, `nemo`, `pcmanfm`, `caja`). `openExternalUrl()` enforces a strict `http`/`https` scheme allowlist and strips AppImage library paths. |
| **Credential Storage (`SecretStore`)** | Freedesktop Secret Service (`libsecret-1`, GNOME Keyring / KeePassXC) → KDE KWallet (`Qt6::DBus`) → explicit in-memory `SessionOnly` fallback (zero plaintext disk storage). |
| **Package-Manager Ownership** | `LauncherUpdateService` automatically detects Flatpak (`/.flatpak-info`) and system `/usr` installs (Arch/DEB/RPM) and disables conflicting in-place binary self-updates. |
| **Flatpak Sandbox Limitations (§17)** | Least-privilege manifest (`org.hikolauncher.hikoLauncher.yml`) grants zero `--filesystem=host`. Consequently: (1) Managed Java runtimes download inside the app data dir alongside bundled `/app/jre` (`openjdk21//25.08`), while arbitrary host `/usr/lib/jvm` paths are isolated; (2) Backup/skin/mod import/export outside sandbox storage relies on `xdg-desktop-portal` FileChooser; (3) Local `zerotier-cli` host daemon access is unavailable inside the strict sandbox unless ZeroTier is configured on the host network stack; (4) Detached background `hikoServerSupervisor` lifecycle is subject to Flatpak session teardown when the sandbox instance exits. |
