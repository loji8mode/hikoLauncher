#pragma once

#include "ContentProvider.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>

namespace hiko {

// Real Modrinth API v2 content provider inside hiko_core (zero Qt6::Widgets).
// Supports Mods, Resource Packs, Shader Packs, Data Packs, and Modpacks (browsing/details;
// modpack installation deferred to Milestone 3.2), plus SHA-512/SHA-1 batch file identification.
class ModrinthProvider : public IContentProvider {
    Q_OBJECT
public:
    static constexpr const char* kBaseUrl = "https://api.modrinth.com/v2";

    explicit ModrinthProvider(ProviderCache* cache, QObject* parent = nullptr);
    ~ModrinthProvider() override;

    ProviderId id() const override { return ProviderId::Modrinth; }
    ProviderDescriptor descriptor() const override;

    void setOfflineMode(bool offline) override { m_offlineMode = offline; }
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

    // Batched, ProviderCache-backed lookups for scalable mod classification (Milestone 4.1A, §§7, 21).
    // Chunked into batches of <=100 per HTTP request; warm & offline runs make 0 network requests.
    void fetchVersionFilesBySha512Batch(const QStringList& sha512Hashes,
                                        bool bypassCache = false);
    void fetchProjectsBatch(const QStringList& projectIds,
                            bool bypassCache = false);

    // Pure deterministic helpers exposed for unit testing
    static QUrl buildSearchUrl(const ProviderSearchQuery& query);
    static QUrl buildVersionsUrl(const QString& projectId,
                                 const QString& mcVersionFilter = QString(),
                                 const QString& loaderFilter = QString());
    static QUrl buildProjectsBatchUrl(const QStringList& projectIds);
    static ProviderSearchPage parseSearchResponse(const QByteArray& json,
                                                  const ProviderSearchQuery& query,
                                                  QString* errorOut = nullptr);
    static RemoteProjectDetails parseProjectDetailsResponse(const QByteArray& projectJson,
                                                            const QByteArray& membersJson = QByteArray(),
                                                            QString* errorOut = nullptr);
    static QHash<QString, RemoteProjectSummary> parseProjectsBatchResponse(const QByteArray& projectsJson);
    static QHash<QString, RemoteVersionInfo> parseVersionFilesDetailedResponse(const QByteArray& versionFilesJson);
    static QVector<RemoteVersionInfo> parseVersionsResponse(const QByteArray& versionsJson,
                                                            const QString& fallbackProjectId = QString(),
                                                            QString* errorOut = nullptr);
    static QVector<IdentifiedFileMatch> parseVersionFilesHashResponse(
        const QByteArray& versionFilesJson,
        const QHash<QString, InstalledContentItem>& hashToItem);

signals:
    void versionFilesBatchFinished(const QHash<QString, RemoteVersionInfo>& bySha512,
                                   int networkRequestsMade,
                                   bool usedCache,
                                   const QString& notice);
    void projectsBatchFinished(const QHash<QString, RemoteProjectSummary>& byProjectId,
                               int networkRequestsMade,
                               bool usedCache,
                               const QString& notice);

private:
    QNetworkRequest makeRequest(const QUrl& url) const;
    void updateRateLimitFromReply(QNetworkReply* reply);
    void emitCachedOrErrorSearch(const ProviderSearchQuery& query,
                                 const CachedApiEntry& cached,
                                 const QString& errMsg,
                                 bool rateLimited,
                                 int retryAfterSec);

    ProviderCache* m_cache = nullptr;
    QNetworkAccessManager m_nam;
    bool m_offlineMode = false;
    bool m_destroying = false;
    ProviderRuntimeState m_state = ProviderRuntimeState::Enabled;
    QString m_statusMessage = "Ready (Official Modrinth API v2)";
    qint64 m_rateLimitResetMs = 0;

    QPointer<QNetworkReply> m_activeSearchReply;
    quint64 m_activeSearchReqId = 0;
};

} // namespace hiko
