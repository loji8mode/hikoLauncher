# Linux Compatibility & Verification Matrix (v0.5.1)

hikoLauncher is engineered specifically for native Linux desktop environments using C++20 and Qt 6 Widgets.

## Distribution Verification Matrix

| Target / Environment | Status | Notes |
|---|---|---|
| **Arch Linux (x86_64)** | **Live-Verified on Host** | Native `makepkg` (`hikolauncher-0.5.1-1-x86_64.pkg.tar.zst`), AUR `hikolauncher-bin`, GPG-signed `pacman` repo (`fakeroot pacman -Sy/-Sddw`), 46 MB AppImage (`APPIMAGE_EXTRACT_AND_RUN=1`), 177/177 tests under GCC 16.2.1 & Clang 23.1.5 ASan+UBSan. |
| **KohikoDE / X11 (`SIGCHLD=SIG_IGN`)** | **Live-Verified on Host** | `ProcessSignalGuard::normalizeSigchldForChildProcesses()` restores `SIG_DFL` and unblocks `SIGCHLD`; direct `.desktop` file manager launching preserves `DISPLAY`/`XAUTHORITY`. |
| **Wayland (Qt 6 Wayland)** | **Supported (Qt 6 Native)** | Standard Qt 6 `wayland` platform plugin bundled in AppImage & system Qt 6; XWayland fallback supported for Minecraft LWJGL. |
| **Ubuntu 24.04 LTS / Debian** | **CI-Prepared (Not Container-Tested on Host)** | GitHub Actions workflow `.github/workflows/ci-release.yml` builds and runs `ctest` on `ubuntu-24.04`. Host lacks `docker`/`podman` so cross-distro container runs were not executed locally. |
| **Fedora / openSUSE** | **AppImage Portable / Source-Ready** | Use the self-contained 46 MB x86_64 AppImage (bundles Qt 6, OpenSSL, minizip, libxml2; restores pre-AppImage `LD_LIBRARY_PATH` for Java and browsers) or build from source. |
| **Flatpak (`org.kde.Platform//6.8`)** | **Manifest Prepared (Not Built Locally)** | `packaging/flatpak/org.hikolauncher.hikoLauncher.yml` uses least-privilege portals and verified `minizip-ng 4.0.7` SHA-256; `flatpak-builder` is not installed on this host. |

## Measured Startup & Memory Benchmarks (v0.5.1 vs v0.5.0)

Measured in a completely clean isolated `HOME` / `XDG_*` environment on Xvfb (`1280×800`, under `SIGCHLD=SIG_IGN`):

| Metric | v0.5.0 Baseline | v0.5.1 Clean Install |
|---|---|---|
| `AppState` init (cold / warm) | — / — | `11 ms` / `5 ms` |
| `MainWindow` construct (cold / warm) | `94 ms` | `95 ms` / **`90 ms`** |
| `FirstShowTotal` (cold / warm) | `213 ms` | `213 ms` / **`201 ms`** |
| Idle GUI `VmRSS` | `68.9 MiB` | `69.2 MiB` (`70,908 KB`) |
| `hikoServerSupervisor` idle `VmRSS` | ~25 MiB | **`25.14 MiB`** (`25,748 KB`) |
| `hikoServerSupervisor` GUI/X11 deps | 0 | **0** (`ldd` verified) |
| AppImage `FirstShowTotal` / `VmRSS` | — | `248 ms` / `69.1 MiB` (`46 MB` stripped AppImage) |

## Child Process Isolation (AppImage)

`AppRun` preserves `HIKO_ORIG_LD_LIBRARY_PATH` and `HIKO_ORIG_QT_PLUGIN_PATH`, and `ProcessSignalGuard::cleanChildEnvironment()` restores them before launching Minecraft, dedicated servers, or file managers/browsers so bundled AppImage libraries never interfere with system Java or desktop apps.
