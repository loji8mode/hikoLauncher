# Flatpak Packaging for hikoLauncher (`org.hikolauncher.hikoLauncher`)

## Build Command (Requires `flatpak-builder` + `org.kde.Sdk//6.8`)
```bash
flatpak-builder --user --install --force-clean build-flatpak packaging/flatpak/org.hikolauncher.hikoLauncher.yml
flatpak run org.hikolauncher.hikoLauncher
```

## Least-Privilege Sandbox Policy & Verified Limitations

hikoLauncher intentionally avoids `--filesystem=host` to preserve Flatpak sandboxing. Because of this least-privilege boundary, the following host-integration limitations apply inside Flatpak:

1. **Host Java Installations:** Host `/usr/lib/jvm` runtimes are not visible inside the sandbox unless explicitly granted by the user. Use hikoLauncher's built-in verified **Eclipse Adoptium Temurin** managed Java installer (Settings → Java & Performance), which installs isolated JVMs cleanly inside the sandbox data directory.
2. **ZeroTier Privileged CLI Actions:** Read-only local `zt*` network interface discovery works when `--share=network` is active, but privileged `pkexec zerotier-cli join|leave` elevation is blocked by the Flatpak sandbox. Join or leave ZeroTier networks on the host terminal (`sudo zerotier-cli join <networkId>`) and select the discovered ZeroTier interface inside hikoLauncher.
3. **Persistent Background Hosting (`hikoServerSupervisor`):** Inside Flatpak, child processes belong to the Flatpak instance cgroup and terminate when the Flatpak session exits unless background execution is explicitly authorized via the Freedesktop Background Portal (`org.freedesktop.portal.Background`). For full unrestricted persistent background dedicated-server hosting, prefer the native Arch Linux package or x86_64 AppImage.
4. **Update Ownership:** Inside Flatpak, hikoLauncher detects `/.flatpak-info` (`LauncherInstallMode::Flatpak`) and defers launcher updates to `flatpak update` rather than attempting to replace read-only `/app/bin` executables.
5. **Local Verification Status:** On the development Arch Linux host, `flatpak` is installed while `flatpak-builder` and the KDE 6.8 Flatpak SDK runtime are not installed; therefore, the manifest has been structured and audited for least-privilege permissions, while full `flatpak-builder` bundle execution remains to be run on a machine with `flatpak-builder` + `org.kde.Sdk//6.8`.
