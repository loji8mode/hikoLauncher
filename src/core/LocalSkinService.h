#pragma once

#include "AccountRepository.h"
#include "DataPaths.h"
#include "DownloadManager.h"
#include "MinecraftVersionService.h"
#include "Models.h"

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

namespace hiko {

struct DefaultSkinCharacter {
    QString id;          // "steve", "alex", "ari", "efe", "kai", "makena", "noor", "sunny", "zuri"
    QString displayName; // "Steve", "Alex", ...
    SkinModel preferredDefaultModel = SkinModel::Classic;
};

struct AutomaticDefaultSkinSelection {
    QString characterId = "steve";
    QString displayName = "Steve";
    SkinModel model = SkinModel::Classic;
    int tableIndex = 15;       // 0..17 in Mojang DefaultPlayerSkin.DEFAULT_SKINS (15 = wide/steve)
    bool usesLegacyTwoSkinRule = false;
};

struct EffectiveAccountSkin {
    AccountSkinSource source = AccountSkinSource::AutoDefault;
    QString characterId;       // Populated for AutoDefault / StandardDefault
    QString displayLabel;      // e.g. "Custom Skin", "Ari (Slim)", "Automatic: Noor (Slim)"
    SkinModel model = SkinModel::Classic;
    QString pngFilePath;       // Absolute path to authentic local PNG (empty if default assets not yet cached)
    bool hasTextureFile = false;
};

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
    SupportedReady = 0,          // Fabric/Forge/NeoForge + CustomSkinLoader installed & enabled
    SupportedNeedsMod = 1,       // Fabric/Forge/NeoForge, compatible, CustomSkinLoader not yet installed
    UnsupportedVanilla = 2,      // Vanilla profile with Experimental Vanilla Skin Support disabled
    DisabledGlobally = 3,        // Disabled in Settings -> Accounts
    DisabledForProfile = 4,      // Disabled in Profile Editor
    NoCustomSkin = 5,            // Active account uses Default skin
    ExperimentalVanillaReady = 6 // Vanilla profile with opt-in Experimental local loopback authlib session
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

    // Official 9 modern Minecraft default characters & exact DefaultPlayerSkin algorithm (v0.3.4)
    static const QVector<DefaultSkinCharacter>& standardDefaultCharacters();
    static bool isValidDefaultCharacterId(const QString& characterId);
    static QString defaultCharacterDisplayName(const QString& characterId);
    static qint32 javaUuidHashCode(const QString& uuidHexOrDashed);
    static AutomaticDefaultSkinSelection automaticDefaultSkinForUuid(const QString& uuidHexOrDashed,
                                                                     const QString& mcVersion = QString());
    static AutomaticDefaultSkinSelection automaticDefaultSkinForUsername(const QString& username,
                                                                         const QString& mcVersion = QString());

    // Authentic default skin extraction from locally installed official Minecraft client JARs
    // (zero proprietary textures bundled in repo; extracted strictly from local/official Minecraft JARs)
    QString defaultSkinFilePath(const QString& characterId, SkinModel model) const;
    int availableDefaultSkinCount() const;
    bool hasAuthenticDefaultSkins() const { return availableDefaultSkinCount() > 0; }
    int extractDefaultSkinsFromClientJar(const QString& clientJarPath, QString* errorOut = nullptr);
    int ensureDefaultSkinsCachedFromLocalJars();
    bool acquireDefaultSkinsFromOfficialMinecraft(MinecraftVersionService* versionService,
                                                  bool offlineMode,
                                                  QString* immediateErrorOut = nullptr);
    void cancelDefaultSkinFetch();
    bool isDefaultSkinFetchActive() const { return m_defaultSkinFetching; }

    // Effective skin resolution for any account (Custom -> StandardDefault -> Automatic Mojang UUID Default)
    EffectiveAccountSkin resolveEffectiveSkin(const Account& account,
                                              const QString& mcVersion = QString()) const;
    EffectiveAccountSkin resolveDefaultSkinSelection(AccountSkinSource source,
                                                     const QString& username,
                                                     const QString& standardCharacterId,
                                                     SkinModel preferredModel,
                                                     const QString& mcVersion = QString()) const;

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
    bool setAccountStandardDefaultSkin(const QString& accountId,
                                       const QString& characterId,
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

    // Evaluate whether a given profile + account can render custom skins in-game (§18-§19, v0.5.3)
    static ProfileSkinSupportReport evaluateProfileSkinSupport(const GameProfile& profile,
                                                               const Account* account,
                                                               const QVector<InstalledContentItem>& installedMods,
                                                               bool globalEnabled,
                                                               bool experimentalVanillaEnabled = false);

    // Synchronize CustomSkinLoader local skin files & optional multiplayer CustomSkinAPI sync URL
    // right before Minecraft launch (never blocks launch fatally).
    bool prepareProfileLaunchSkins(const GameProfile& profile,
                                   const Account* account,
                                   const QVector<InstalledContentItem>& installedMods,
                                   bool globalEnabled,
                                   QString* noteOut = nullptr,
                                   const QString& multiplayerSkinSyncRootUrl = QString()) const;

signals:
    void urlSkinReady(const SkinValidationResult& result);
    void urlSkinFailed(const QString& errorMessage);
    void defaultSkinsUpdated(int extractedCount);
    void defaultSkinsFetchFailed(const QString& errorMessage);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    const DataPaths* m_paths = nullptr;
    AccountRepository* m_accountRepo = nullptr;
    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_urlReply;
    QByteArray m_urlBuffer;

    // Official Minecraft default-skin extraction via existing DownloadManager (when no local JAR exists yet)
    bool m_defaultSkinFetching = false;
    QPointer<QNetworkReply> m_defaultMetaReply;
    DownloadManager* m_defaultJarDownloader = nullptr;
    QString m_pendingDefaultJarPath;
};

} // namespace hiko
