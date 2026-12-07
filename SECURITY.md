# Security Policy

## Supported Versions

| Version | Supported |
|---|---|
| `0.5.1` (current) | Yes |
| `< 0.5.1` | No (upgrade to `0.5.1`) |

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for suspected security vulnerabilities.

Instead, report vulnerabilities privately via GitHub Security Advisories on the repository:
`https://github.com/loji8mode/hikoLauncher/security/advisories/new`

Include:
- Affected version and Linux distribution
- Component(s) affected (e.g., skin sync service, backup/restore, updater, supervisor IPC, archive parser)
- Reproduction steps or minimal proof of concept
- Suggested mitigation if known

We aim to acknowledge reports within 72 hours and coordinate disclosure once a verified fix is available.

## Security Architecture Highlights (v0.5.1)

- **Zero Shell Execution:** All child processes (Java, Minecraft, dedicated servers, ZeroTier CLI, file managers) use structured `QProcess` argument vectors (`program` + `QStringList`) with zero shell interpolation.
- **Multiplayer Skin Sync Authorization:** Public read-only CustomSkinAPI endpoints are strictly separated from authenticated skin uploads. Uploads use per-player narrowly scoped credentials (`0600`) with OpenSSL **HMAC-SHA256** request signing (`X-Hiko-Key-Id`, `X-Hiko-Timestamp` ±120 s window, `X-Hiko-Nonce` replay protection, `X-Hiko-Signature`) — secrets never travel over the wire in cleartext, invitations are 100% secret-free, and offline-mode usernames are explicitly distinguished from authenticated Mojang/Microsoft identities.
- **Local Supervisor IPC:** `hikoServerSupervisor` listens on a `0600` Unix domain socket inside a `0700` per-user runtime directory and enforces `SO_PEERCRED` same-UID peer verification.
- **Cryptographically Signed Updates:** Release manifests require valid **Ed25519** signatures (`EVP_PKEY_ED25519`), strict SemVer validation, HTTPS-only public URLs, SHA-256 artifact verification before extraction, and atomic binary + database rollback on failure. System-package-managed and Flatpak installs disable self-replacement automatically.
- **Safe Backups & Archive Extraction:** Native `minizip` extraction enforces path-traversal checks, multi-level ancestor symlink rejection, Unix special-file rejection, unsigned 64-bit size bounds, WAL-safe SQLite `VACUUM INTO` database snapshots, 1-to-1 ZIP manifest completeness verification, and secret scrubbing.
- **Native HTML Parsing:** Untrusted HTML descriptions are parsed and stripped via `libxml2` (`HTML_PARSE_NONET`) with byte/node/depth bounds.
- **Verification:** Audited in Milestone 5.1 with GCC `-Wall -Wextra`, Clang 23 AddressSanitizer + UndefinedBehaviorSanitizer (`halt_on_error=1`), `clang-tidy`, targeted fuzzing (PNG/NBT/IPC/HTML), and full-history Gitleaks scans (0 leaks).
