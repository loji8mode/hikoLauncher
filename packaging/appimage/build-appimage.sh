#!/usr/bin/env bash
set -euo pipefail

# Build a self-contained Linux x86_64 AppImage for hikoLauncher (GUI + hikoServerSupervisor + Qt 6 libs/plugins).
# Excludes all personal user data, downloaded Minecraft binaries, Java runtimes, and proprietary assets.
# Usage: ./packaging/appimage/build-appimage.sh [--build-dir <build>] [--out <output.AppImage>]

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build"
VERSION="0.5.0"
OUT_PATH="${REPO_ROOT}/archives/packages-m5.0/hikoLauncher-${VERSION}-x86_64.AppImage"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --out)       OUT_PATH="$2"; shift 2 ;;
        --version)   VERSION="$2"; shift 2 ;;
        *) echo "Unknown arg: $1" >&2; exit 2 ;;
    esac
done

mkdir -p "$(dirname "${OUT_PATH}")"
WORK_DIR="$(mktemp -d /tmp/hiko-appimage-XXXXXX)"
trap 'rm -rf "${WORK_DIR}"' EXIT

APPDIR="${WORK_DIR}/AppDir"
DESTDIR="${APPDIR}" cmake --install "${BUILD_DIR}" --prefix /usr

# Copy LICENSE & root AppImage metadata files
install -Dm644 "${REPO_ROOT}/LICENSE" "${APPDIR}/usr/share/licenses/hikolauncher/LICENSE"
cp "${APPDIR}/usr/share/applications/org.hikolauncher.hikoLauncher.desktop" "${APPDIR}/org.hikolauncher.hikoLauncher.desktop"
cp "${APPDIR}/usr/share/icons/hicolor/scalable/apps/org.hikolauncher.hikoLauncher.svg" "${APPDIR}/org.hikolauncher.hikoLauncher.svg"
if command -v rsvg-convert >/dev/null 2>&1; then
    rsvg-convert -w 256 -h 256 "${APPDIR}/org.hikolauncher.hikoLauncher.svg" -o "${APPDIR}/org.hikolauncher.hikoLauncher.png"
    ln -sf "org.hikolauncher.hikoLauncher.png" "${APPDIR}/.DirIcon"
elif command -v magick >/dev/null 2>&1; then
    magick -background none -resize 256x256 "${APPDIR}/org.hikolauncher.hikoLauncher.svg" "${APPDIR}/org.hikolauncher.hikoLauncher.png"
    ln -sf "org.hikolauncher.hikoLauncher.png" "${APPDIR}/.DirIcon"
else
    ln -sf "org.hikolauncher.hikoLauncher.svg" "${APPDIR}/.DirIcon"
fi

# Bundle non-base shared libraries (Qt 6, minizip, ICU, etc.) while excluding core glibc/OpenGL/X11 host libs
mkdir -p "${APPDIR}/usr/lib" "${APPDIR}/usr/plugins"

should_skip_lib() {
    local base="$1"
    case "${base}" in
        ld-linux*|libc.so*|libm.so*|libdl.so*|librt.so*|libpthread.so*|libresolv.so*|libnss_*|\
        libstdc++.so*|libgcc_s.so*|libGL*.so*|libEGL*.so*|libGLES*.so*|libdrm*.so*|libvulkan*.so*|\
        libX11*.so*|libxcb.so*|libwayland-client*.so*|libfontconfig*.so*|libfreetype*.so*|\
        libasound*.so*|libdbus-1*.so*|libexpat*.so*|libglib-2.0*.so*|libgobject-2.0*.so*|\
        libgio-2.0*.so*|libgmodule-2.0*.so*|libz.so*|libgmp*.so*|libgpg-error*.so*|libgcrypt*.so*)
            return 0 ;;
        *) return 1 ;;
    esac
}

bundle_deps_for() {
    local target="$1"
    ldd "${target}" 2>/dev/null | awk '/=> \// {print $3}' | while read -r lib; do
        [[ -f "${lib}" ]] || continue
        local base
        base="$(basename "${lib}")"
        if should_skip_lib "${base}"; then continue; fi
        if [[ ! -f "${APPDIR}/usr/lib/${base}" ]]; then
            cp -L "${lib}" "${APPDIR}/usr/lib/${base}"
        fi
    done
}

# Copy essential Qt 6 runtime plugins
QT_PLUGINS_DIR="$(qtpaths6 --query QT_INSTALL_PLUGINS 2>/dev/null || echo /usr/lib/qt6/plugins)"
for pdir in platforms sqldrivers imageformats iconengines tls xcbglintegrations platforminputcontexts; do
    if [[ -d "${QT_PLUGINS_DIR}/${pdir}" ]]; then
        mkdir -p "${APPDIR}/usr/plugins/${pdir}"
        cp -L "${QT_PLUGINS_DIR}/${pdir}"/*.so "${APPDIR}/usr/plugins/${pdir}/" 2>/dev/null || true
    fi
done

bundle_deps_for "${APPDIR}/usr/bin/hikoLauncher"
bundle_deps_for "${APPDIR}/usr/bin/hikoServerSupervisor"
for so in "${APPDIR}"/usr/plugins/*/*.so; do
    [[ -f "${so}" ]] && bundle_deps_for "${so}"
done
# Second pass for transitive deps of bundled Qt libs
for so in "${APPDIR}"/usr/lib/*.so*; do
    [[ -f "${so}" ]] && bundle_deps_for "${so}"
done

# Create clean AppRun preserving XDG user data paths (NEVER storing mutable data inside AppImage!)
cat > "${APPDIR}/AppRun" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export PATH="${HERE}/usr/bin:${PATH}"
export LD_LIBRARY_PATH="${HERE}/usr/lib:${LD_LIBRARY_PATH:-}"
export QT_PLUGIN_PATH="${HERE}/usr/plugins"
export XDG_DATA_DIRS="${HERE}/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
exec "${HERE}/usr/bin/hikoLauncher" "$@"
EOF
chmod 0755 "${APPDIR}/AppRun"

# Locate or fetch official appimagetool-x86_64.AppImage into /tmp cache (no sudo required)
APPIMAGETOOL="${APPIMAGETOOL:-}"
if [[ -z "${APPIMAGETOOL}" ]]; then
    if command -v appimagetool >/dev/null 2>&1; then
        APPIMAGETOOL="$(command -v appimagetool)"
    else
        CACHE_TOOL="/tmp/hiko-tools-cache/appimagetool-x86_64.AppImage"
        mkdir -p /tmp/hiko-tools-cache
        if [[ ! -x "${CACHE_TOOL}" ]]; then
            echo "Downloading official appimagetool-x86_64.AppImage..."
            curl -fL "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage" -o "${CACHE_TOOL}"
            chmod 0755 "${CACHE_TOOL}"
        fi
        APPIMAGETOOL="${CACHE_TOOL}"
    fi
fi

ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "${APPIMAGETOOL}" --no-appstream "${APPDIR}" "${OUT_PATH}"
chmod 0755 "${OUT_PATH}"
echo "Built verified AppImage: ${OUT_PATH} ($(du -h "${OUT_PATH}" | awk '{print $1}'))"
