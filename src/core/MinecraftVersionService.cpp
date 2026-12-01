#include "MinecraftVersionService.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>

namespace hiko {

static VersionCategory categoryFromMojangType(const QString& type) {
    if (type == "release") return VersionCategory::Release;
    if (type == "snapshot") return VersionCategory::Snapshot;
    return VersionCategory::Historical; // old_beta, old_alpha
}

MinecraftVersionService::MinecraftVersionService(Database* db, const DataPaths* paths, QObject* parent)
    : QObject(parent), m_db(db), m_paths(paths) {}

MinecraftVersionService::~MinecraftVersionService() {
    cancelActiveFetch();
}

bool MinecraftVersionService::parseAndValidateManifest(const QByteArray& rawJson,
                                                       ManifestParseResult* out,
                                                       QString* errorOut) {
    if (rawJson.trimmed().isEmpty()) {
        if (errorOut) *errorOut = "Empty manifest response.";
        return false;
    }

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QString("Malformed JSON manifest: %1").arg(pe.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    if (!root.contains("versions") || !root.value("versions").isArray()) {
        if (errorOut) *errorOut = "Manifest missing required 'versions' array.";
        return false;
    }

    const QJsonArray arr = root.value("versions").toArray();
    if (arr.isEmpty()) {
        if (errorOut) *errorOut = "Manifest 'versions' array is empty.";
        return false;
    }

    ManifestParseResult parsed;
    if (root.value("latest").isObject()) {
        const QJsonObject lat = root.value("latest").toObject();
        parsed.latestRelease = lat.value("release").toString().trimmed();
        parsed.latestSnapshot = lat.value("snapshot").toString().trimmed();
    }

    parsed.versions.reserve(arr.size());
    for (const QJsonValue& val : arr) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        const QString id = obj.value("id").toString().trimmed();
        const QString type = obj.value("type").toString().trimmed();
        const QString url = obj.value("url").toString().trimmed();
        const QString relTime = obj.value("releaseTime").toString().trimmed();
        const QString updTime = obj.value("time").toString().trimmed();
        const QString sha1 = obj.value("sha1").toString().trimmed();

        if (id.isEmpty() || url.isEmpty() || relTime.isEmpty()) continue;
        if (type != "release" && type != "snapshot" && type != "old_beta" && type != "old_alpha") continue;
        const QUrl parsedUrl(url);
        if (!parsedUrl.isValid() || parsedUrl.scheme() != "https") continue;

        MinecraftVersionEntry entry;
        entry.id = id;
        entry.type = type;
        entry.category = categoryFromMojangType(type);
        entry.url = url;
        entry.releaseTime = relTime;
        entry.releaseDateShort = relTime.left(10);
        entry.updatedTime = updTime;
        entry.sha1 = sha1;
        entry.complianceLevel = obj.value("complianceLevel").toInt(0);
        parsed.versions.push_back(entry);
    }

    if (parsed.versions.isEmpty()) {
        if (errorOut) *errorOut = "Manifest contained no valid Minecraft version entries.";
        return false;
    }

    if (out) *out = std::move(parsed);
    return true;
}

bool MinecraftVersionService::loadFromCache() {
    m_versions.clear();
    m_latestRelease.clear();
    m_latestSnapshot.clear();
    m_lastFetchedAt.clear();

    // 1. Primary cache: SQLite mc_versions table
    if (m_db && m_db->isOpen()) {
        QSqlQuery q(m_db->connection());
        if (q.exec("SELECT id, type, url, release_time, updated_time, sha1, compliance_level "
                   "FROM mc_versions ORDER BY sort_order ASC")) {
            while (q.next()) {
                MinecraftVersionEntry e;
                e.id = q.value(0).toString();
                e.type = q.value(1).toString();
                e.category = categoryFromMojangType(e.type);
                e.url = q.value(2).toString();
                e.releaseTime = q.value(3).toString();
                e.releaseDateShort = e.releaseTime.left(10);
                e.updatedTime = q.value(4).toString();
                e.sha1 = q.value(5).toString();
                e.complianceLevel = q.value(6).toInt();
                m_versions.push_back(e);
            }
        }
        m_latestRelease = m_db->getMetadataValue("mojang_latest_release");
        m_latestSnapshot = m_db->getMetadataValue("mojang_latest_snapshot");
        m_lastFetchedAt = m_db->getMetadataValue("mojang_manifest_last_fetch");
    }

    // 2. Fallback: raw JSON cache file (e.g., if SQLite was empty or unavailable)
    if (m_versions.isEmpty() && m_paths) {
        QFile f(m_paths->manifestCacheFilePath());
        if (f.exists() && f.open(QIODevice::ReadOnly)) {
            ManifestParseResult parsed;
            if (parseAndValidateManifest(f.readAll(), &parsed)) {
                m_versions = std::move(parsed.versions);
                m_latestRelease = parsed.latestRelease;
                m_latestSnapshot = parsed.latestSnapshot;
                if (m_lastFetchedAt.isEmpty()) {
                    m_lastFetchedAt = f.fileTime(QFileDevice::FileModificationTime).toUTC().toString(Qt::ISODate);
                }
            }
        }
    }

    if (!m_versions.isEmpty()) {
        m_state = MetadataFetchState::ReadyCached;
        emit versionsChanged();
        emit stateChanged(m_state);
        return true;
    }

    m_state = MetadataFetchState::Idle;
    emit stateChanged(m_state);
    return false;
}

bool MinecraftVersionService::saveToDatabase(const ManifestParseResult& parsed,
                                             const QString& timestampIso,
                                             QString* errorOut) {
    if (!m_db || !m_db->isOpen()) return true; // Non-fatal if DB unavailable; file cache still works

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Could not start transaction for version metadata cache.";
        return false;
    }

