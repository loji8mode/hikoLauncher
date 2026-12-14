# Flatpak Packaging for hikoLauncher (`org.hikolauncher.hikoLauncher`)

## Build Command (Requires `flatpak-builder` or `org.flatpak.Builder` + `org.kde.Sdk//6.10`)
```bash
flatpak-builder --user --install --force-clean build-flatpak packaging/flatpak/org.hikolauncher.hikoLauncher.yml
flatpak run org.hikolauncher.hikoLauncher
```

## Least-Privilege Sandbox Policy & Verified Limitations

hikoLauncher intentionally avoids `--filesystem=host` to preserve Flatpak sandboxing. Because of this least-privilege boundary, the following host-integration limitations apply inside Flatpak:

1. **Host Java Installations:** Host `/usr/lib/jvm` runtimes are not visible inside the sandbox unless explicitly granted by the user. The manifest bundles `org.freedesktop.Sdk.Extension.openjdk21` (`/app/jre`) and hikoLauncher's built-in **Eclipse Adoptium Temurin** managed Java installer installs isolated JVMs cleanly inside the sandbox data directory.
2. **ZeroTier Privileged CLI Actions:** Read-only local `zt*` network interface discovery works when `--share=network` is active, but privileged `pkexec zerotier-cli join|leave` elevation is blocked by the Flatpak sandbox. Join or leave ZeroTier networks on the host terminal (`sudo zerotier-cli join <networkId>`) and select the discovered ZeroTier interface inside hikoLauncher.
3. **Persistent Background Hosting (`hikoServerSupervisor`):** Inside Flatpak, child processes belong to the Flatpak instance cgroup and terminate when the Flatpak session exits unless background execution is explicitly authorized via the Freedesktop Background Portal (`org.freedesktop.portal.Background`). For full unrestricted persistent background dedicated-server hosting, prefer the native distribution package or x86_64 AppImage.
4. **Update Ownership:** Inside Flatpak, hikoLauncher detects `/.flatpak-info` (`LauncherInstallMode::Flatpak`) and defers launcher updates to `flatpak update` rather than attempting to replace read-only `/app/bin` executables.
5. **Verification Status (`v0.7.0`):** Built, tested (`193/193` backend suites + `hiko_gui_test` inside `org.kde.Sdk//6.10`), bundled (`hikoLauncher-0.7.0-x86_64.flatpak`), installed via `flatpak install --user`, and GUI-verified under `xvfb-run` in an isolated Flatpak user directory. Manifest is Flathub-ready (submission pending maintainer authorization).
