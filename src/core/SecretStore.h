#pragma once

#include <QByteArray>
#include <QHash>
#include <QMutex>
#include <QString>
#include <QStringList>

namespace hiko {

enum class SecretStoreBackend {
    LibSecret = 0,   // Freedesktop Secret Service (GNOME Keyring, KWallet 6 Secret Service, KeePassXC, Flatpak Secret portal)
    KWalletDBus = 1, // KDE KWallet D-Bus fallback (org.kde.kwalletd6 / org.kde.kwalletd5)
    SessionOnly = 2  // Strictly in-memory only; never writes plaintext secrets to disk
};

inline QString secretStoreBackendName(SecretStoreBackend b) {
    switch (b) {
        case SecretStoreBackend::LibSecret:   return QStringLiteral("System Keyring (Secret Service)");
        case SecretStoreBackend::KWalletDBus: return QStringLiteral("KDE KWallet");
        case SecretStoreBackend::SessionOnly: return QStringLiteral("Session-Only (Memory Only)");
    }
    return QStringLiteral("Session-Only (Memory Only)");
}

// Abstract Linux credential-store interface for sensitive account tokens & peer secrets (§5).
// Security invariants:
//  - NEVER persists plaintext tokens in SQLite, settings.ini, logs, or fallback files.
//  - If no secure OS keyring is reachable, runs explicitly in SessionOnly (in-memory) mode
//    and surfaces that state transparently in the UI.
//  - Cleanses sensitive in-memory byte arrays with OPENSSL_cleanse before release.
class SecretStore {
public:
    virtual ~SecretStore() = default;

    virtual SecretStoreBackend backend() const = 0;
    virtual bool isPersistent() const = 0;
    virtual QString statusDescription() const = 0;

    virtual bool storeSecret(const QString& scopeId,
                             const QString& secretKey,
                             const QByteArray& secretValue,
                             QString* errorOut = nullptr) = 0;

    virtual bool loadSecret(const QString& scopeId,
                            const QString& secretKey,
                            QByteArray* secretValueOut,
                            QString* errorOut = nullptr) const = 0;

    virtual bool deleteSecret(const QString& scopeId,
                              const QString& secretKey,
                              QString* errorOut = nullptr) = 0;

    virtual bool deleteScope(const QString& scopeId,
                             const QStringList& knownKeys,
                             QString* errorOut = nullptr) = 0;

    // Convenience helper to securely wipe sensitive QByteArray contents in place.
    static void secureZero(QByteArray& buf);
};

// Strictly in-memory credential store used either explicitly when no system keyring is
// available (SessionOnly mode) or during isolated automated testing.
class SessionOnlySecretStore final : public SecretStore {
public:
    explicit SessionOnlySecretStore(QString reason = QString());
    ~SessionOnlySecretStore() override;

    SecretStoreBackend backend() const override { return SecretStoreBackend::SessionOnly; }
    bool isPersistent() const override { return false; }
    QString statusDescription() const override;

    bool storeSecret(const QString& scopeId,
                     const QString& secretKey,
                     const QByteArray& secretValue,
                     QString* errorOut = nullptr) override;
    bool loadSecret(const QString& scopeId,
                    const QString& secretKey,
                    QByteArray* secretValueOut,
                    QString* errorOut = nullptr) const override;
    bool deleteSecret(const QString& scopeId,
                      const QString& secretKey,
                      QString* errorOut = nullptr) override;
    bool deleteScope(const QString& scopeId,
                     const QStringList& knownKeys,
                     QString* errorOut = nullptr) override;

    int storedEntryCount() const;

private:
    static QString compositeKey(const QString& scopeId, const QString& secretKey);

    mutable QMutex m_mutex;
    QHash<QString, QByteArray> m_entries;
    QString m_reason;
};

// Production Linux SecretStore manager that probes Freedesktop Secret Service (libsecret-1)
// and KDE KWallet (QtDBus), falling back cleanly to explicit SessionOnly mode (never plaintext disk!).
class LinuxSecretStore final : public SecretStore {
public:
    // Pass allowSystemKeyring=false in headless/CI tests to prevent touching the host user's keyring.
    explicit LinuxSecretStore(bool allowSystemKeyring = true, const QString& appNamespace = QStringLiteral("hikoLauncher"));
    ~LinuxSecretStore() override;

    SecretStoreBackend backend() const override { return m_activeBackend; }
    bool isPersistent() const override { return m_activeBackend != SecretStoreBackend::SessionOnly; }
    QString statusDescription() const override { return m_statusDescription; }

    // Re-probes system keyring availability (non-destructive).
    void probeBackend(bool allowSystemKeyring);

    bool storeSecret(const QString& scopeId,
                     const QString& secretKey,
                     const QByteArray& secretValue,
                     QString* errorOut = nullptr) override;
    bool loadSecret(const QString& scopeId,
                    const QString& secretKey,
                    QByteArray* secretValueOut,
                    QString* errorOut = nullptr) const override;
    bool deleteSecret(const QString& scopeId,
                      const QString& secretKey,
                      QString* errorOut = nullptr) override;
    bool deleteScope(const QString& scopeId,
                     const QStringList& knownKeys,
                     QString* errorOut = nullptr) override;

private:
    bool isValidIdentifier(const QString& s) const;

    // Backend-specific helpers
    bool probeLibSecret(QString* detailOut) const;
    bool storeLibSecret(const QString& scopeId, const QString& secretKey, const QByteArray& value, QString* errorOut) const;
    bool loadLibSecret(const QString& scopeId, const QString& secretKey, QByteArray* valueOut, QString* errorOut) const;
    bool deleteLibSecret(const QString& scopeId, const QString& secretKey, QString* errorOut) const;

    bool probeKWallet(QString* serviceOut, QString* pathOut, QString* detailOut) const;
    bool storeKWallet(const QString& scopeId, const QString& secretKey, const QByteArray& value, QString* errorOut) const;
    bool loadKWallet(const QString& scopeId, const QString& secretKey, QByteArray* valueOut, QString* errorOut) const;
    bool deleteKWallet(const QString& scopeId, const QString& secretKey, QString* errorOut) const;

    QString m_appNamespace;
    SecretStoreBackend m_activeBackend = SecretStoreBackend::SessionOnly;
    QString m_statusDescription;
    QString m_kwalletService;
    QString m_kwalletPath;
    mutable SessionOnlySecretStore m_sessionFallback;
};

} // namespace hiko
