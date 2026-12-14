#!/usr/bin/env bash
set -euo pipefail

# Build a self-contained Linux x86_64 AppImage for hikoLauncher (GUI + hikoServerSupervisor + Qt 6 libs/plugins).
# Excludes all personal user data, downloaded Minecraft binaries, Java runtimes, and proprietary assets.
# Usage: ./packaging/appimage/build-appimage.sh [--build-dir <build>] [--out <output.AppImage>]

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build"
VERSION="0.7.0"
OUT_PATH="${REPO_ROOT}/archives/packages-m7.0/hikoLauncher-${VERSION}-x86_64.AppImage"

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
if command -v strip >/dev/null 2>&1; then
    strip --strip-unneeded "${APPDIR}/usr/bin/hikoLauncher" "${APPDIR}/usr/bin/hikoServerSupervisor" || true
fi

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
        libstdc++.so*|libgcc_s.so*|libgomp.so*|libGL*.so*|libOpenGL.so*|libEGL*.so*|libGLES*.so*|\
        libdrm*.so*|libvulkan*.so*|libgbm*.so*|libX11*.so*|libXau*.so*|libXdmcp*.so*|libICE*.so*|libSM*.so*|\
        libxcb.so*|libwayland-client*.so*|libwayland-egl*.so*|libwayland-cursor*.so*|\
        libfontconfig*.so*|libfreetype*.so*|libharfbuzz*.so*|libgraphite2*.so*|\
        libasound*.so*|libdbus-1*.so*|libexpat*.so*|libglib-2.0*.so*|libgobject-2.0*.so*|\
        libgio-2.0*.so*|libgmodule-2.0*.so*|libpcre2-8.so*|libffi*.so*|libmount*.so*|libblkid*.so*|\
        libuuid*.so*|libselinux*.so*|libsystemd*.so*|libcap*.so*|libudev*.so*|libgudev*.so*|\
        libz.so*|liblzma*.so*|liblz4*.so*|libzstd*.so*|libbz2*.so*|\
        libgmp*.so*|libgpg-error*.so*|libgcrypt*.so*|\
        libgssapi_krb5*.so*|libkrb5*.so*|libk5crypto*.so*|libcom_err*.so*|libkeyutils*.so*|\
        libinput*.so*|libevdev*.so*|libwacom*.so*|libmtdev*.so*)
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

# Copy essential Qt 6 runtime plugins (BOTH X11 and Wayland!)
QT_PLUGINS_DIR="$(qtpaths6 --query QT_INSTALL_PLUGINS 2>/dev/null \
    || /usr/lib/qt6/bin/qtpaths --query QT_INSTALL_PLUGINS 2>/dev/null \
    || /usr/lib64/qt6/bin/qtpaths --query QT_INSTALL_PLUGINS 2>/dev/null \
    || true)"
if [[ -z "${QT_PLUGINS_DIR}" || ! -d "${QT_PLUGINS_DIR}" ]]; then
    for cand in /usr/lib/x86_64-linux-gnu/qt6/plugins /usr/lib64/qt6/plugins /usr/lib/qt6/plugins; do
        if [[ -d "${cand}" ]]; then QT_PLUGINS_DIR="${cand}"; break; fi
    done
fi
echo "Bundling Qt 6 plugins from: ${QT_PLUGINS_DIR}"
for pdir in platforms sqldrivers imageformats iconengines tls xcbglintegrations platforminputcontexts \
            wayland-shell-integration wayland-decoration-client wayland-graphics-integration-client; do
    if [[ -d "${QT_PLUGINS_DIR}/${pdir}" ]]; then
        mkdir -p "${APPDIR}/usr/plugins/${pdir}"
        cp -L "${QT_PLUGINS_DIR}/${pdir}"/*.so "${APPDIR}/usr/plugins/${pdir}/" 2>/dev/null || true
    fi
done

# Audit and report maximum required glibc / libstdc++ symbol versions (§15)
if command -v objdump >/dev/null 2>&1; then
    MAX_GLIBC="$(objdump -T "${APPDIR}/usr/bin/hikoLauncher" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sort -Vu | tail -n 1 || true)"
    MAX_GLIBCXX="$(objdump -T "${APPDIR}/usr/bin/hikoLauncher" | grep -oE 'GLIBCXX_[0-9]+\.[0-9]+(\.[0-9]+)?' | sort -Vu | tail -n 1 || true)"
    echo "AppImage baseline symbol ceiling: ${MAX_GLIBC:-unknown}, ${MAX_GLIBCXX:-unknown}"
fi

bundle_deps_for "${APPDIR}/usr/bin/hikoLauncher"
bundle_deps_for "${APPDIR}/usr/bin/hikoServerSupervisor"
for so in "${APPDIR}"/usr/plugins/*/*.so; do
    [[ -f "${so}" ]] && bundle_deps_for "${so}"
