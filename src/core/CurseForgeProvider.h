#pragma once

#include "ContentProvider.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>

namespace hiko {

// Legitimate CurseForge Core API v1 provider inside hiko_core (zero Qt6::Widgets).
// Requires a user-configured personal CurseForge API key (never embeds or borrows keys,
// never logs keys, never stores keys in SQLite response caches, and strictly respects
// project allowModDistribution restrictions).
class CurseForgeProvider : public IContentProvider {
    Q_OBJECT
public:
    static constexpr const char* kBaseUrl = "https://api.curseforge.com/v1";
    static constexpr int kMinecraftGameId = 432;

    explicit CurseForgeProvider(ProviderCache* cache, QObject* parent = nullptr);
    ~CurseForgeProvider() override;

    ProviderId id() const override { return ProviderId::CurseForge; }
    ProviderDescriptor descriptor() const override;

    void setOfflineMode(bool offline) override { m_offlineMode = offline; }
    void setApiKey(const QString& apiKey) override;
    bool hasApiKey() const override { return !m_apiKey.isEmpty(); }

    void search(const ProviderSearchQuery& query) override;
    void cancelSearch() override;
    void fetchProjectDetails(const QString& projectId, bool bypassCache = false) override;
    void fetchVersions(const QString& projectId,
                       const QString& mcVersionFilter = QString(),
                       const QString& loaderFilter = QString(),
                       bool bypassCache = false) override;
    void identifyInstalledFiles(const QString& profileId,
                                const QVector<InstalledContentItem>& items) override;
    void testConnection() override;

    // Pure deterministic helpers exposed for unit testing
    static QUrl buildSearchUrl(const ProviderSearchQuery& query);
    static QUrl buildFilesUrl(const QString& modId,
                              const QString& mcVersionFilter = QString(),
                              const QString& loaderFilter = QString());
    static QString sanitizeHtmlDescription(const QString& rawHtml);
    static quint32 computeMurmur2Fingerprint(const QByteArray& rawBytes);
    static quint32 computeFileFingerprint(const QString& filePath);

    static ProviderSearchPage parseSearchResponse(const QByteArray& json,
                                                  const ProviderSearchQuery& query,
                                                  QString* errorOut = nullptr);
    static RemoteProjectDetails parseProjectDetailsResponse(const QByteArray& modJson,
                                                            const QByteArray& descJson = QByteArray(),
                                                            QString* errorOut = nullptr);
    static QVector<RemoteVersionInfo> parseFilesResponse(const QByteArray& filesJson,
                                                         const QString& projectWebsiteUrl = QString(),
                                                         bool projectAllowsDistribution = true,
                                                         QString* errorOut = nullptr);
    static QVector<IdentifiedFileMatch> parseFingerprintsResponse(
        const QByteArray& fpJson,
        const QHash<quint32, InstalledContentItem>& fpToItem);

private:
    QNetworkRequest makeRequest(const QUrl& url) const;
    void emitCachedOrErrorSearch(const ProviderSearchQuery& query,
                                 const CachedApiEntry& cached,
                                 const QString& errMsg,
                                 bool rateLimited,
                                 int retryAfterSec);

    ProviderCache* m_cache = nullptr;
    QNetworkAccessManager m_nam;
    QString m_apiKey;
    bool m_offlineMode = false;
    bool m_destroying = false;
    ProviderRuntimeState m_state = ProviderRuntimeState::RequiresConfiguration;
    QString m_statusMessage = "Requires personal CurseForge API key (configure in Settings -> Content Sources)";
    qint64 m_rateLimitResetMs = 0;

    QPointer<QNetworkReply> m_activeSearchReply;
    quint64 m_activeSearchReqId = 0;
};

} // namespace hiko
