# Linux Compatibility & Cross-Distribution Verification Matrix (`v0.7.0`)

hikoLauncher is a **Linux-first, distribution-independent** native C++20 / Qt 6 Widgets application (`org.hikolauncher.hikoLauncher`). All Linux packaging formats are built from a single canonical source tree (`packaging/`).

---

## 1. Empirically Verified Distributions (`v0.7.0`)

Every row marked **Verified** below was actually compiled from `v0.7.0` source, tested (**`193/193` backend suites + `hiko_gui_test`**), installed via its native package manager, launched graphically (`--benchmark-startup` under `Xvfb` or host desktop), verified for `hikoServerSupervisor` + desktop entry + `hiko-cosmetic-agent.jar`, and uninstalled cleanly (confirming `~/.local/share/hikoLauncher` personal data is untouched).

| Distribution & Release | Baseline (`glibc` / Qt) | Package Format(s) | Build & `ctest` (`193` + GUI) | Install & Uninstall | GUI Startup (`FirstShowTotal` / `VmRSS`) | Universal AppImage (`--appimage-extract-and-run`) | Status & Verification Scope |
|---|---|---|---|---|---|---|---|
| **Arch Linux (x86_64, rolling)** | `glibc 2.41` / Qt `6.12.1` / OpenSSL `4.1.1` | Native `.pkg.tar.zst` (`3.4 MB`), Portable `.tar.gz` (`6.2 MB`), AUR `hikolauncher` & `hikolauncher-bin`, GPG-signed `pacman` repo, AppImage, Flatpak | **PASS** (GCC `16.2.1` Release + ASan+UBSan, Clang `23.1.7` ASan+UBSan, `makepkg check()`) | **Verified** (`makepkg`, isolated `fakeroot pacman -Sy/-Si`, portable, Flatpak user install) | `267 ms` / `69,736 KB` (coexistence smoke); `201–213 ms` warm (host X11 KohikoDE) | **PASS** (`261 ms` / `65,932 KB`) | **Host Verified** (compilation, tests, sanitizers, packaging, interactive KohikoDE X11 desktop; live Microsoft sign-in pending Mojang Game Service API approval) |
| **Debian 12 Bookworm** | `glibc 2.36` / Qt `6.4.2` / OpenSSL `3.0` | Native `hikolauncher_0.7.0-1_debian12_amd64.deb` (`2.9 MB`) + Universal AppImage builder (`33 MB`) | **PASS** (`193/193` + `hiko_gui_test` in KVM VM) | **PASS** (`apt install`, `apt remove`; personal data preserved) | **PASS** (`267 ms` / `51,132 KB`) | **PASS** (`135 ms` / `51,688 KB`) | **Verified in KVM VM (Headless `Xvfb`)** — full interactive 3D GPU Minecraft launch not executed inside headless KVM guest |
| **Ubuntu 24.04 LTS (Noble Numbat)** | `glibc 2.39` / Qt `6.4.2` | Native `hikolauncher_0.7.0-1_ubuntu2404_amd64.deb` (`3.3 MB`) + Universal AppImage | **PASS** (`193/193` + `hiko_gui_test` in KVM VM) | **PASS** (`apt install`, `apt remove`; personal data preserved) | **PASS** (`273 ms` / `54,560 KB`) | **PASS** (`130 ms` / `51,048 KB`) | **Verified in KVM VM (Headless `Xvfb`)** — full interactive 3D GPU Minecraft launch not executed inside headless KVM guest |
| **Fedora Linux 41** | `glibc 2.40` / Qt `6.8` / GCC `14` (hardened RPM flags + `DEFAULT` crypto-policy) | Native `hikolauncher-0.7.0-1.fc41.x86_64.rpm` (`2.7 MB`) + Universal AppImage | **PASS** (`rpmbuild -bb` `%check` `193/193` + `hiko_gui_test` in KVM VM) | **PASS** (`dnf install`, `dnf remove`; personal data preserved) | **PASS** (`257 ms` / `60,640 KB`) | **PASS** (`161 ms` / `52,468 KB`) | **Verified in KVM VM (Headless `Xvfb`)** — full interactive 3D GPU Minecraft launch not executed inside headless KVM guest |
| **openSUSE Leap 15.6** | `glibc 2.38` / Qt `6.6` / GCC `13` (`g++-13`) | Compact stripped `hikolauncher-0.7.0-1.opensuse156.x86_64.rpm` (`2.9 MB`, shrunk from `54 MB` in `v0.6.0`) + Universal AppImage | **PASS** (`rpmbuild -bb` `%check` `193/193` + `hiko_gui_test` under `xvfb-run` in KVM VM) | **PASS** (`zypper install`, `rpm -e`; personal data preserved) | **PASS** (`235 ms` / `52,628 KB`) | **PASS** (`166 ms` / `50,236 KB`) | **Verified in KVM VM (Headless `Xvfb`)** — full interactive 3D GPU Minecraft launch not executed inside headless KVM guest |
| **Flatpak Sandbox (`org.kde.Platform//6.10`)** | Freedesktop `25.08` / KDE `6.10` / OpenJDK `21` extension | `hikoLauncher-0.7.0-x86_64.flatpak` (`3.2 MB`) + Flathub-ready manifest | **PASS** (`193/193` `22.61 s` + `hiko_gui_test` `1.21 s` inside `org.kde.Sdk//6.10`) | **PASS** (`flatpak install --user`, `flatpak run --user`, clean uninstall) | **PASS** (`231 ms` / `71,644 KB` inside sandbox) | N/A | **Verified in Isolated Flatpak Sandbox** — least-privilege permissions (Wayland-first + `fallback-x11`, `dri`, `pulseaudio`, `network`, OpenURI/FileChooser/Secret portals, strictly NO `--filesystem=host`). |