    QSqlDatabase db = m_db->connection();
    QSqlQuery clearQ(db);
    if (!clearQ.exec("DELETE FROM mc_versions")) {
        if (errorOut) *errorOut = clearQ.lastError().text();
        m_db->rollbackTransaction();
        return false;
    }

    QSqlQuery ins(db);
    ins.prepare("INSERT INTO mc_versions(id, type, url, release_time, updated_time, sha1, compliance_level, sort_order) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?)");

    auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
    for (int i = 0; i < parsed.versions.size(); ++i) {
        const auto& v = parsed.versions[i];
        ins.addBindValue(nonNull(v.id));
        ins.addBindValue(nonNull(v.type));
        ins.addBindValue(nonNull(v.url));
        ins.addBindValue(nonNull(v.releaseTime));
        ins.addBindValue(nonNull(v.updatedTime));
        ins.addBindValue(nonNull(v.sha1));
        ins.addBindValue(v.complianceLevel);
        ins.addBindValue(i);
        if (!ins.exec()) {
            if (errorOut) *errorOut = ins.lastError().text();
            m_db->rollbackTransaction();
            return false;
        }
    }

    m_db->setMetadataValue("mojang_latest_release", parsed.latestRelease);
    m_db->setMetadataValue("mojang_latest_snapshot", parsed.latestSnapshot);
    m_db->setMetadataValue("mojang_manifest_last_fetch", timestampIso);
    m_db->setMetadataValue("mojang_manifest_source", m_manifestUrl);

    if (!m_db->commitTransaction()) {
        if (errorOut) *errorOut = "Failed to commit version metadata transaction.";
        m_db->rollbackTransaction();
        return false;
    }
    return true;
}

void MinecraftVersionService::saveRawCacheFile(const QByteArray& rawJson) {
    if (!m_paths) return;
    QDir().mkpath(m_paths->cacheDir());
    QSaveFile f(m_paths->manifestCacheFilePath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(rawJson);
        f.commit();
    }
}

bool MinecraftVersionService::ingestManifestJson(const QByteArray& rawJson,
                                                 const QString& sourceLabel,
                                                 QString* errorOut) {
    ManifestParseResult parsed;
    QString parseErr;
    if (!parseAndValidateManifest(rawJson, &parsed, &parseErr)) {
        // Strictly preserve previous valid cache!
        m_lastError = parseErr;
        m_state = m_versions.isEmpty() ? MetadataFetchState::ErrorNoCache : MetadataFetchState::ErrorWithCache;
        if (errorOut) *errorOut = parseErr;
        emit logMessage(LogSeverity::Warning, "Metadata",
                        QString("Rejected invalid Minecraft version manifest from %1 (%2). Previous cache preserved.")
                            .arg(sourceLabel, parseErr));
        emit stateChanged(m_state);
        return false;
    }

    const QString nowIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QString dbErr;
    if (!saveToDatabase(parsed, nowIso, &dbErr)) {
        emit logMessage(LogSeverity::Warning, "Metadata",
                        QString("Version manifest parsed but SQLite cache write failed: %1").arg(dbErr));
    }
    saveRawCacheFile(rawJson);

    m_versions = std::move(parsed.versions);
    m_latestRelease = parsed.latestRelease;
    m_latestSnapshot = parsed.latestSnapshot;
    m_lastFetchedAt = nowIso;
    m_lastError.clear();
    m_state = MetadataFetchState::ReadyLive;

    emit logMessage(LogSeverity::Info, "Metadata",
                    QString("Retrieved %1 official Minecraft Java Edition versions (latest release: %2) from %3.")
                        .arg(m_versions.size())
                        .arg(m_latestRelease.isEmpty() ? "unknown" : m_latestRelease, sourceLabel));
    emit versionsChanged();
    emit stateChanged(m_state);
    return true;
}

