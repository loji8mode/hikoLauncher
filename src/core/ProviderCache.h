#pragma once

#include "ContentProviderModels.h"
#include "Database.h"

#include <QByteArray>
#include <QString>
#include <QVector>

namespace hiko {

struct CachedApiEntry {
    bool found = false;
    bool expired = false;
    QByteArray payload;
    qint64 fetchedAtMs = 0;
    qint64 expiresAtMs = 0;
};

struct VerifiedIdentityLink {
    QString canonicalKey;
    ProviderId providerId = ProviderId::Modrinth;
    QString projectId;
    QString evidenceType;   // "source_repo_url", "artifact_hash", "explicit_upstream_link"
    QString evidenceValue;
};

// Persistent SQLite v4 API cache & verified cross-provider identity store.
// Bounded total cache size, honest expiration tracking, offline-safe reads,
// and never stores authentication credentials.
class ProviderCache {
public:
    static constexpr qint64 kDefaultMaxCacheBytes = 32LL * 1024 * 1024; // 32 MiB
    static constexpr qint64 kSearchTtlMs          = 15LL * 60 * 1000;   // 15 minutes
    static constexpr qint64 kDetailsTtlMs         = 6LL * 60 * 60 * 1000; // 6 hours
    static constexpr qint64 kVersionsTtlMs        = 30LL * 60 * 1000;   // 30 minutes
    static constexpr qint64 kHashLookupTtlMs      = 24LL * 60 * 60 * 1000; // 24 hours

    explicit ProviderCache(Database* db, qint64 maxBytes = kDefaultMaxCacheBytes);

    // Cache read (returns expired entries too with expired=true so offline/fallback preserves data).
    CachedApiEntry get(const QString& cacheKey) const;

    // Cache write (replaces existing entry and enforces maxBytes eviction).
    bool put(const QString& cacheKey,
             ProviderId providerId,
             const QString& kind,
             const QByteArray& payloadJson,
             qint64 ttlMs);

    bool clearAll();
    bool clearForProvider(ProviderId providerId);
    qint64 totalCachedBytes() const;
    int totalEntryCount() const;

    // Provider enable/priority persistence (provider_configs table).
    struct StoredProviderConfig {
        bool found = false;
        bool enabled = true;
        int priority = 1;
    };
    StoredProviderConfig loadProviderConfig(ProviderId id) const;
    bool saveProviderConfig(ProviderId id, bool enabled, int priority);
    bool clearProviderConfigs();

    // Conservative verified cross-provider project identity links.
    bool upsertIdentityLink(const VerifiedIdentityLink& link);
    QVector<VerifiedIdentityLink> findLinkedProjects(ProviderId providerId, const QString& projectId) const;
    QVector<VerifiedIdentityLink> findByCanonicalKey(const QString& canonicalKey) const;

private:
    void enforceSizeBound();

    Database* m_db = nullptr;
    qint64 m_maxBytes = kDefaultMaxCacheBytes;
};

} // namespace hiko