done
# Second pass for transitive deps of bundled Qt libs
for so in "${APPDIR}"/usr/lib/*.so*; do
    [[ -f "${so}" ]] && bundle_deps_for "${so}"
done

# Create clean AppRun preserving XDG user data paths and original library env for child processes (HIKO-SEC-016)
cat > "${APPDIR}/AppRun" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export HIKO_ORIG_LD_LIBRARY_PATH="${LD_LIBRARY_PATH:-}"
export HIKO_ORIG_LD_LIBRARY_PATH_SET="${LD_LIBRARY_PATH+1}"
export HIKO_ORIG_QT_PLUGIN_PATH="${QT_PLUGIN_PATH:-}"
export HIKO_ORIG_QT_PLUGIN_PATH_SET="${QT_PLUGIN_PATH+1}"
export PATH="${HERE}/usr/bin:${PATH}"
export LD_LIBRARY_PATH="${HERE}/usr/lib:${LD_LIBRARY_PATH:-}"
export QT_PLUGIN_PATH="${HERE}/usr/plugins"
export XDG_DATA_DIRS="${HERE}/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
exec "${HERE}/usr/bin/hikoLauncher" "$@"
EOF
chmod 0755 "${APPDIR}/AppRun"

# Locate or fetch pinned official appimagetool 1.9.1 into private 0700 user cache with mandatory SHA-256 verification
APPIMAGETOOL_VER="1.9.1"
APPIMAGETOOL_URL="https://github.com/AppImage/appimagetool/releases/download/${APPIMAGETOOL_VER}/appimagetool-x86_64.AppImage"
APPIMAGETOOL_SHA256="ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"

APPIMAGETOOL="${APPIMAGETOOL:-}"
if [[ -z "${APPIMAGETOOL}" ]]; then
    if command -v appimagetool >/dev/null 2>&1; then
        APPIMAGETOOL="$(command -v appimagetool)"
    else
        CACHE_DIR="${XDG_CACHE_HOME:-${HOME}/.cache}/hiko-build-tools"
        mkdir -p -m 0700 "${CACHE_DIR}"
        CACHE_TOOL="${CACHE_DIR}/appimagetool-${APPIMAGETOOL_VER}-x86_64.AppImage"
        if [[ ! -x "${CACHE_TOOL}" ]]; then
            echo "Downloading pinned appimagetool ${APPIMAGETOOL_VER}..."
            curl -fsSL "${APPIMAGETOOL_URL}" -o "${CACHE_TOOL}.tmp"
            echo "${APPIMAGETOOL_SHA256}  ${CACHE_TOOL}.tmp" | sha256sum -c -
            chmod 0755 "${CACHE_TOOL}.tmp"
            mv -f "${CACHE_TOOL}.tmp" "${CACHE_TOOL}"
        else
            echo "${APPIMAGETOOL_SHA256}  ${CACHE_TOOL}" | sha256sum -c -
        fi
        APPIMAGETOOL="${CACHE_TOOL}"
    fi
fi

ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "${APPIMAGETOOL}" --no-appstream "${APPDIR}" "${OUT_PATH}"
chmod 0755 "${OUT_PATH}"
echo "Built verified AppImage: ${OUT_PATH} ($(du -h "${OUT_PATH}" | awk '{print $1}'))"
