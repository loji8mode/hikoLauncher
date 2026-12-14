#include "SecretStore.h"

#include <QFileInfo>
#include <QMutexLocker>
#include <QRegularExpression>

#include <openssl/crypto.h>

#ifdef HIKO_HAS_LIBSECRET
#undef signals
#include <libsecret/secret.h>
#define signals Q_SIGNALS
#endif

#ifdef HIKO_HAS_QTDBUS
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#endif

namespace hiko {

void SecretStore::secureZero(QByteArray& buf) {
    if (!buf.isEmpty()) {
        OPENSSL_cleanse(buf.data(), static_cast<size_t>(buf.size()));
    }
    buf.clear();
}

// ============================================================================
// SessionOnlySecretStore
// ============================================================================

SessionOnlySecretStore::SessionOnlySecretStore(QString reason)
    : m_reason(std::move(reason)) {}

SessionOnlySecretStore::~SessionOnlySecretStore() {
    QMutexLocker lk(&m_mutex);
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        secureZero(it.value());
    }
    m_entries.clear();
}

QString SessionOnlySecretStore::statusDescription() const {
    if (!m_reason.isEmpty()) return m_reason;
    return QStringLiteral("Session-only mode (in-memory only; credentials are never written to disk and clear on exit).");
}

QString SessionOnlySecretStore::compositeKey(const QString& scopeId, const QString& secretKey) {
    return scopeId + QLatin1Char('\x1f') + secretKey;
}

bool SessionOnlySecretStore::storeSecret(const QString& scopeId,
                                         const QString& secretKey,
                                         const QByteArray& secretValue,
                                         QString* errorOut) {
    if (scopeId.trimmed().isEmpty() || secretKey.trimmed().isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid credential identifier.");
        return false;
    }
    QMutexLocker lk(&m_mutex);
    const QString k = compositeKey(scopeId, secretKey);
    if (m_entries.contains(k)) {
        secureZero(m_entries[k]);
    }
    m_entries.insert(k, secretValue);
    return true;
}

bool SessionOnlySecretStore::loadSecret(const QString& scopeId,
                                        const QString& secretKey,
                                        QByteArray* secretValueOut,
                                        QString* errorOut) const {
    if (!secretValueOut) return false;
    secretValueOut->clear();
    QMutexLocker lk(&m_mutex);
    const auto it = m_entries.constFind(compositeKey(scopeId, secretKey));
    if (it == m_entries.constEnd()) {
        if (errorOut) *errorOut = QStringLiteral("Credential not found in session memory.");
        return false;
    }
    *secretValueOut = it.value();
    return true;
}

bool SessionOnlySecretStore::deleteSecret(const QString& scopeId,
                                          const QString& secretKey,
                                          QString*) {
    QMutexLocker lk(&m_mutex);
    const QString k = compositeKey(scopeId, secretKey);
    auto it = m_entries.find(k);
    if (it != m_entries.end()) {
        secureZero(it.value());
        m_entries.erase(it);
    }
    return true;
}

bool SessionOnlySecretStore::deleteScope(const QString& scopeId,
                                         const QStringList& knownKeys,
                                         QString*) {
    QMutexLocker lk(&m_mutex);
    for (const QString& sk : knownKeys) {
        const QString k = compositeKey(scopeId, sk);
        auto it = m_entries.find(k);
        if (it != m_entries.end()) {
            secureZero(it.value());
            m_entries.erase(it);
        }
    }
    const QString prefix = scopeId + QLatin1Char('\x1f');
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (it.key().startsWith(prefix)) {
            secureZero(it.value());
            it = m_entries.erase(it);
        } else {
            ++it;
        }
    }
    return true;
}

int SessionOnlySecretStore::storedEntryCount() const {
    QMutexLocker lk(&m_mutex);
    return m_entries.size();
}

// ============================================================================
// LinuxSecretStore (libsecret-1 -> KWallet D-Bus -> explicit SessionOnly)
// ============================================================================

