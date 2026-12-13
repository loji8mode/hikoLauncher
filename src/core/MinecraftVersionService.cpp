#include "MinecraftVersionService.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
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
        loadJavaRequirementsFromDatabase();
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
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0 (Linux; Qt6)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    auto* getter = new RetryingHttpGet(&m_nam, this);
    m_manifestGet = getter;

    connect(getter, &RetryingHttpGet::retryScheduled, this, [this](int, int, int, const QString& status) {
        emit logMessage(LogSeverity::Warning, "Metadata", status);
    });
    connect(getter, &RetryingHttpGet::finished, this,
            [this, getter](bool ok, const QByteArray& payload, int, QNetworkReply::NetworkError netErr, const QString& errStr) {
        if (m_manifestGet == getter) m_manifestGet = nullptr;
        getter->deleteLater();

        if (netErr == QNetworkReply::OperationCanceledError) {
            return;
        }
        if (!ok) {
            m_lastError = errStr;
            m_state = m_versions.isEmpty() ? MetadataFetchState::ErrorNoCache : MetadataFetchState::ErrorWithCache;
            emit logMessage(LogSeverity::Warning, "Metadata",
                            QString("Failed to fetch Mojang version manifest (%1). %2")
                                .arg(errStr, m_versions.isEmpty() ? "No cached metadata available." : "Preserved previous cached metadata."));
            emit stateChanged(m_state);
            return;
        }

        ingestManifestJson(payload, "Mojang version_manifest_v2");
    });

    NetworkRetryConfig cfg = m_retryConfig;
    cfg.transferTimeoutMs = 12000;
    getter->start(req, QStringLiteral("Mojang version manifest"), cfg);
}