---

## 2. Derived & Additional Distributions (Honest Classification)

The following distributions were **not individually booted in separate VMs** during `v0.7.0` verification and are explicitly classified as **Untested (Expected Compatible via Shared Base / AppImage / Flatpak)**:

- **Linux Mint 22 / Pop!_OS 24.04:** Share Ubuntu 24.04 LTS (`glibc 2.39`) package base → expected compatible with `hikolauncher_0.7.0-1_ubuntu2404_amd64.deb`, Universal AppImage, and Flatpak (**not directly tested**).
- **CachyOS / EndeavourOS / Manjaro:** Arch Linux derivatives → expected compatible with AUR `hikolauncher` / `hikolauncher-bin`, native Arch `.pkg.tar.zst`, Universal AppImage, and Flatpak (**not directly tested**).
- **Nobara / Bazzite / SteamOS (Immutable / Atomic):** Expected compatible via **`hikoLauncher-0.7.0-x86_64.flatpak`** (recommended on immutable systems) or FUSE-free `APPIMAGE_EXTRACT_AND_RUN=1 ./hikoLauncher-0.7.0-x86_64.AppImage`; Nobara also shares Fedora RPM packaging (**not directly tested**).

---

## 3. Universal AppImage Runtime Baseline

`hikoLauncher-0.7.0-x86_64.AppImage` (`33 MB`) is built on **Debian 12 Bookworm** with a strict host-library excludelist:

- **Verified Symbol Ceiling (`objdump -T`):** **`GLIBC_2.34`**, **`GLIBCXX_3.4.21`**
- **Minimum Supported Runtime:** Any x86_64 Linux distribution with `glibc >= 2.34` and `libstdc++ >= GCC 5.1`.
- **Bundled Components:** `hikoLauncher`, `hikoServerSupervisor`, `hiko-cosmetic-agent.jar`, Qt 6.4.2 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network`, `DBus`, `OpenGL`, `WaylandClient`), **both X11 (`xcb`) and Wayland (`wayland`, `wayland-egl`)** Qt platform plugins, `libsecret-1`, `minizip`, `libxml2`, `sqlite3`, `OpenSSL 3`, desktop entry, icon, AppStream metainfo, and GPL-3.0 `LICENSE`.
- **FUSE-Free Execution:** Verified via `APPIMAGE_EXTRACT_AND_RUN=1` across all 5 tested distributions (Arch, Debian 12, Ubuntu 24.04 LTS, Fedora 41, openSUSE Leap 15.6).

---

## 4. Desktop Environment, Keyring & Sandbox Integration

| Capability | Implementation & Verification |
|---|---|
| **X11 & Wayland** | Both `xcb` and `wayland`/`wayland-egl` Qt 6 platform plugins included in AppImage, Flatpak (`--socket=wayland` + `--socket=fallback-x11`), and native packages (`qt6-wayland` dependency). Live X11 verified on KohikoDE; headless `Xvfb` verified across Debian 12, Ubuntu 24.04 LTS, Fedora 41, openSUSE Leap 15.6, and Flatpak. Full interactive desktop sessions on KDE Plasma, GNOME, and XFCE were **not** booted as full GUI VMs and rely on standard Qt 6 / Freedesktop portal APIs. |
| **No-Tray Safety** | `TrayManager` checks `QSystemTrayIcon::isSystemTrayAvailable()`; never hides the only accessible launcher window when a system tray is unavailable. |
| **Credential Storage (`SecretStore`)** | Freedesktop Secret Service (`libsecret-1` — GNOME Keyring / KDE KWallet 6 / KeePassXC) → KDE KWallet D-Bus (`Qt6::DBus`) → explicit in-memory `SessionOnly` fallback (`OPENSSL_cleanse`, zero plaintext disk tokens) with `$XDG_CURRENT_DESKTOP` & Flatpak diagnostics (`docs/TROUBLESHOOTING.md`). |
| **Package-Manager Ownership** | `LauncherUpdateService` automatically detects Flatpak (`/.flatpak-info`) and system `/usr` installs (Arch/DEB/RPM) and disables conflicting in-place binary self-updates; AppImage and Portable builds use Ed25519-signed self-updates. |
| **Gameplay Verification Honesty** | Live entitled Microsoft account Minecraft launching is **pending Mojang Game Service API review approval** for hikoLauncher's registered Entra Client ID (`2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`) and is not claimed complete until approved and verified live. |
