#pragma once

#include "BackupService.h"
#include "DataPaths.h"
#include "Models.h"
#include "ServerProcessManager.h"
#include "TaskManager.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

namespace hiko {

enum class LauncherInstallMode {
    UserLocalPortable = 0,     // Writable local install dir — supports atomic in-place updates
    AppImage = 1,              // Writable AppImage — supports atomic AppImage replacement
    SystemPackageManaged = 2,  // /usr/bin, /opt (Arch pacman / AUR) — defer to package manager
    Flatpak = 3                // Sandboxed Flatpak — defer to `flatpak update`
};

inline QString launcherInstallModeName(LauncherInstallMode m) {
    switch (m) {
        case LauncherInstallMode::UserLocalPortable: return "User-Local Portable";
        case LauncherInstallMode::AppImage: return "AppImage";
        case LauncherInstallMode::SystemPackageManaged: return "Package-Managed (pacman/AUR)";
        case LauncherInstallMode::Flatpak: return "Flatpak Sandbox";
    }
    return "User-Local Portable";
}

struct SignedUpdateManifest {
    bool valid = false;
    QString version;
    QString channel;                 // "Stable", "Beta", "Development"
    QString os;                      // "linux"
    QString arch;                    // "x86_64"
    QString artifactUrl;
    QString artifactSha256;          // Verified against signed manifest
    qint64 artifactSizeBytes = 0;
    int supervisorProtocolVersion = 1;
    int targetSchemaVersion = 12;
    QString minSupportedSchemaVersion;
    QString releaseNotes;
    QString publishedAt;
    QString signatureBase64;
    QByteArray canonicalPayload;
    QString errorMessage;
};

struct UpdateCheckResult {
    bool ok = false;
    bool updateAvailable = false;
    bool skippedByUser = false;
    bool signatureVerified = false;
    bool deferredPackageManager = false;
    bool signingKeyUnconfigured = false;
    LauncherInstallMode installMode = LauncherInstallMode::UserLocalPortable;
    SignedUpdateManifest manifest;
    QString statusSummary;
    QString errorMessage;
};

struct UpdateApplyResult {
    bool ok = false;
    bool deferredRunningProcesses = false;
    bool rolledBack = false;
    bool readyForReexec = false;
    QString newExecutablePath;
    QString rollbackDir;
    QString dbBackupArchivePath;
    QString summary;
    QString errorMessage;
};

struct EphemeralEd25519Keypair {
    bool ok = false;
    QByteArray publicKeyPem;
    QByteArray privateKeyPem;
};

// Widget-free secure automatic launcher updater in hiko_core (Milestone 5.0C, §§18-22).
// - Uses OpenSSL EVP_PKEY Ed25519 cryptographic signature verification (never trusts raw manifest checksums alone)
// - Production release key remains intentionally unconfigured until maintainer provisions offline signing keys
// - Enforces HTTPS, OS/arch validation, SemVer downgrade protection, atomic staging & rollback, DB pre-update
//   snapshots, supervisor IPC version checks, package-manager ownership respect, and running-server/game deferral
class LauncherUpdateService : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kOfficialReleasesApiBase =
        "https://github.com/loji8mode/hikoLauncher/releases";

    explicit LauncherUpdateService(const DataPaths* paths,
                                   BackupService* backups,
                                   ServerProcessManager* serverProcMgr,
                                   const GlobalSettings* settings,
                                   QObject* parent = nullptr);

    static QString currentLauncherVersion();
    static LauncherInstallMode detectInstallationMode(const QString& executablePath = QString());
    static int compareSemVer(const QString& a, const QString& b);

    // Ephemeral Ed25519 helpers used strictly for isolated test fixtures (ZERO production private keys in repo!)
    static EphemeralEd25519Keypair generateEphemeralTestEd25519Keypair();
    static QByteArray signPayloadEd25519(const QByteArray& payload, const QByteArray& privateKeyPem);
    static bool verifySignatureEd25519(const QByteArray& payload,
                                       const QByteArray& signatureBytes,
                                       const QByteArray& publicKeyPem,
                                       QString* errorOut = nullptr);

    // Production release key is intentionally empty until explicitly provisioned by maintainer (§20)
    static QByteArray configuredProductionPublicKeyPem() { return {}; }
    bool isProductionSigningConfigured() const { return !configuredProductionPublicKeyPem().isEmpty(); }

    // Configure an explicit isolated test public key (used ONLY in isolated verification / unit tests)
    void setTestTrustedPublicKeyPem(const QByteArray& pubPem) { m_overridePublicKeyPem = pubPem; }
    QByteArray activeTrustedPublicKeyPem() const {
        return !m_overridePublicKeyPem.isEmpty() ? m_overridePublicKeyPem : configuredProductionPublicKeyPem();
    }

    // Parse & cryptographically verify a signed manifest JSON envelope:
    //   { "payload": { ... }, "payloadRaw": "<exact signed UTF-8 JSON>", "signature": "<base64 Ed25519>" }
    // OR detached payload + detached base64 signature.
    static SignedUpdateManifest parseAndVerifyManifest(const QByteArray& rawEnvelopeJson,
                                                       const QByteArray& trustedPublicKeyPem,
                                                       const QString& currentVersion,
                                                       const QString& expectedChannel,
                                                       const QString& expectedOs = QStringLiteral("linux"),
                                                       const QString& expectedArch = QString(),
                                                       bool allowLocalFileUrlsForTesting = false);

    // Evaluate a local/remote signed manifest against current version, channel, skip list, and install mode
    UpdateCheckResult checkSignedManifestBytes(const QByteArray& rawEnvelopeJson,
                                               bool allowLocalFileUrlsForTesting = false,
                                               const QString& executablePathOverride = QString()) const;

    // Fetch remote HTTPS manifest (or local test manifest) synchronously with strict TLS & timeout
    UpdateCheckResult checkForUpdatesSync(const QString& manifestUrlOverride = QString(),
                                          int timeoutMs = 8000,
                                          bool allowLocalFileUrlsForTesting = false) const;

    // Atomically stage, verify SHA-256, check running games/servers & supervisor compatibility,
    // back up DB + old binaries, and install BOTH hikoLauncher & hikoServerSupervisor together!
    UpdateApplyResult applyVerifiedUpdateSync(const SignedUpdateManifest& manifest,
                                              const QString& targetInstallDir,
                                              bool hasRunningGames,
                                              bool allowLocalFileUrlsForTesting = false,
                                              qint64 simulatedAvailableBytesOverride = -1,
                                              bool simulatePostInstallHealthFailure = false);

    // Roll back a failed or unhealthy update (restores BOTH binaries AND pre-update DB snapshot if needed!)
    bool rollbackUpdateFromJournal(QString* summaryOut = nullptr, QString* errorOut = nullptr);

    // Mark startup healthy after an applied update so rollback backup can be cleaned safely
    bool confirmPostUpdateStartupHealthy();

    // Clean up any interrupted staging files or rollback failed startup on launcher boot (§22)
    int recoverInterruptedUpdateOnStartup(QString* noteOut = nullptr);
    void setTaskManager(TaskManager* tm) { m_taskManager = tm; }

signals:
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    const DataPaths* m_paths = nullptr;
    BackupService* m_backups = nullptr;
    ServerProcessManager* m_serverProcMgr = nullptr;
    const GlobalSettings* m_settings = nullptr;
    TaskManager* m_taskManager = nullptr;
    QByteArray m_overridePublicKeyPem;
};

} // namespace hiko
