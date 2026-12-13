#!/usr/bin/env bash
set -euo pipefail

# Build a native Debian/Ubuntu/Linux Mint .deb package from a CMake build directory.
# Uses dpkg-deb when available, or standard POSIX `ar` + `tar` + `xz` so .deb packages
# can be assembled cleanly and verified with dpkg-deb / dpkg inside Debian/Ubuntu VMs.
# Never modifies personal Minecraft data during install, upgrade, or removal (§16).

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build"
VERSION="0.6.0"
RELEASE="1"
ARCH="amd64"
DISTRO_TAG="debian-ubuntu"
OUT_PATH="${REPO_ROOT}/archives/packages-m6.0/hikolauncher_${VERSION}-${RELEASE}_${ARCH}.deb"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --out)       OUT_PATH="$2"; shift 2 ;;
        --version)   VERSION="$2"; shift 2 ;;
        --distro)    DISTRO_TAG="$2"; shift 2 ;;
        *) echo "Unknown arg: $1" >&2; exit 2 ;;
    esac
done

mkdir -p "$(dirname "${OUT_PATH}")"
WORK="$(mktemp -d /tmp/hiko-deb-XXXXXX)"
trap 'rm -rf "${WORK}"' EXIT

STAGE="${WORK}/stage"
mkdir -p "${STAGE}/DEBIAN"
DESTDIR="${STAGE}" cmake --install "${BUILD_DIR}" --prefix /usr
install -Dm644 "${REPO_ROOT}/LICENSE" "${STAGE}/usr/share/doc/hikolauncher/copyright"

if command -v strip >/dev/null 2>&1; then
    strip --strip-unneeded "${STAGE}/usr/bin/hikoLauncher" "${STAGE}/usr/bin/hikoServerSupervisor" || true
fi

INSTALLED_KB="$(du -sk "${STAGE}/usr" | awk '{print $1}')"

cat > "${STAGE}/DEBIAN/control" <<EOF
Package: hikolauncher
Version: ${VERSION}-${RELEASE}
Section: games
Priority: optional
Architecture: ${ARCH}
Maintainer: hikoLauncher Maintainers <https://github.com/loji8mode/hikoLauncher>
Installed-Size: ${INSTALLED_KB}
Depends: libc6 (>= 2.35), libstdc++6 (>= 11), libqt6core6 | libqt6core6t64, libqt6gui6 | libqt6gui6t64, libqt6widgets6 | libqt6widgets6t64, libqt6svg6, libqt6sql6 | libqt6sql6t64, libqt6sql6-sqlite, libqt6network6 | libqt6network6t64, libqt6dbus6 | libqt6dbus6t64, libsecret-1-0, libxml2 | libxml2-16, libminizip1 | libminizip1t64, libssl3 | libssl3t64, zlib1g, xdg-utils, ca-certificates
Recommends: qt6-wayland, gamemode, mangohud
Homepage: https://github.com/loji8mode/hikoLauncher
Description: Lightweight native C++20/Qt6 Linux Minecraft launcher
 Native Linux-first Minecraft launcher with unified profile management,
 Fabric/Forge/NeoForge mod loader integration, Modrinth browsing,
 deterministic dependency resolution, Microsoft OAuth 2.0 + PKCE,
 encrypted ZeroTier cosmetic skin sync, verified backups, and headless
 background server supervision.
EOF

cat > "${STAGE}/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q /usr/share/icons/hicolor || true
fi
exit 0
EOF
chmod 0755 "${STAGE}/DEBIAN/postinst"

cat > "${STAGE}/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
# Never removes or alters personal Minecraft data under ~/.local/share/hikoLauncher
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q /usr/share/icons/hicolor || true
fi
exit 0
EOF
chmod 0755 "${STAGE}/DEBIAN/postrm"

if command -v dpkg-deb >/dev/null 2>&1; then
    dpkg-deb --root-owner-group --build "${STAGE}" "${OUT_PATH}"
else
    # Standard Debian binary archive format: debian-binary + control.tar.xz + data.tar.xz
    printf '2.0\n' > "${WORK}/debian-binary"
    (cd "${STAGE}/DEBIAN" && tar --owner=0 --group=0 -cJf "${WORK}/control.tar.xz" .)
    (cd "${STAGE}" && tar --owner=0 --group=0 -cJf "${WORK}/data.tar.xz" usr)
    rm -f "${OUT_PATH}"
    ar rcs "${OUT_PATH}" "${WORK}/debian-binary" "${WORK}/control.tar.xz" "${WORK}/data.tar.xz"
fi

echo "Built DEB (${DISTRO_TAG}): ${OUT_PATH} ($(du -h "${OUT_PATH}" | cut -f1))"
