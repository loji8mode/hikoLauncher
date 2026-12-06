#pragma once

#include "AccountRepository.h"
#include "DataPaths.h"
#include "Models.h"

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

namespace hiko {

struct SkinValidationResult {
    bool ok = false;
    int originalWidth = 0;
    int originalHeight = 0;
    bool wasLegacy64x32 = false;
    QByteArray normalizedPng64x64; // Always valid 64x64 RGBA PNG bytes
    QString sha256;
    QString errorMessage;
};

enum class SkinIntegrationStatus {
    SupportedReady = 0,       // Fabric/Forge/NeoForge + CustomSkinLoader installed & enabled
    SupportedNeedsMod = 1,    // Fabric/Forge/NeoForge, compatible, CustomSkinLoader not yet installed
    UnsupportedVanilla = 2,   // Vanilla profile (no mod loader — cannot render local custom skins)
    DisabledGlobally = 3,     // Disabled in Settings -> Accounts
    DisabledForProfile = 4,   // Disabled in Profile Editor
    NoCustomSkin = 5          // Active account uses Default skin
};

struct ProfileSkinSupportReport {
    SkinIntegrationStatus status = SkinIntegrationStatus::NoCustomSkin;
    bool customSkinLoaderInstalled = false;
    bool customSkinLoaderDisabled = false;
    QString customSkinLoaderFile;
    QString summary;
    QString explanation;
};

// Widget-free hiko_core service for local account custom skins (§15-§21):
// - Bounded pure-zlib PNG validation (modern 64x64 + legacy 64x32 -> 64x64 conversion)
// - Launcher-managed atomic storage under <dataRoot>/skins/<accountId>.png with rollback
// - Safe HTTPS URL skin import (TLS, safe redirects, size limit, timeout, cancellation)
// - Offline-capable CustomSkinLoader (Modrinth idMHQ4n2, GPL-3.0-only) launch synchronization
class LocalSkinService : public QObject {
    Q_OBJECT
public:
    static constexpr qint64 kMaxSkinFileBytes = 2LL * 1024 * 1024; // 2 MiB untrusted input cap
    static QString customSkinLoaderModrinthProjectId() { return QStringLiteral("idMHQ4n2"); }
    // Recommended Modrinth versionId for a given profile (e.g., 14.28-ForgeV2 on Forge 1.20.x
    // to avoid the upstream CustomSkinLoader 15.x Universal JPMS split-package collision on Forge 1.20.1).
    static QString recommendedCustomSkinLoaderVersionId(const GameProfile& profile);

    explicit LocalSkinService(const DataPaths* paths, AccountRepository* accountRepo, QObject* parent = nullptr);
    ~LocalSkinService() override;

    // Pure bounded PNG validator & legacy 64x32 -> 64x64 converter (no QtGui required!)
    static SkinValidationResult validateAndNormalizeSkinPngBytes(const QByteArray& rawBytes);
    static SkinValidationResult validateAndNormalizeSkinPngFile(const QString& filePath);

    // Helper for deterministic test & default texture generation: encode 64x64 RGBA buffer (16384 bytes) to valid PNG
    static QByteArray encodeRgbaPng(const QByteArray& rgba, int width, int height);

    // Managed storage mutations (keyed by stable accountId, atomic with rollback on DB failure!)
    bool setAccountSkinFromBytes(const QString& accountId,
                                 const QByteArray& rawPngBytes,
                                 SkinModel model,
                                 QString* errorOut = nullptr,
                                 bool simulateDbFailure = false);
    bool setAccountSkinFromFile(const QString& accountId,
                                const QString& sourcePngPath,
                                SkinModel model,
                                QString* errorOut = nullptr);
    bool setAccountSkinModel(const QString& accountId, SkinModel model, QString* errorOut = nullptr);
    bool resetAccountSkin(const QString& accountId, QString* errorOut = nullptr);

    // Remove any unused PNG files inside <dataRoot>/skins/ not referenced by any current account
    int cleanupOrphanedSkins() const;

    // Safe HTTPS skin URL download & validation (does not persist until caller chooses to save,
    // or delivers validated SkinValidationResult directly for preview!)
    bool fetchAndValidateSkinFromHttpsUrl(const QString& rawUrl, bool offlineMode, QString* immediateErrorOut = nullptr);
    void cancelUrlFetch();
    bool isUrlFetchActive() const { return m_urlReply != nullptr; }

    // Evaluate whether a given profile + account can render custom skins in-game (§18-§19)
    static ProfileSkinSupportReport evaluateProfileSkinSupport(const GameProfile& profile,
                                                               const Account* account,
                                                               const QVector<InstalledContentItem>& installedMods,
                                                               bool globalEnabled);

    // Synchronize CustomSkinLoader local skin files & config right before Minecraft launch (100% offline!).
    // Returns true if synced (or nothing needed), false on filesystem error (never blocks launch fatally).
    bool prepareProfileLaunchSkins(const GameProfile& profile,
                                   const Account* account,
                                   const QVector<InstalledContentItem>& installedMods,
                                   bool globalEnabled,
                                   QString* noteOut = nullptr) const;

signals:
    void urlSkinReady(const SkinValidationResult& result);
    void urlSkinFailed(const QString& errorMessage);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    const DataPaths* m_paths = nullptr;
    AccountRepository* m_accountRepo = nullptr;
    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_urlReply;
    QByteArray m_urlBuffer;
};

} // namespace hiko
