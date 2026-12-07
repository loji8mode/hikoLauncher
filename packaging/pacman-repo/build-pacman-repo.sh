#!/usr/bin/env bash
set -euo pipefail

# Build and GPG-sign a native Arch Linux pacman repository for hikoLauncher.
# Usage:
#   ./packaging/pacman-repo/build-pacman-repo.sh \
#       --pkg <path/to/hikolauncher-0.5.1-1-x86_64.pkg.tar.zst> \
#       --out-dir <path/to/repo/x86_64> \
#       --gpg-key <KEY_FINGERPRINT_OR_EMAIL> \
#       [--gnupg-home <path>]

REPO_NAME="hikolauncher"
PKG_PATH=""
OUT_DIR=""
GPG_KEY=""
GNUPG_HOME="${GNUPGHOME:-}"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --pkg)        PKG_PATH="$2"; shift 2 ;;
        --out-dir)    OUT_DIR="$2"; shift 2 ;;
        --gpg-key)    GPG_KEY="$2"; shift 2 ;;
        --gnupg-home) GNUPG_HOME="$2"; shift 2 ;;
        --repo-name)  REPO_NAME="$2"; shift 2 ;;
        *) echo "Unknown arg: $1" >&2; exit 2 ;;
    esac
done

if [[ -z "${PKG_PATH}" || -z "${OUT_DIR}" || -z "${GPG_KEY}" ]]; then
    echo "Usage: $0 --pkg <pkg.tar.zst> --out-dir <dir> --gpg-key <key>" >&2
    exit 2
fi
if [[ ! -f "${PKG_PATH}" ]]; then
    echo "Package not found: ${PKG_PATH}" >&2
    exit 1
fi

if [[ -n "${GNUPG_HOME}" ]]; then
    export GNUPGHOME="${GNUPG_HOME}"
fi

mkdir -p "${OUT_DIR}"
PKG_BASE="$(basename "${PKG_PATH}")"
cp -f "${PKG_PATH}" "${OUT_DIR}/${PKG_BASE}"

# Sign package archive with detached GPG signature (.sig)
rm -f "${OUT_DIR}/${PKG_BASE}.sig"
gpg --batch --yes --detach-sign --use-agent --local-user "${GPG_KEY}" \
    --output "${OUT_DIR}/${PKG_BASE}.sig" "${OUT_DIR}/${PKG_BASE}"

# Build & sign pacman repository database (.db and .files)
(
    cd "${OUT_DIR}"
    repo-add --sign --key "${GPG_KEY}" "${REPO_NAME}.db.tar.gz" "${PKG_BASE}"
    # Replace symlinks with real copies for static HTTP/GitHub Pages hosting compatibility
    if [[ -L "${REPO_NAME}.db" ]]; then
        rm -f "${REPO_NAME}.db"
        cp -f "${REPO_NAME}.db.tar.gz" "${REPO_NAME}.db"
    fi
    if [[ -L "${REPO_NAME}.db.sig" ]]; then
        rm -f "${REPO_NAME}.db.sig"
        cp -f "${REPO_NAME}.db.tar.gz.sig" "${REPO_NAME}.db.sig"
    fi
    if [[ -L "${REPO_NAME}.files" ]]; then
        rm -f "${REPO_NAME}.files"
        cp -f "${REPO_NAME}.files.tar.gz" "${REPO_NAME}.files"
    fi
    if [[ -L "${REPO_NAME}.files.sig" ]]; then
        rm -f "${REPO_NAME}.files.sig"
        cp -f "${REPO_NAME}.files.tar.gz.sig" "${REPO_NAME}.files.sig"
    fi
)

# Export ASCII-armored public signing key alongside repo metadata
gpg --batch --yes --armor --export "${GPG_KEY}" > "${OUT_DIR}/${REPO_NAME}-signing-key.asc"

# Verify signatures immediately
gpg --verify "${OUT_DIR}/${PKG_BASE}.sig" "${OUT_DIR}/${PKG_BASE}"
gpg --verify "${OUT_DIR}/${REPO_NAME}.db.sig" "${OUT_DIR}/${REPO_NAME}.db"
echo "Signed pacman repository ready in: ${OUT_DIR}"
