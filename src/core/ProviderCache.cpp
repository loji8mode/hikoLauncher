#include "ProviderCache.h"

#include <QDateTime>
#include <QSqlError>
#include <QSqlQuery>

namespace hiko {

ProviderCache::ProviderCache(Database* db, qint64 maxBytes)
    : m_db(db), m_maxBytes(qMax<qint64>(256 * 1024, maxBytes)) {}

CachedApiEntry ProviderCache::get(const QString& cacheKey) const {
    CachedApiEntry out;
    if (!m_db || !m_db->isOpen() || cacheKey.isEmpty()) return out;

    QSqlQuery q(m_db->connection());
    q.prepare("SELECT payload_json, fetched_at_ms, expires_at_ms FROM provider_api_cache WHERE cache_key = ?");
    q.addBindValue(cacheKey);
    if (!q.exec() || !q.next()) return out;

    out.found = true;
    out.payload = q.value(0).toString().toUtf8();
    out.fetchedAtMs = q.value(1).toLongLong();
    out.expiresAtMs = q.value(2).toLongLong();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    out.expired = (out.expiresAtMs > 0 && now > out.expiresAtMs);
    return out;
}

bool ProviderCache::put(const QString& cacheKey,
                        ProviderId providerId,
                        const QString& kind,
                        const QByteArray& payloadJson,
                        qint64 ttlMs) {
    if (!m_db || !m_db->isOpen() || cacheKey.isEmpty()) return false;
    if (payloadJson.size() > 4 * 1024 * 1024) return false; // Bound single cache item to 4 MiB

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 expires = now + qMax<qint64>(1000, ttlMs);

    QSqlQuery q(m_db->connection());
    q.prepare("INSERT INTO provider_api_cache "
              "(cache_key, provider_id, kind, payload_json, fetched_at_ms, expires_at_ms, size_bytes) "
              "VALUES (?, ?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(cache_key) DO UPDATE SET "
              "payload_json = excluded.payload_json, "
              "fetched_at_ms = excluded.fetched_at_ms, "
              "expires_at_ms = excluded.expires_at_ms, "
              "size_bytes = excluded.size_bytes");
    q.addBindValue(cacheKey);
    q.addBindValue(providerIdKey(providerId));
    q.addBindValue(kind);
    q.addBindValue(QString::fromUtf8(payloadJson));
    q.addBindValue(now);
    q.addBindValue(expires);
    q.addBindValue(static_cast<qint64>(payloadJson.size()));
    if (!q.exec()) return false;

    enforceSizeBound();
    return true;
}

void ProviderCache::enforceSizeBound() {
    if (!m_db || !m_db->isOpen()) return;
    const qint64 total = totalCachedBytes();
    if (total <= m_maxBytes) return;

    // Delete oldest entries until under 80% of cap
    const qint64 target = (m_maxBytes * 4) / 5;
    qint64 cur = total;
    QSqlQuery sel(m_db->connection());
    if (!sel.exec("SELECT cache_key, size_bytes FROM provider_api_cache ORDER BY fetched_at_ms ASC")) return;

    QStringList toDelete;
    while (sel.next() && cur > target) {
        toDelete << sel.value(0).toString();
        cur -= sel.value(1).toLongLong();
    }
    if (toDelete.isEmpty()) return;

    if (!m_db->beginTransaction()) return;
    QSqlQuery del(m_db->connection());
    del.prepare("DELETE FROM provider_api_cache WHERE cache_key = ?");
    for (const QString& k : toDelete) {
        del.addBindValue(k);
        del.exec();
    }
    if (!m_db->commitTransaction()) m_db->rollbackTransaction();
}

bool ProviderCache::clearAll() {
    if (!m_db || !m_db->isOpen()) return false;
    QSqlQuery q(m_db->connection());
    return q.exec("DELETE FROM provider_api_cache");
}

bool ProviderCache::clearForProvider(ProviderId providerId) {
    if (!m_db || !m_db->isOpen()) return false;
    QSqlQuery q(m_db->connection());
    q.prepare("DELETE FROM provider_api_cache WHERE provider_id = ?");
    q.addBindValue(providerIdKey(providerId));
    return q.exec();
}

qint64 ProviderCache::totalCachedBytes() const {
    if (!m_db || !m_db->isOpen()) return 0;
    QSqlQuery q(m_db->connection());
    if (q.exec("SELECT COALESCE(SUM(size_bytes), 0) FROM provider_api_cache") && q.next()) {
        return q.value(0).toLongLong();
    }
    return 0;
}

int ProviderCache::totalEntryCount() const {
    if (!m_db || !m_db->isOpen()) return 0;
    QSqlQuery q(m_db->connection());
    if (q.exec("SELECT COUNT(*) FROM provider_api_cache") && q.next()) {
        return q.value(0).toInt();
    }
    return 0;
}

ProviderCache::StoredProviderConfig ProviderCache::loadProviderConfig(ProviderId id) const {
    StoredProviderConfig res;
    if (!m_db || !m_db->isOpen()) return res;
    QSqlQuery q(m_db->connection());
    q.prepare("SELECT enabled, priority FROM provider_configs WHERE provider_id = ?");
    q.addBindValue(providerIdKey(id));
    if (q.exec() && q.next()) {
        res.found = true;
        res.enabled = q.value(0).toInt() != 0;
        res.priority = q.value(1).toInt();
    }
    return res;
}

bool ProviderCache::saveProviderConfig(ProviderId id, bool enabled, int priority) {
    if (!m_db || !m_db->isOpen()) return false;
    QSqlQuery q(m_db->connection());
    q.prepare("INSERT INTO provider_configs(provider_id, enabled, priority, updated_at) VALUES (?, ?, ?, ?) "
              "ON CONFLICT(provider_id) DO UPDATE SET enabled = excluded.enabled, priority = excluded.priority, updated_at = excluded.updated_at");
    q.addBindValue(providerIdKey(id));
    q.addBindValue(enabled ? 1 : 0);
    q.addBindValue(priority);
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return q.exec();
}

bool ProviderCache::clearProviderConfigs() {
    if (!m_db || !m_db->isOpen()) return false;
    QSqlQuery q(m_db->connection());
    return q.exec("DELETE FROM provider_configs");
}

bool ProviderCache::upsertIdentityLink(const VerifiedIdentityLink& link) {
    if (!m_db || !m_db->isOpen() || link.canonicalKey.isEmpty() || link.projectId.isEmpty()) return false;
    QSqlQuery q(m_db->connection());
    q.prepare("INSERT INTO project_identity_links "
              "(canonical_key, provider_id, project_id, evidence_type, evidence_value, created_at) "
              "VALUES (?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(provider_id, project_id) DO UPDATE SET "
              "canonical_key = excluded.canonical_key, "
              "evidence_type = excluded.evidence_type, "
              "evidence_value = excluded.evidence_value");
    q.addBindValue(link.canonicalKey);
    q.addBindValue(providerIdKey(link.providerId));
    q.addBindValue(link.projectId);
    q.addBindValue(link.evidenceType);
    q.addBindValue(link.evidenceValue);
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return q.exec();
}

QVector<VerifiedIdentityLink> ProviderCache::findLinkedProjects(ProviderId providerId, const QString& projectId) const {
    if (!m_db || !m_db->isOpen() || projectId.isEmpty()) return {};
    QSqlQuery q(m_db->connection());
    q.prepare("SELECT canonical_key FROM project_identity_links WHERE provider_id = ? AND project_id = ?");
    q.addBindValue(providerIdKey(providerId));
    q.addBindValue(projectId);
    if (!q.exec() || !q.next()) return {};
    return findByCanonicalKey(q.value(0).toString());
}

QVector<VerifiedIdentityLink> ProviderCache::findByCanonicalKey(const QString& canonicalKey) const {
    QVector<VerifiedIdentityLink> out;
    if (!m_db || !m_db->isOpen() || canonicalKey.isEmpty()) return out;
    QSqlQuery q(m_db->connection());
    q.prepare("SELECT canonical_key, provider_id, project_id, evidence_type, evidence_value "
              "FROM project_identity_links WHERE canonical_key = ?");
    q.addBindValue(canonicalKey);
    if (!q.exec()) return out;
    while (q.next()) {
        ProviderId pid = ProviderId::Modrinth;
        if (!providerIdFromKey(q.value(1).toString(), &pid)) continue;
        VerifiedIdentityLink l;
        l.canonicalKey = q.value(0).toString();
        l.providerId = pid;
        l.projectId = q.value(2).toString();
        l.evidenceType = q.value(3).toString();
        l.evidenceValue = q.value(4).toString();
        out.push_back(std::move(l));
    }
    return out;
}

} // namespace hiko