#ifdef HIKO_HAS_LIBSECRET
static const SecretSchema* hikoSecretSchema() {
    static const SecretSchema kSchema = {
        "org.hikolauncher.AccountCredentials",
        SECRET_SCHEMA_NONE,
        {
            {"application", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {"scope", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {"key", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {nullptr, static_cast<SecretSchemaAttributeType>(0)}
        },
        0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr
    };
    return &kSchema;
}
#endif

LinuxSecretStore::LinuxSecretStore(bool allowSystemKeyring, const QString& appNamespace)
    : m_appNamespace(appNamespace.trimmed().isEmpty() ? QStringLiteral("hikoLauncher") : appNamespace.trimmed()) {
    probeBackend(allowSystemKeyring);
}

LinuxSecretStore::~LinuxSecretStore() = default;

bool LinuxSecretStore::isValidIdentifier(const QString& s) const {
    static const QRegularExpression rx(QStringLiteral("^[A-Za-z0-9._:-]{1,128}$"));
    return rx.match(s).hasMatch();
}

void LinuxSecretStore::probeBackend(bool allowSystemKeyring) {
    m_kwalletService.clear();
    m_kwalletPath.clear();

    if (!allowSystemKeyring || qEnvironmentVariableIsSet("HIKO_FORCE_SESSION_ONLY_SECRETS")) {
        m_activeBackend = SecretStoreBackend::SessionOnly;
        m_statusDescription = QStringLiteral("Session-only mode active (credentials kept strictly in memory; never persisted to disk).");
        return;
    }

    QString detail;
    if (probeLibSecret(&detail)) {
        m_activeBackend = SecretStoreBackend::LibSecret;
        m_statusDescription = detail.isEmpty()
                                  ? QStringLiteral("System Keyring (Freedesktop Secret Service)")
                                  : detail;
        return;
    }

    QString kwSvc;
    QString kwPath;
    if (probeKWallet(&kwSvc, &kwPath, &detail)) {
        m_activeBackend = SecretStoreBackend::KWalletDBus;
        m_kwalletService = kwSvc;
        m_kwalletPath = kwPath;
        m_statusDescription = detail.isEmpty()
                                  ? QStringLiteral("KDE KWallet (D-Bus)")
                                  : detail;
        return;
    }

    m_activeBackend = SecretStoreBackend::SessionOnly;
    const bool inFlatpak = QFileInfo::exists(QStringLiteral("/.flatpak-info"));
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").trimmed();
    if (inFlatpak) {
        m_statusDescription = QStringLiteral(
            "Flatpak Secret portal is unavailable in this session. Running in explicit session-only mode "
            "(credentials stay strictly in memory and are never written to disk). Ensure xdg-desktop-portal "
            "and a Secret Service keyring (GNOME Keyring, KWallet, or KeePassXC) are active on the host for persistent sign-in.");
    } else if (!desktop.isEmpty()) {
        m_statusDescription = QStringLiteral(
            "No desktop keyring (org.freedesktop.secrets / KDE KWallet) detected in '%1'. "
            "Running in explicit session-only mode — refresh tokens stay strictly in memory and are never written to disk. "
            "To stay signed in across restarts, run GNOME Keyring, KDE KWallet, or KeePassXC Secret Service (see docs/TROUBLESHOOTING.md).")
                                  .arg(desktop);
    } else {
        m_statusDescription = QStringLiteral(
            "No Linux desktop keyring (GNOME Keyring, KDE KWallet, or KeePassXC Secret Service) is active in this session. "
            "Running in explicit session-only mode — credentials stay strictly in memory and are never written to disk.");
    }
}

bool LinuxSecretStore::probeLibSecret(QString* detailOut) const {
#ifdef HIKO_HAS_LIBSECRET
#ifdef HIKO_HAS_QTDBUS
    // Fast non-blocking D-Bus check first so we never hang if dbus-daemon is absent (e.g., headless Xvfb/CI)
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()) {
        return false;
    }
    const bool hasSecretSvc = bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.secrets"));
    const bool hasPortalSecret = QFileInfo::exists(QStringLiteral("/.flatpak-info")) &&
                                 bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.portal.Desktop"));
    if (!hasSecretSvc && !hasPortalSecret) {
        return false;
    }
#endif
    GError* gerr = nullptr;
    SecretService* svc = secret_service_get_sync(SECRET_SERVICE_OPEN_SESSION, nullptr, &gerr);
    if (gerr) {
        g_error_free(gerr);
    }
    if (!svc) {
        return false;
    }
    g_object_unref(svc);
    if (detailOut) {
        *detailOut = QStringLiteral("System Keyring (Freedesktop Secret Service via libsecret)");
    }
    return true;
#else
    Q_UNUSED(detailOut);
    return false;
#endif
}

bool LinuxSecretStore::storeLibSecret(const QString& scopeId,
                                      const QString& secretKey,
                                      const QByteArray& value,
                                      QString* errorOut) const {
#ifdef HIKO_HAS_LIBSECRET
    GError* gerr = nullptr;
    const QByteArray appUtf8 = m_appNamespace.toUtf8();
    const QByteArray scopeUtf8 = scopeId.toUtf8();
    const QByteArray keyUtf8 = secretKey.toUtf8();
    const QByteArray label = QStringLiteral("hikoLauncher (%1)").arg(secretKey).toUtf8();
    const QByteArray valB64 = value.toBase64();
    const gboolean ok = secret_password_store_sync(
        hikoSecretSchema(),
        SECRET_COLLECTION_DEFAULT,
        label.constData(),
        valB64.constData(),
        nullptr,
        &gerr,
        "application", appUtf8.constData(),
        "scope", scopeUtf8.constData(),
        "key", keyUtf8.constData(),
        nullptr);
    if (!ok || gerr) {
        if (errorOut) {
            *errorOut = gerr ? QString::fromUtf8(gerr->message) : QStringLiteral("Secret Service refused to store credential.");
        }
        if (gerr) g_error_free(gerr);
        return false;
    }
    return true;
#else
    Q_UNUSED(scopeId); Q_UNUSED(secretKey); Q_UNUSED(value);
    if (errorOut) *errorOut = QStringLiteral("libsecret support was not compiled in.");
    return false;
#endif
}

bool LinuxSecretStore::loadLibSecret(const QString& scopeId,
                                     const QString& secretKey,
                                     QByteArray* valueOut,
                                     QString* errorOut) const {
#ifdef HIKO_HAS_LIBSECRET
    if (!valueOut) return false;
    valueOut->clear();
    GError* gerr = nullptr;
    const QByteArray appUtf8 = m_appNamespace.toUtf8();
    const QByteArray scopeUtf8 = scopeId.toUtf8();
    const QByteArray keyUtf8 = secretKey.toUtf8();
    gchar* raw = secret_password_lookup_sync(
        hikoSecretSchema(),
        nullptr,
        &gerr,
        "application", appUtf8.constData(),
        "scope", scopeUtf8.constData(),
        "key", keyUtf8.constData(),
        nullptr);
    if (gerr) {
        if (errorOut) *errorOut = QString::fromUtf8(gerr->message);
        g_error_free(gerr);
        if (raw) secret_password_free(raw);
        return false;
    }
    if (!raw) {
        if (errorOut) *errorOut = QStringLiteral("Credential not found in system keyring.");
        return false;
    }
    const QByteArray decoded = QByteArray::fromBase64(QByteArray(raw));
    secret_password_free(raw);
    *valueOut = decoded;
    return true;
#else
    Q_UNUSED(scopeId); Q_UNUSED(secretKey); Q_UNUSED(valueOut);
    if (errorOut) *errorOut = QStringLiteral("libsecret support was not compiled in.");
    return false;
#endif
}

bool LinuxSecretStore::deleteLibSecret(const QString& scopeId,
                                       const QString& secretKey,
                                       QString* errorOut) const {
#ifdef HIKO_HAS_LIBSECRET
    GError* gerr = nullptr;
    const QByteArray appUtf8 = m_appNamespace.toUtf8();
    const QByteArray scopeUtf8 = scopeId.toUtf8();
    const QByteArray keyUtf8 = secretKey.toUtf8();
    secret_password_clear_sync(
        hikoSecretSchema(),
        nullptr,
        &gerr,
        "application", appUtf8.constData(),
        "scope", scopeUtf8.constData(),
        "key", keyUtf8.constData(),
        nullptr);
    if (gerr) {
        if (errorOut) *errorOut = QString::fromUtf8(gerr->message);
        g_error_free(gerr);
        return false;
    }
    return true;
#else
    Q_UNUSED(scopeId); Q_UNUSED(secretKey); Q_UNUSED(errorOut);
    return true;
#endif
}

bool LinuxSecretStore::probeKWallet(QString* serviceOut, QString* pathOut, QString* detailOut) const {
#ifdef HIKO_HAS_QTDBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()) return false;
    const QVector<QPair<QString, QString>> candidates = {
        {QStringLiteral("org.kde.kwalletd6"), QStringLiteral("/modules/kwalletd6")},
        {QStringLiteral("org.kde.kwalletd5"), QStringLiteral("/modules/kwalletd5")}
    };
    for (const auto& c : candidates) {
        if (!bus.interface()->isServiceRegistered(c.first)) continue;
        QDBusInterface iface(c.first, c.second, QStringLiteral("org.kde.KWallet"), bus);
        if (!iface.isValid()) continue;
        QDBusReply<bool> enabled = iface.call(QStringLiteral("isEnabled"));
        if (enabled.isValid() && enabled.value()) {
            if (serviceOut) *serviceOut = c.first;
            if (pathOut) *pathOut = c.second;
            if (detailOut) *detailOut = QStringLiteral("KDE KWallet (%1)").arg(c.first);
            return true;
        }
    }
#else
    Q_UNUSED(serviceOut); Q_UNUSED(pathOut); Q_UNUSED(detailOut);
#endif
    return false;
}

#ifdef HIKO_HAS_QTDBUS
static int openKWalletHandle(const QString& svc, const QString& path, const QString& appName, QDBusInterface& ifaceOut) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return -1;
    QDBusInterface iface(svc, path, QStringLiteral("org.kde.KWallet"), bus);
    if (!iface.isValid()) return -1;
    QDBusReply<QString> walletName = iface.call(QStringLiteral("networkWallet"));
    if (!walletName.isValid() || walletName.value().isEmpty()) return -1;
    QDBusReply<int> handle = iface.call(QStringLiteral("open"), walletName.value(), static_cast<qlonglong>(0), appName);
    if (!handle.isValid() || handle.value() < 0) return -1;
    Q_UNUSED(ifaceOut);
    return handle.value();
}
#endif

bool LinuxSecretStore::storeKWallet(const QString& scopeId,
                                    const QString& secretKey,
                                    const QByteArray& value,
                                    QString* errorOut) const {
#ifdef HIKO_HAS_QTDBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusInterface iface(m_kwalletService, m_kwalletPath, QStringLiteral("org.kde.KWallet"), bus);
    const int handle = openKWalletHandle(m_kwalletService, m_kwalletPath, m_appNamespace, iface);
    if (handle < 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to open KDE KWallet.");
        return false;
    }
    const QString entryKey = scopeId + QLatin1Char('/') + secretKey;
    const QString valStr = QString::fromLatin1(value.toBase64());
    iface.call(QStringLiteral("createFolder"), handle, m_appNamespace, m_appNamespace);
    QDBusReply<int> rc = iface.call(QStringLiteral("writePassword"), handle, m_appNamespace, entryKey, valStr, m_appNamespace);
    if (!rc.isValid() || rc.value() != 0) {
        if (errorOut) *errorOut = QStringLiteral("KDE KWallet failed to store credential.");
        return false;
    }
    return true;
#else
    Q_UNUSED(scopeId); Q_UNUSED(secretKey); Q_UNUSED(value);
    if (errorOut) *errorOut = QStringLiteral("QtDBus support was not compiled in.");
    return false;
#endif
}

bool LinuxSecretStore::loadKWallet(const QString& scopeId,
                                   const QString& secretKey,
                                   QByteArray* valueOut,
                                   QString* errorOut) const {
#ifdef HIKO_HAS_QTDBUS
    if (!valueOut) return false;
    valueOut->clear();
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusInterface iface(m_kwalletService, m_kwalletPath, QStringLiteral("org.kde.KWallet"), bus);
    const int handle = openKWalletHandle(m_kwalletService, m_kwalletPath, m_appNamespace, iface);
    if (handle < 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to open KDE KWallet.");
        return false;
    }
    const QString entryKey = scopeId + QLatin1Char('/') + secretKey;
    QDBusReply<bool> has = iface.call(QStringLiteral("hasEntry"), handle, m_appNamespace, entryKey, m_appNamespace);
    if (!has.isValid() || !has.value()) {
        if (errorOut) *errorOut = QStringLiteral("Credential not found in KDE KWallet.");
        return false;
    }
    QDBusReply<QString> val = iface.call(QStringLiteral("readPassword"), handle, m_appNamespace, entryKey, m_appNamespace);
    if (!val.isValid()) {
        if (errorOut) *errorOut = QStringLiteral("Failed to read credential from KDE KWallet.");
        return false;
    }
    *valueOut = QByteArray::fromBase64(val.value().toLatin1());
    return true;
#else
    Q_UNUSED(scopeId); Q_UNUSED(secretKey); Q_UNUSED(valueOut);
    if (errorOut) *errorOut = QStringLiteral("QtDBus support was not compiled in.");
    return false;
#endif
}

bool LinuxSecretStore::deleteKWallet(const QString& scopeId,
                                     const QString& secretKey,
                                     QString* errorOut) const {
#ifdef HIKO_HAS_QTDBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusInterface iface(m_kwalletService, m_kwalletPath, QStringLiteral("org.kde.KWallet"), bus);
    const int handle = openKWalletHandle(m_kwalletService, m_kwalletPath, m_appNamespace, iface);
    if (handle < 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to open KDE KWallet.");
        return false;
    }
    const QString entryKey = scopeId + QLatin1Char('/') + secretKey;
    iface.call(QStringLiteral("removeEntry"), handle, m_appNamespace, entryKey, m_appNamespace);
    return true;
#else
    Q_UNUSED(scopeId); Q_UNUSED(secretKey); Q_UNUSED(errorOut);
    return true;
#endif
}

bool LinuxSecretStore::storeSecret(const QString& scopeId,
                                   const QString& secretKey,
                                   const QByteArray& secretValue,
                                   QString* errorOut) {
    if (!isValidIdentifier(scopeId) || !isValidIdentifier(secretKey)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid credential scope or key identifier.");
        return false;
    }
    if (m_activeBackend == SecretStoreBackend::LibSecret) {
        if (storeLibSecret(scopeId, secretKey, secretValue, errorOut)) {
            return true;
        }
        return false;
    }
    if (m_activeBackend == SecretStoreBackend::KWalletDBus) {
        if (storeKWallet(scopeId, secretKey, secretValue, errorOut)) {
            return true;
        }
        return false;
    }
    return m_sessionFallback.storeSecret(scopeId, secretKey, secretValue, errorOut);
}

bool LinuxSecretStore::loadSecret(const QString& scopeId,
                                  const QString& secretKey,
                                  QByteArray* secretValueOut,
                                  QString* errorOut) const {
    if (!isValidIdentifier(scopeId) || !isValidIdentifier(secretKey)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid credential scope or key identifier.");
        return false;
    }
    if (m_activeBackend == SecretStoreBackend::LibSecret) {
        return loadLibSecret(scopeId, secretKey, secretValueOut, errorOut);
    }
    if (m_activeBackend == SecretStoreBackend::KWalletDBus) {
        return loadKWallet(scopeId, secretKey, secretValueOut, errorOut);
    }
    return m_sessionFallback.loadSecret(scopeId, secretKey, secretValueOut, errorOut);
}

bool LinuxSecretStore::deleteSecret(const QString& scopeId,
                                    const QString& secretKey,
                                    QString* errorOut) {
    if (!isValidIdentifier(scopeId) || !isValidIdentifier(secretKey)) return false;
    m_sessionFallback.deleteSecret(scopeId, secretKey, nullptr);
    if (m_activeBackend == SecretStoreBackend::LibSecret) {
        return deleteLibSecret(scopeId, secretKey, errorOut);
    }
    if (m_activeBackend == SecretStoreBackend::KWalletDBus) {
        return deleteKWallet(scopeId, secretKey, errorOut);
    }
    return true;
}

bool LinuxSecretStore::deleteScope(const QString& scopeId,
                                   const QStringList& knownKeys,
                                   QString* errorOut) {
    if (!isValidIdentifier(scopeId)) return false;
    m_sessionFallback.deleteScope(scopeId, knownKeys, nullptr);
    bool allOk = true;
    for (const QString& k : knownKeys) {
        if (!deleteSecret(scopeId, k, errorOut)) {
            allOk = false;
        }
    }
    return allOk;
}

} // namespace hiko