void MinecraftVersionService::refresh(bool offlineMode, bool force) {
    if (offlineMode) {
        cancelActiveFetch();
        m_lastError.clear();
        m_state = m_versions.isEmpty() ? MetadataFetchState::OfflineNoCache : MetadataFetchState::OfflineCached;
        emit stateChanged(m_state);
        return;
    }

    if (!force && !m_versions.isEmpty() && isCacheFresh()) {
        m_state = MetadataFetchState::ReadyCached;
        emit stateChanged(m_state);
        return;
    }

    cancelActiveFetch();
    m_lastError.clear();
    m_state = MetadataFetchState::Loading;
    emit stateChanged(m_state);

    QNetworkRequest req{QUrl(m_manifestUrl)};
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.2.0 (Linux; Qt6)");
    req.setTransferTimeout(12000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_nam.get(req);
    m_activeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const bool wasCurrent = (m_activeReply == reply);
        if (wasCurrent) m_activeReply = nullptr;

        if (reply->error() == QNetworkReply::OperationCanceledError) {
            reply->deleteLater();
            return;
        }

        if (reply->error() != QNetworkReply::NoError) {
            const QString errStr = reply->errorString();
            reply->deleteLater();
            m_lastError = errStr;
            m_state = m_versions.isEmpty() ? MetadataFetchState::ErrorNoCache : MetadataFetchState::ErrorWithCache;
            emit logMessage(LogSeverity::Warning, "Metadata",
                            QString("Failed to fetch Mojang version manifest (%1). %2")
                                .arg(errStr, m_versions.isEmpty() ? "No cached metadata available." : "Preserved previous cached metadata."));
            emit stateChanged(m_state);
            return;
        }

        const QByteArray payload = reply->readAll();
        reply->deleteLater();
        ingestManifestJson(payload, "Mojang version_manifest_v2");
    });
}

void MinecraftVersionService::cancelActiveFetch() {
    if (m_activeReply) {
        QNetworkReply* r = m_activeReply;
        m_activeReply = nullptr;
        r->abort();
        r->deleteLater();
    }
}

void MinecraftVersionService::setOfflineState(bool offlineMode) {
    if (offlineMode) {
        cancelActiveFetch();
        m_state = m_versions.isEmpty() ? MetadataFetchState::OfflineNoCache : MetadataFetchState::OfflineCached;
        emit stateChanged(m_state);
    } else {
        m_state = m_versions.isEmpty() ? MetadataFetchState::Idle : MetadataFetchState::ReadyCached;
        emit stateChanged(m_state);
    }
}

const MinecraftVersionEntry* MinecraftVersionService::findVersion(const QString& id) const {
    for (const auto& v : m_versions) {
        if (v.id == id) return &v;
    }
    return nullptr;
}

bool MinecraftVersionService::isCacheFresh(int maxAgeSeconds) const {
    if (m_lastFetchedAt.isEmpty()) return false;
    const QDateTime dt = QDateTime::fromString(m_lastFetchedAt, Qt::ISODate);
    if (!dt.isValid()) return false;
    return dt.secsTo(QDateTime::currentDateTimeUtc()) < maxAgeSeconds;
}

QString MinecraftVersionService::statusSummary() const {
    switch (m_state) {
        case MetadataFetchState::Idle:
            return "No version metadata loaded";
        case MetadataFetchState::Loading:
            return m_versions.isEmpty() ? "Fetching official Minecraft versions..."
                                        : QString("Refreshing... (%1 cached)").arg(m_versions.size());
        case MetadataFetchState::ReadyLive:
            return QString("Online • %1 versions (Latest %2)").arg(m_versions.size()).arg(m_latestRelease);
        case MetadataFetchState::ReadyCached:
            return QString("Cached • %1 versions (Updated %2)").arg(m_versions.size()).arg(m_lastFetchedAt.left(10));
        case MetadataFetchState::OfflineCached:
            return QString("Offline Cache • %1 versions").arg(m_versions.size());
        case MetadataFetchState::OfflineNoCache:
            return "Offline • No cached version metadata";
        case MetadataFetchState::ErrorWithCache:
            return QString("Refresh failed — using %1 cached versions").arg(m_versions.size());
        case MetadataFetchState::ErrorNoCache:
            return "Failed to load version metadata";
    }
    return {};
}

} // namespace hiko
