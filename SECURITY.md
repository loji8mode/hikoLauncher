# Security Policy

## Supported Versions

| Version | Status | Security Support |
|---|---|---|
| `0.7.0` (current primary edition) | Active | Supported |
| `0.6.0` (legacy universal Linux checkpoint) | Archived | Upgrade to `0.7.0` |
| `< 0.6.0` | End-of-life | Unsupported |

## Reporting a Vulnerability

Please **do not** open a public GitHub issue for suspected security vulnerabilities.

Instead, report vulnerabilities privately via GitHub Security Advisories on the repository:
`https://github.com/loji8mode/hikoLauncher/security/advisories/new`

Include:
- Affected version and Linux distribution
- Component(s) affected (e.g., Microsoft OAuth/credential storage, launch ownership enforcement, skin sync service, backup/restore, updater, supervisor IPC, archive parser)
- Reproduction steps or minimal proof of concept
- Suggested mitigation if known

We aim to acknowledge reports within 72 hours and coordinate responsible disclosure once a verified fix is available.

## Security Architecture Highlights (v0.7.0)

- **Official Microsoft Authentication & Core Ownership Enforcement:** The primary public edition of hikoLauncher (`org.hikolauncher.hikoLauncher`) requires genuine Microsoft authentication (OAuth 2.0 Authorization Code Flow with PKCE S256, `state` CSRF validation, RFC 8252 loopback redirect `http://127.0.0.1/oauth/callback`, public native Client ID `2fb0f952-2cd4-42e2-9e0e-6de3fdd70087`, and **zero embedded client secret**), followed by Xbox Live, XSTS, Minecraft Services login, official profile retrieval, and verified Minecraft Java Edition entitlement. Unauthenticated, unentitled, or legacy local accounts are unconditionally blocked at the core repository, launch-command builder, and launch-service levels across GUI, CLI, and imported databases. Custom `-Dminecraft.api.*` overrides are stripped unconditionally.
- **Secure Credential Storage:** Microsoft refresh tokens are stored exclusively via the OS secret store (FreeDesktop Secret Service `org.freedesktop.secrets` — GNOME Keyring, KDE KWallet 6, KeePassXC — or KWallet D-Bus) scoped to `org.hikolauncher.hikoLauncher`. Refresh tokens are **never** written to plaintext files or SQLite. On desktop environments without an active keyring (e.g., minimal window managers or custom sessions), tokens stay strictly in process memory (`SessionOnly`) and are discarded on exit. All access tokens, refresh tokens, XBL/XSTS tokens, and authorization codes are redacted from diagnostic logs.
- **Zero Shell Execution:** All child processes (Java, Minecraft, dedicated servers, ZeroTier CLI, file managers) use structured `QProcess` argument vectors (`program` + `QStringList`) with zero shell interpolation.
- **Multiplayer Skin Sync Authorization:** Public read-only CustomSkinAPI endpoints are strictly separated from authenticated skin uploads. Uploads use per-player narrowly scoped credentials (`0600`) with OpenSSL **HMAC-SHA256** request signing (`X-Hiko-Key-Id`, `X-Hiko-Timestamp` ±120 s window, `X-Hiko-Nonce` replay protection, `X-Hiko-Signature`) — secrets never travel over the wire in cleartext and invitations are 100% secret-free.
- **Local Supervisor IPC:** `hikoServerSupervisor` listens on a `0600` Unix domain socket inside a `0700` per-user runtime directory (`$XDG_RUNTIME_DIR/hikoLauncher-<hash>/supervisor.sock`) and enforces `SO_PEERCRED` same-UID peer verification.
- **Cryptographically Signed Updates:** Release manifests require valid **Ed25519** signatures (`EVP_PKEY_ED25519`), strict SemVer validation, HTTPS-only public URLs, SHA-256 artifact verification before extraction, interrupted-download recovery, and atomic binary + database rollback on failure. System-package-managed (`pacman`, `apt`, `rpm`) and Flatpak installs disable self-replacement automatically.
- **Safe Backups & Archive Extraction:** Native `minizip` extraction enforces path-traversal checks, multi-level ancestor symlink rejection, Unix special-file rejection, unsigned 64-bit size bounds, WAL-safe SQLite `VACUUM INTO` database snapshots, 1-to-1 ZIP manifest completeness verification, and secret scrubbing.
- **Native HTML Parsing:** Untrusted HTML descriptions are parsed and stripped via `libxml2` (`HTML_PARSE_NONET`) with byte/node/depth bounds.
- **Continuous Verification:** Verified with GCC `-Wall -Wextra`, both GCC and Clang AddressSanitizer + UndefinedBehaviorSanitizer (`halt_on_error=1`), targeted fuzzing (PNG/NBT/IPC/HTML), automated GitHub Actions CI, and full-history Gitleaks scans (0 leaks).
