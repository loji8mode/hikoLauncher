#!/usr/bin/env bash
# User-local freedesktop desktop entry & icon installer for hikoLauncher (no sudo required).
# Aligns desktop file ID 'org.hikolauncher.hikoLauncher.desktop' with Qt's desktopFileName
# so xdg-desktop-portal and KohikoDE / standard Linux launchers recognize hikoLauncher cleanly.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

EXEC_PATH="${REPO_ROOT}/build/hikoLauncher"
REPLACE_LEGACY=0

usage() {
    cat <<EOF
Usage: $0 [--exec /path/to/hikoLauncher] [--replace-legacy]

Options:
  --exec PATH        Path to the hikoLauncher executable (default: <repo>/build/hikoLauncher)
  --replace-legacy   Remove legacy ~/.local/share/applications/hikoLauncher.desktop to avoid duplicate menu entries
  -h, --help         Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --exec)
            EXEC_PATH="${2:-}"
            shift 2
            ;;
        --replace-legacy)
            REPLACE_LEGACY=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 1
            ;;
    esac
done

if [[ -z "${EXEC_PATH}" || ! -x "${EXEC_PATH}" ]]; then
    echo "Error: hikoLauncher executable not found or not executable: ${EXEC_PATH}" >&2
    exit 1
fi

EXEC_ABS="$(readlink -f "${EXEC_PATH}")"
ICON_SRC="${REPO_ROOT}/assets/icons/hikolauncher-logo.svg"
TEMPLATE="${REPO_ROOT}/packaging/linux/org.hikolauncher.hikoLauncher.desktop.in"

if [[ ! -f "${ICON_SRC}" ]]; then
    echo "Error: icon file missing: ${ICON_SRC}" >&2
    exit 1
fi
if [[ ! -f "${TEMPLATE}" ]]; then
    echo "Error: desktop entry template missing: ${TEMPLATE}" >&2
    exit 1
fi

XDG_DATA_HOME="${XDG_DATA_HOME:-${HOME}/.local/share}"
APP_DIR="${XDG_DATA_HOME}/applications"
ICON_DIR="${XDG_DATA_HOME}/icons/hicolor/scalable/apps"
DESKTOP_DST="${APP_DIR}/org.hikolauncher.hikoLauncher.desktop"
ICON_DST="${ICON_DIR}/org.hikolauncher.hikoLauncher.svg"

mkdir -p "${APP_DIR}" "${ICON_DIR}"

cp -f "${ICON_SRC}" "${ICON_DST}"
chmod 644 "${ICON_DST}"

# Escape '&' and '|' for sed replacement safely
ESCAPED_EXEC="$(printf '%s' "${EXEC_ABS}" | sed -e 's/[&|]/\\&/g')"
sed -e "s|@HIKO_DESKTOP_EXEC@|\"${ESCAPED_EXEC}\"|g" "${TEMPLATE}" > "${DESKTOP_DST}"
chmod 644 "${DESKTOP_DST}"

if command -v desktop-file-validate >/dev/null 2>&1; then
    desktop-file-validate "${DESKTOP_DST}"
fi

if [[ "${REPLACE_LEGACY}" -eq 1 && -f "${APP_DIR}/hikoLauncher.desktop" ]]; then
    rm -f "${APP_DIR}/hikoLauncher.desktop"
    echo "Removed legacy duplicate entry: ${APP_DIR}/hikoLauncher.desktop"
fi

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "${APP_DIR}" >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "${XDG_DATA_HOME}/icons/hicolor" >/dev/null 2>&1 || true
fi

echo "Installed icon:          ${ICON_DST}"
echo "Installed desktop entry: ${DESKTOP_DST}"
echo "Executable:              ${EXEC_ABS}"