void MinecraftVersionService::cancelActiveFetch() {
    if (m_manifestGet) {
        RetryingHttpGet* g = m_manifestGet;
        m_manifestGet = nullptr;
        g->cancel();
        g->deleteLater();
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

static MinecraftJavaRequirement buildReqFromMajor(const QString& mcVersionId,
                                                  int major,
                                                  const QString& component,
                                                  JavaRequirementSource source) {
    MinecraftJavaRequirement req;
    req.mcVersionId = mcVersionId;
    req.component = component;
    req.source = source;

    if (major <= 8) {
        // Legacy Minecraft (<= 1.16.5 / LaunchWrapper / LWJGL 2) requires Java 8 specifically
        req.recommendedMajor = 8;
        req.minMajor = 8;
        req.maxMajor = 8;
    } else if (major == 16) {
        req.recommendedMajor = 17;
        req.minMajor = 16;
        req.maxMajor = 21;
    } else if (major == 17) {
        req.recommendedMajor = 17;
        req.minMajor = 17;
        req.maxMajor = 21;
    } else if (major == 21) {
        req.recommendedMajor = 21;
        req.minMajor = 21;
        req.maxMajor = 25;
    } else {
        // Modern 25+ or future Mojang major requirements — exact major preferred (do not assume newest works)
        req.recommendedMajor = major;
        req.minMajor = major;
        req.maxMajor = major;
    }

    const QString srcLabel = (source == JavaRequirementSource::MojangMetadata)
                                 ? "Official Mojang metadata"
                                 : "Fallback compatibility rule";
    if (req.minMajor == req.maxMajor) {
        req.summary = QString("Requires Java %1 (%2)").arg(req.recommendedMajor).arg(srcLabel);
    } else {
        req.summary = QString("Recommends Java %1 (compatible: %2–%3; %4)")
                          .arg(req.recommendedMajor)
                          .arg(req.minMajor)
                          .arg(req.maxMajor)
                          .arg(srcLabel);
    }
    return req;
}

bool MinecraftVersionService::parseVersionPackageJavaRequirement(const QByteArray& rawJson,
                                                                 const QString& mcVersionId,
                                                                 MinecraftJavaRequirement* out,
                                                                 QString* errorOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid Minecraft version package JSON: " + pe.errorString();
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonObject jv = root.value("javaVersion").toObject();
    const int major = jv.value("majorVersion").toInt(0);
    if (major <= 0 || major > 99) {
        if (errorOut) *errorOut = "Package JSON does not contain a valid javaVersion.majorVersion field.";
        return false;
    }

    const QString component = jv.value("component").toString().trimmed();
    if (out) {
        *out = buildReqFromMajor(mcVersionId, major, component, JavaRequirementSource::MojangMetadata);
    }
    return true;
}

MinecraftJavaRequirement MinecraftVersionService::fallbackJavaRequirement(const QString& mcVersionId, LoaderType loader) {
    Q_UNUSED(loader); // Reserved for Milestone 2.3 loader-specific Java constraints
    const QString v = mcVersionId.trimmed();

    // Parse major.minor(.patch) numeric releases
    static const QRegularExpression relRx(QStringLiteral("^(\\d+)\\.(\\d+)(?:\\.(\\d+))?"));
    const QRegularExpressionMatch m = relRx.match(v);
    if (m.hasMatch()) {
        const int a = m.captured(1).toInt();
        const int b = m.captured(2).toInt();
        const int c = m.captured(3).isEmpty() ? 0 : m.captured(3).toInt();

        if (a >= 26) {
            // Minecraft 2026+ releases (26.x) use Java 25 (java-runtime-epsilon)
            return buildReqFromMajor(v, 25, "java-runtime-epsilon", JavaRequirementSource::FallbackRule);
        }
        if (a == 1) {
            if (b >= 21 || (b == 20 && c >= 5)) {
                return buildReqFromMajor(v, 21, "java-runtime-delta", JavaRequirementSource::FallbackRule);
            }
            if (b >= 18) {
                return buildReqFromMajor(v, 17, "java-runtime-gamma", JavaRequirementSource::FallbackRule);
            }
            if (b == 17) {
                return buildReqFromMajor(v, 16, "java-runtime-alpha", JavaRequirementSource::FallbackRule);
            }
            // 1.16.5 and earlier (including 1.12.2, 1.8.9, 1.7.10, etc.)
            return buildReqFromMajor(v, 8, "jre-legacy", JavaRequirementSource::FallbackRule);
        }
    }

    // Modern weekly snapshots (YYwWWx)
    static const QRegularExpression snapRx(QStringLiteral("^(\\d{2})w(\\d{2})"));
    const QRegularExpressionMatch sm = snapRx.match(v);
    if (sm.hasMatch()) {
        const int yr = sm.captured(1).toInt();
        const int wk = sm.captured(2).toInt();
        if (yr >= 26) return buildReqFromMajor(v, 25, "java-runtime-epsilon", JavaRequirementSource::FallbackRule);
        if (yr > 24 || (yr == 24 && wk >= 14)) return buildReqFromMajor(v, 21, "java-runtime-delta", JavaRequirementSource::FallbackRule);
        if (yr >= 21 && (yr > 21 || wk >= 19)) return buildReqFromMajor(v, 17, "java-runtime-gamma", JavaRequirementSource::FallbackRule);
        return buildReqFromMajor(v, 8, "jre-legacy", JavaRequirementSource::FallbackRule);
    }

    // Historical Beta / Alpha / Infdev / Classic versions
    if (v.startsWith("b1.", Qt::CaseInsensitive) || v.startsWith("a1.", Qt::CaseInsensitive) ||
        v.startsWith("c0.", Qt::CaseInsensitive) || v.startsWith("rd-", Qt::CaseInsensitive) ||
        v.startsWith("inf-", Qt::CaseInsensitive)) {
        return buildReqFromMajor(v, 8, "jre-legacy", JavaRequirementSource::FallbackRule);
    }

    // Safe modern fallback
    return buildReqFromMajor(v, 21, "java-runtime-delta", JavaRequirementSource::FallbackRule);
}

void MinecraftVersionService::loadJavaRequirementsFromDatabase() {
    m_javaReqCache.clear();
    if (!m_db || !m_db->isOpen()) return;
    QSqlQuery q(m_db->connection());
    if (!q.exec("SELECT mc_version_id, required_major, component, source FROM mc_version_java_reqs")) {
        return;
    }
    while (q.next()) {
        const QString verId = q.value(0).toString();
        const int major = q.value(1).toInt();
        const QString comp = q.value(2).toString();
        const QString src = q.value(3).toString();
        const auto reqSrc = (src == "mojang_package")
                                ? JavaRequirementSource::MojangMetadata
                                : JavaRequirementSource::FallbackRule;
        m_javaReqCache.insert(verId, buildReqFromMajor(verId, major, comp, reqSrc));
    }
}

bool MinecraftVersionService::saveJavaRequirementToDatabase(const MinecraftJavaRequirement& req, const QString& sha1) {
    if (!m_db || !m_db->isOpen()) return false;
    QSqlQuery q(m_db->connection());
    q.prepare("INSERT INTO mc_version_java_reqs(mc_version_id, required_major, component, source, package_sha1, fetched_at) "
              "VALUES (?, ?, ?, ?, ?, ?) "
              "ON CONFLICT(mc_version_id) DO UPDATE SET "
              "required_major = excluded.required_major, component = excluded.component, "
              "source = excluded.source, package_sha1 = excluded.package_sha1, fetched_at = excluded.fetched_at");
    q.addBindValue(req.mcVersionId);
    q.addBindValue(req.recommendedMajor);
    q.addBindValue(req.component.isNull() ? QStringLiteral("") : req.component);
    q.addBindValue(req.source == JavaRequirementSource::MojangMetadata ? QStringLiteral("mojang_package")
                                                                      : QStringLiteral("fallback"));
    q.addBindValue(sha1.isNull() ? QStringLiteral("") : sha1);
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return q.exec();
}

bool MinecraftVersionService::ingestVersionPackageJson(const QString& mcVersionId,
                                                       const QByteArray& rawJson,
                                                       const QString& packageSha1,
                                                       QString* errorOut) {
    MinecraftJavaRequirement req;
    if (!parseVersionPackageJavaRequirement(rawJson, mcVersionId, &req, errorOut)) {
        return false;
    }
    m_javaReqCache.insert(mcVersionId, req);
    saveJavaRequirementToDatabase(req, packageSha1);
    emit versionJavaRequirementUpdated(mcVersionId);
    return true;
}

static MinecraftJavaRequirement applyLoaderJavaConstraints(MinecraftJavaRequirement req, LoaderType loader) {
    // Forge & NeoForge ModLauncher/BootstrapLauncher are strict about JVM major versions:
    // - Forge on MC 1.18–1.20.4 (e.g. 1.20.1) strictly requires Java 17 (Java 21+ breaks ModLauncher/Mixin).
    // - Forge/NeoForge on MC 1.20.5–1.21.x (e.g. 1.21.1) strictly requires Java 21 (avoid Java 25/27).
    if (loader == LoaderType::Forge && req.recommendedMajor == 17) {
        req.minMajor = 17;
        req.maxMajor = 17;
        req.recommendedMajor = 17;
        req.summary = QString("Requires Java 17 for Forge on Minecraft %1 (Java 21+ is incompatible with Forge ModLauncher)").arg(req.mcVersionId);
    } else if ((loader == LoaderType::Forge || loader == LoaderType::NeoForge) && req.recommendedMajor == 21) {
        req.minMajor = 21;
        req.maxMajor = 21;
        req.recommendedMajor = 21;
        req.summary = QString("Requires Java 21 for %1 on Minecraft %2").arg(loaderName(loader), req.mcVersionId);
    }
    return req;
}

MinecraftJavaRequirement MinecraftVersionService::javaRequirementForVersion(const QString& mcVersionId,
                                                                            LoaderType loader) const {
    const auto it = m_javaReqCache.constFind(mcVersionId);
    MinecraftJavaRequirement base = (it != m_javaReqCache.constEnd())
                                        ? it.value()
                                        : fallbackJavaRequirement(mcVersionId, loader);
    return applyLoaderJavaConstraints(base, loader);
}

void MinecraftVersionService::ensureVersionJavaMetadata(const QString& mcVersionId, bool offlineMode) {
    if (mcVersionId.isEmpty() || offlineMode) return;
    if (m_javaReqCache.contains(mcVersionId)) return;
    if (m_inFlightPkgFetches.contains(mcVersionId)) return;

    const auto* entry = findVersion(mcVersionId);
    if (!entry || entry->url.isEmpty()) return;

    m_inFlightPkgFetches.insert(mcVersionId);
    const QString sha1 = entry->sha1;
    QNetworkRequest req(QUrl(entry->url));
    req.setTransferTimeout(10000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.2.1");

    QNetworkReply* reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, mcVersionId, sha1]() {
        m_inFlightPkgFetches.remove(mcVersionId);
        if (reply->error() != QNetworkReply::NoError) {
            reply->deleteLater();
            return;
        }
        const QByteArray payload = reply->readAll();
        reply->deleteLater();
        QString err;
        if (ingestVersionPackageJson(mcVersionId, payload, sha1, &err)) {
            const auto reqInfo = javaRequirementForVersion(mcVersionId);
            emit logMessage(LogSeverity::Info, "JavaCompat",
                            QString("Cached official Java requirement for Minecraft %1: Java %2 (%3).")
                                .arg(mcVersionId).arg(reqInfo.recommendedMajor).arg(reqInfo.component));
        }
    });
}

} // namespace hiko
