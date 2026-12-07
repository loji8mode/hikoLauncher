#pragma once

#include "ContentInstallService.h"
#include "ContentProvider.h"
#include "ContentTransactionService.h"
#include "CurseForgeProvider.h"
#include "ModrinthProvider.h"
#include "ProviderCache.h"
#include "RemoteMediaCache.h"
#include "RepoDirectProvider.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVector>

namespace hiko {

struct UnifiedSearchResult {
    quint64 requestId = 0;
    ProviderSearchQuery query;
    QVector<RemoteProjectSummary> items;
    int totalHits = 0;
    bool ok = false;
    bool cancelled = false;
    bool timedOut = false;
    bool unsupported = false;
    SearchTerminalState terminalState = SearchTerminalState::Failed;
    bool fromCache = false;
    bool cacheExpired = false;
    bool anyRateLimited = false;
    bool hasMore = false;
    QStringList providerNotices; // Per-provider warnings, offline cache notices, or partial failures
    QString errorMessage;        // Non-empty when all queried providers failed
};

// Coordinates unified multi-provider search, details, versions, media cache,
// hash identification, and installation inside hiko_core (zero Qt6::Widgets).
class ContentBrowserManager : public QObject {
    Q_OBJECT
public:
    ContentBrowserManager(Database* db,
                          const DataPaths* paths,
                          ProfileRepository* profileRepo,
                          InstalledContentService* contentService,
                          QObject* parent = nullptr);

    ProviderCache& cache() { return m_cache; }
    const ProviderCache& cache() const { return m_cache; }

    RemoteMediaCache& mediaCache() { return m_mediaCache; }
    const RemoteMediaCache& mediaCache() const { return m_mediaCache; }

    ContentProviderRegistry& registry() { return m_registry; }
    const ContentProviderRegistry& registry() const { return m_registry; }

    ContentInstallService& installService() { return m_installService; }
    const ContentInstallService& installService() const { return m_installService; }

    ContentTransactionService& transactionService() { return m_transactionService; }
    const ContentTransactionService& transactionService() const { return m_transactionService; }

    void setOfflineMode(bool offline);
    bool isOfflineMode() const { return m_offlineMode; }

    // Unified asynchronous search across all enabled search-capable providers (or explicit subset).
    // Returns monotonically increasing requestId; cancels any previous search.
    quint64 search(const ProviderSearchQuery& query);
    void cancelSearch();
    quint64 activeSearchRequestId() const { return m_activeRequestId; }
    void setSearchDeadlineMs(int ms) { m_searchDeadlineMs = qBound(100, ms, 60000); }
    int searchDeadlineMs() const { return m_searchDeadlineMs; }
    void registerCustomProvider(IContentProvider* prov) {
        m_registry.registerProvider(prov);
        wireProviderSignals(prov);
    }

    void fetchProjectDetails(ProviderId pid, const QString& projectId, bool bypassCache = false);
    void fetchVersions(ProviderId pid,
                       const QString& projectId,
                       const QString& mcVersionFilter = QString(),
                       const QString& loaderFilter = QString(),
                       bool bypassCache = false);
    void testProviderConnection(ProviderId pid);

    // Hash-based identification of locally installed profile files (Modrinth SHA-512 / CurseForge Murmur2).
    void identifyInstalledContent(const QString& profileId);

    // Clear SQLite API cache and disk remote media cache.
    void clearAllCaches();

    // Helpers for GUI cards & install confirmation
    bool isRemoteProjectInstalled(const QString& profileId,
                                  const RemoteProjectSummary& project,
                                  QString* installedVersionOut = nullptr,
                                  bool* verifiedProviderMatchOut = nullptr) const;
    static int selectBestVersionIndex(const QVector<RemoteVersionInfo>& versions,
                                      const GameProfile* profile,
                                      ContentType contentType);

signals:
    void searchStarted(quint64 requestId);
    void unifiedSearchFinished(const UnifiedSearchResult& result);
    void projectDetailsFinished(ProviderId providerId,
                                const QString& projectId,
                                const RemoteProjectDetails& details,
                                const QString& errorMessage);
    void versionsFinished(ProviderId providerId,
                          const QString& projectId,
                          const QVector<RemoteVersionInfo>& versions,
                          bool fromCache,
                          bool cacheExpired,
                          const QString& errorMessage);
    void connectionTestFinished(const ProviderConnectionTestResult& result);
    void installedAttributionUpdated(const QString& profileId, int matchedCount);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private slots:
    void onProviderSearchFinished(const ProviderSearchPage& page);
    void onProviderFilesIdentified(ProviderId providerId,
                                   const QString& profileId,
                                   const QVector<IdentifiedFileMatch>& matches);

private:
    void wireProviderSignals(IContentProvider* prov);
    void finalizePendingSearch();
    void onSearchDeadlineExpired();
    void emitTerminalResultQueued(const UnifiedSearchResult& res);

    Database* m_db = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    InstalledContentService* m_contentService = nullptr;

    ProviderCache m_cache;
    RemoteMediaCache m_mediaCache;
    ContentProviderRegistry m_registry;
    ContentInstallService m_installService;
    ContentTransactionService m_transactionService;

    bool m_offlineMode = false;
    quint64 m_nextRequestId = 1;
    quint64 m_activeRequestId = 0;

    // Pending search aggregation with strict overall deadline guard
    ProviderSearchQuery m_pendingQuery;
    QSet<int> m_pendingProviders;
    QVector<ProviderSearchPage> m_receivedPages;
    QTimer m_searchDeadlineTimer;
    int m_searchDeadlineMs = 16000;
};

} // namespace hiko
