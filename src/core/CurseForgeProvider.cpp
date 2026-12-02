#include "CurseForgeProvider.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrlQuery>

namespace hiko {

namespace {

int curseForgeClassId(ContentType t) {
    switch (t) {
        case ContentType::Mod: return 6;
        case ContentType::ResourcePack: return 12;
        case ContentType::WorldMap: return 17;
        case ContentType::Modpack: return 4471;
        case ContentType::ShaderPack: return 6552;
        case ContentType::DataPack: return 6945;
        default: return 0;
    }
}

ContentType contentTypeFromClassId(int classId, ContentType fallback) {
    switch (classId) {
        case 6: return ContentType::Mod;
        case 12: return ContentType::ResourcePack;
        case 17: return ContentType::WorldMap;
        case 4471: return ContentType::Modpack;
        case 6552: return ContentType::ShaderPack;
        case 6945: return ContentType::DataPack;
        default: return fallback;
    }
}

int curseForgeLoaderId(const QString& loader) {
    const QString l = loader.trimmed().toLower();
    if (l == "forge") return 1;
    if (l == "fabric") return 4;
    if (l == "quilt") return 5;
    if (l == "neoforge") return 6;
    return 0;
}

int curseForgeSortField(SearchSortMode m) {
    switch (m) {
        case SearchSortMode::Relevance: return 2; // Popularity
        case SearchSortMode::Downloads: return 6; // TotalDownloads
        case SearchSortMode::Updated: return 3;   // LastUpdated
        case SearchSortMode::Newest: return 11;   // ReleasedDate
        case SearchSortMode::Followers: return 1; // Featured
    }
    return 2;
}

RemoteReleaseChannel parseCfReleaseType(int rt) {
    switch (rt) {
        case 1: return RemoteReleaseChannel::Release;
        case 2: return RemoteReleaseChannel::Beta;
        case 3: return RemoteReleaseChannel::Alpha;
        default: return RemoteReleaseChannel::Unknown;
    }
}

RemoteDependencyType parseCfRelationType(int rel) {
    switch (rel) {
        case 1: return RemoteDependencyType::Embedded;
        case 2: return RemoteDependencyType::Optional;
        case 3: return RemoteDependencyType::Required;
        case 5: return RemoteDependencyType::Incompatible;
        default: return RemoteDependencyType::Optional;
    }
}

RemoteProjectSummary parseCfModObject(const QJsonObject& o, ContentType fallbackType) {
    RemoteProjectSummary p;
    p.providerId = ProviderId::CurseForge;
    p.projectId = QString::number(o.value("id").toInteger(0));
    if (p.projectId == "0") p.projectId.clear();
    p.slug = o.value("slug").toString().trimmed();
    p.name = o.value("name").toString().trimmed();
    p.summary = o.value("summary").toString().trimmed();
    p.contentType = contentTypeFromClassId(o.value("classId").toInt(0), fallbackType);
    p.downloads = static_cast<qint64>(o.value("downloadCount").toDouble(0));
    p.updatedAt = o.value("dateModified").toString().left(10);
    p.createdAt = o.value("dateCreated").toString().left(10);
    p.allowsDirectDownload = o.value("allowModDistribution").toBool(true);

    if (o.value("logo").isObject()) {
        const auto logo = o.value("logo").toObject();
        p.iconUrl = logo.value("thumbnailUrl").toString().trimmed();
        if (p.iconUrl.isEmpty()) p.iconUrl = logo.value("url").toString().trimmed();
    }
    if (o.value("links").isObject()) {
        const auto links = o.value("links").toObject();
        p.websiteUrl = links.value("websiteUrl").toString().trimmed();
        p.sourceRepoUrl = links.value("sourceUrl").toString().trimmed();
    }
    for (const auto& av : o.value("authors").toArray()) {
        const QString nm = av.toObject().value("name").toString().trimmed();
        if (!nm.isEmpty() && !p.authors.contains(nm)) p.authors << nm;
    }
    for (const auto& cv : o.value("categories").toArray()) {
        const QString cn = cv.toObject().value("name").toString().trimmed();
        if (!cn.isEmpty() && !p.categories.contains(cn)) p.categories << cn;
    }
    for (const auto& iv : o.value("latestFilesIndexes").toArray()) {
        const auto io = iv.toObject();
        const QString gv = io.value("gameVersion").toString().trimmed();
        if (!gv.isEmpty() && !p.mcVersions.contains(gv)) p.mcVersions << gv;
        const int ml = io.value("modLoader").toInt(0);
        QString lname;
        if (ml == 1) lname = "Forge";
        else if (ml == 4) lname = "Fabric";
        else if (ml == 5) lname = "Quilt";
        else if (ml == 6) lname = "NeoForge";
        if (!lname.isEmpty() && !p.loaders.contains(lname)) p.loaders << lname;
    }
    return p;
}

} // namespace

CurseForgeProvider::CurseForgeProvider(ProviderCache* cache, QObject* parent)
    : IContentProvider(parent), m_cache(cache) {}

CurseForgeProvider::~CurseForgeProvider() {
    m_destroying = true;
    cancelSearch();
}

void CurseForgeProvider::setApiKey(const QString& apiKey) {
    m_apiKey = apiKey.trimmed();
    if (m_apiKey.isEmpty()) {
        m_state = ProviderRuntimeState::RequiresConfiguration;
        m_statusMessage = "Requires personal CurseForge API key (configure in Settings -> Content Sources)";
    } else {
        m_state = ProviderRuntimeState::Enabled;
        m_statusMessage = "Configured (CurseForge Core API v1)";
    }
    emit stateChanged(ProviderId::CurseForge);
}

ProviderDescriptor CurseForgeProvider::descriptor() const {
    ProviderDescriptor d;
    d.id = ProviderId::CurseForge;
    d.key = providerIdKey(ProviderId::CurseForge);
    d.displayName = providerDisplayName(ProviderId::CurseForge);
    d.capabilities = ProviderCapability::Search |
                     ProviderCapability::ProjectDetails |
                     ProviderCapability::VersionList |
                     ProviderCapability::McVersionFilter |
                     ProviderCapability::LoaderFilter |
                     ProviderCapability::DirectDownload |
                     ProviderCapability::Dependencies |
                     ProviderCapability::MediaGallery |
                     ProviderCapability::HashIdentification |
                     ProviderCapability::RequiresApiKey;
    d.state = m_state;
    d.userEnabled = true;
    d.priority = 2;
    d.supportedTypesText = "Mods, Shaders, Resource Packs, Data Packs, Worlds, Modpacks";
    d.statusMessage = m_statusMessage;
    d.notes = "Requires your own CurseForge API key. Respects upstream allowModDistribution settings.";
    d.apiBaseUrl = kBaseUrl;
    d.rateLimitResetMs = m_rateLimitResetMs;
    return d;
}

QNetworkRequest CurseForgeProvider::makeRequest(const QUrl& url) const {
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.3.2 (Linux; Qt6)");
    req.setRawHeader("Accept", "application/json");
    if (!m_apiKey.isEmpty()) {
        req.setRawHeader("x-api-key", m_apiKey.toUtf8());
    }
    return req;
}

QUrl CurseForgeProvider::buildSearchUrl(const ProviderSearchQuery& query) {
    QUrl url(QString::fromLatin1(kBaseUrl) + "/mods/search");
    QUrlQuery uq;
    uq.addQueryItem("gameId", QString::number(kMinecraftGameId));
    const int cid = curseForgeClassId(query.contentType);
    if (cid > 0) uq.addQueryItem("classId", QString::number(cid));
    if (!query.queryText.trimmed().isEmpty()) {
        uq.addQueryItem("searchFilter", query.queryText.trimmed());
    }
    if (!query.mcVersion.trimmed().isEmpty()) {
        uq.addQueryItem("gameVersion", query.mcVersion.trimmed());
    }
    if (query.contentType == ContentType::Mod || query.contentType == ContentType::Modpack) {
        const int lid = curseForgeLoaderId(query.loader);
        if (lid > 0) uq.addQueryItem("modLoaderType", QString::number(lid));
    }
    uq.addQueryItem("sortField", QString::number(curseForgeSortField(query.sortMode)));
    uq.addQueryItem("sortOrder", "desc");
    uq.addQueryItem("index", QString::number(qMax(0, query.offset)));
    uq.addQueryItem("pageSize", QString::number(qBound(1, query.limit, 50)));
    url.setQuery(uq);
    return url;
}

QUrl CurseForgeProvider::buildFilesUrl(const QString& modId,
                                       const QString& mcVersionFilter,
                                       const QString& loaderFilter) {
    QUrl url(QString("%1/mods/%2/files").arg(QString::fromLatin1(kBaseUrl), QString::fromUtf8(QUrl::toPercentEncoding(modId))));
    QUrlQuery uq;
    uq.addQueryItem("pageSize", "50");
    if (!mcVersionFilter.trimmed().isEmpty()) {
        uq.addQueryItem("gameVersion", mcVersionFilter.trimmed());
    }
    const int lid = curseForgeLoaderId(loaderFilter);
    if (lid > 0) uq.addQueryItem("modLoaderType", QString::number(lid));
    url.setQuery(uq);
    return url;
}

QString CurseForgeProvider::sanitizeHtmlDescription(const QString& rawHtml) {
    QString text = rawHtml;
    // Strip <script>, <style>, <iframe> blocks completely (zero active web content)
    text.remove(QRegularExpression("<(script|style|iframe)[^>]*>.*?</\\1>",
                                   QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption));
    text.replace(QRegularExpression("<br\\s*/?>", QRegularExpression::CaseInsensitiveOption), "\n");
    text.replace(QRegularExpression("</(p|div|li|h[1-6])>", QRegularExpression::CaseInsensitiveOption), "\n");
    text.replace(QRegularExpression("<li[^>]*>", QRegularExpression::CaseInsensitiveOption), "• ");
    text.remove(QRegularExpression("<[^>]+>"));
    text.replace("&nbsp;", " ");
    text.replace("&amp;", "&");
    text.replace("&lt;", "<");
    text.replace("&gt;", ">");
    text.replace("&quot;", "\"");
    text.replace("&#39;", "'");
    text.replace(QRegularExpression("\n{3,}"), "\n\n");
    return text.trimmed();
}

// CurseForge standard MurmurHash2 (seed = 1) ignoring whitespace bytes 0x09, 0x0A, 0x0D, 0x20.
quint32 CurseForgeProvider::computeMurmur2Fingerprint(const QByteArray& rawBytes) {
    auto isWhitespace = [](uchar b) {
        return b == 9 || b == 10 || b == 13 || b == 32;
    };

    QByteArray filtered;
    filtered.reserve(rawBytes.size());
    for (char c : rawBytes) {
        if (!isWhitespace(static_cast<uchar>(c))) filtered.append(c);
    }

    const quint32 m = 0x5bd1e995u;
    const quint32 r = 24u;
    const quint32 len = static_cast<quint32>(filtered.size());
    quint32 h = 1u ^ len;

    const auto* data = reinterpret_cast<const uchar*>(filtered.constData());
    quint32 i = 0;
    while (i + 4 <= len) {
        quint32 k = static_cast<quint32>(data[i]) |
                    (static_cast<quint32>(data[i + 1]) << 8) |
                    (static_cast<quint32>(data[i + 2]) << 16) |
                    (static_cast<quint32>(data[i + 3]) << 24);
        k *= m;
        k ^= k >> r;
        k *= m;
        h *= m;
        h ^= k;
        i += 4;
    }

    switch (len - i) {
        case 3: h ^= static_cast<quint32>(data[i + 2]) << 16; [[fallthrough]];
        case 2: h ^= static_cast<quint32>(data[i + 1]) << 8;  [[fallthrough]];
        case 1: h ^= static_cast<quint32>(data[i]);
                h *= m;
                break;
        default: break;
    }

    h ^= h >> 13;
    h *= m;
    h ^= h >> 15;
    return h;
}

quint32 CurseForgeProvider::computeFileFingerprint(const QString& filePath) {
    QFile f(filePath);
    if (!f.exists() || f.size() > 256LL * 1024 * 1024 || !f.open(QIODevice::ReadOnly)) return 0;
    return computeMurmur2Fingerprint(f.readAll());
}

ProviderSearchPage CurseForgeProvider::parseSearchResponse(const QByteArray& json,
                                                           const ProviderSearchQuery& query,
                                                           QString* errorOut) {
    ProviderSearchPage page;
    page.providerId = ProviderId::CurseForge;
    page.requestId = query.requestId;
    page.offset = query.offset;
    page.limit = query.limit;

    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        page.errorMessage = "Invalid JSON received from CurseForge search API.";
        if (errorOut) *errorOut = page.errorMessage;
        return page;
    }

    const auto root = doc.object();
    const auto pag = root.value("pagination").toObject();
    page.totalHits = pag.value("totalCount").toInt(0);
    page.offset = pag.value("index").toInt(query.offset);
    page.limit = pag.value("pageSize").toInt(query.limit);

    const auto arr = root.value("data").toArray();
    page.items.reserve(arr.size());
    for (const auto& v : arr) {
        if (!v.isObject()) continue;
        auto item = parseCfModObject(v.toObject(), query.contentType);
        if (!item.projectId.isEmpty()) page.items.push_back(std::move(item));
    }
    page.ok = true;
    return page;
}

RemoteProjectDetails CurseForgeProvider::parseProjectDetailsResponse(const QByteArray& modJson,
                                                                     const QByteArray& descJson,
                                                                     QString* errorOut) {
    RemoteProjectDetails det;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(modJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().value("data").isObject()) {
        if (errorOut) *errorOut = "Invalid CurseForge project details JSON.";
        return det;
    }

    const auto o = doc.object().value("data").toObject();
    det.summary = parseCfModObject(o, ContentType::Mod);
    const auto links = o.value("links").toObject();
    det.issuesUrl = links.value("issuesUrl").toString().trimmed();
    det.wikiUrl = links.value("wikiUrl").toString().trimmed();

    for (const auto& sv : o.value("screenshots").toArray()) {
        const auto so = sv.toObject();
        RemoteGalleryImage img;
        img.url = so.value("url").toString().trimmed();
        img.title = so.value("title").toString().trimmed();
        img.description = so.value("description").toString().trimmed();
        if (!img.url.isEmpty()) det.gallery.push_back(std::move(img));
    }

    if (!descJson.isEmpty()) {
        const auto ddoc = QJsonDocument::fromJson(descJson);
        if (ddoc.isObject()) {
            det.fullDescription = sanitizeHtmlDescription(ddoc.object().value("data").toString());
            det.bodyFormat = "plain";
        }
    }
    if (det.fullDescription.isEmpty()) {
        det.fullDescription = det.summary.summary;
        det.bodyFormat = "plain";
    }
    det.loaded = !det.summary.projectId.isEmpty();
    det.fetchedAtMs = QDateTime::currentMSecsSinceEpoch();
    return det;
}

QVector<RemoteVersionInfo> CurseForgeProvider::parseFilesResponse(const QByteArray& filesJson,
                                                                  const QString& projectWebsiteUrl,
                                                                  bool projectAllowsDistribution,
                                                                  QString* errorOut) {
    QVector<RemoteVersionInfo> out;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(filesJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid CurseForge files JSON.";
        return out;
    }

    const auto arr = doc.object().value("data").toArray();
    out.reserve(arr.size());
    for (const auto& fv : arr) {
        if (!fv.isObject()) continue;
        const auto o = fv.toObject();
        RemoteVersionInfo v;
        v.providerId = ProviderId::CurseForge;
        v.projectId = QString::number(o.value("modId").toInteger(0));
        v.versionId = QString::number(o.value("id").toInteger(0));
        v.name = o.value("displayName").toString().trimmed();
        v.versionNumber = v.name;
        v.channel = parseCfReleaseType(o.value("releaseType").toInt(1));
        v.publishedAt = o.value("fileDate").toString().left(10);
        v.officialPageUrl = projectWebsiteUrl.isEmpty()
            ? QString("https://www.curseforge.com/projects/%1/files/%2").arg(v.projectId, v.versionId)
            : QString("%1/files/%2").arg(projectWebsiteUrl, v.versionId);

        for (const auto& gv : o.value("gameVersions").toArray()) {
            const QString s = gv.toString().trimmed();
            const QString low = s.toLower();
            if (low == "fabric") { if (!v.loaders.contains("Fabric")) v.loaders << "Fabric"; }
            else if (low == "forge") { if (!v.loaders.contains("Forge")) v.loaders << "Forge"; }
            else if (low == "neoforge") { if (!v.loaders.contains("NeoForge")) v.loaders << "NeoForge"; }
            else if (low == "quilt") { if (!v.loaders.contains("Quilt")) v.loaders << "Quilt"; }
            else if (s.contains('.')) { if (!v.mcVersions.contains(s)) v.mcVersions << s; }
        }

        for (const auto& dv : o.value("dependencies").toArray()) {
            const auto doObj = dv.toObject();
            RemoteDependency dep;
            dep.providerId = ProviderId::CurseForge;
            dep.projectId = QString::number(doObj.value("modId").toInteger(0));
            dep.type = parseCfRelationType(doObj.value("relationType").toInt(2));
            if (dep.projectId != "0") v.dependencies.push_back(std::move(dep));
        }

        RemoteVersionFile f;
        f.fileName = o.value("fileName").toString().trimmed();
        f.downloadUrl = o.value("downloadUrl").toString().trimmed();
        f.sizeBytes = static_cast<qint64>(o.value("fileLength").toDouble(-1));
        f.primary = true;
        f.murmur2Fingerprint = static_cast<quint32>(o.value("fileFingerprint").toInteger(0));
        for (const auto& hv : o.value("hashes").toArray()) {
            const auto ho = hv.toObject();
            const int algo = ho.value("algo").toInt(0);
            const QString val = ho.value("value").toString().trimmed().toLower();
            if (algo == 1) f.sha1 = val;
            else if (algo == 2) f.md5 = val;
        }

        // Respect distribution restrictions strictly — never synthesize or bypass blocked URLs!
        v.allowsDirectDownload = projectAllowsDistribution && !f.downloadUrl.isEmpty();
        if (!f.fileName.isEmpty()) v.files.push_back(std::move(f));
        if (v.versionId != "0" && !v.files.isEmpty()) out.push_back(std::move(v));
    }
    return out;
}

QVector<IdentifiedFileMatch> CurseForgeProvider::parseFingerprintsResponse(
    const QByteArray& fpJson,
    const QHash<quint32, InstalledContentItem>& fpToItem) {
    QVector<IdentifiedFileMatch> out;
    const auto doc = QJsonDocument::fromJson(fpJson);
    if (!doc.isObject()) return out;
    const auto exactMatches = doc.object().value("data").toObject().value("exactMatches").toArray();
    for (const auto& mv : exactMatches) {
        const auto fileObj = mv.toObject().value("file").toObject();
        const quint32 fp = static_cast<quint32>(fileObj.value("fileFingerprint").toInteger(0));
        if (!fpToItem.contains(fp)) continue;
        const auto& local = fpToItem.value(fp);
        IdentifiedFileMatch m;
        m.relativePath = local.relativePath;
        m.sha1 = local.sha1;
        m.sha512 = local.sha512;
        m.providerId = ProviderId::CurseForge;
        m.projectId = QString::number(mv.toObject().value("id").toInteger(0));
        m.versionId = QString::number(fileObj.value("id").toInteger(0));
        m.versionNumber = fileObj.value("displayName").toString();
        m.sourceUrl = QString("https://www.curseforge.com/projects/%1").arg(m.projectId);
        if (m.projectId != "0") out.push_back(std::move(m));
    }
    return out;
}

void CurseForgeProvider::cancelSearch() {
    if (m_activeSearchReply) {
        QNetworkReply* r = m_activeSearchReply;
        m_activeSearchReply = nullptr;
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
}

void CurseForgeProvider::emitCachedOrErrorSearch(const ProviderSearchQuery& query,
                                                 const CachedApiEntry& cached,
                                                 const QString& errMsg,
                                                 bool rateLimited,
                                                 int retryAfterSec) {
    if (cached.found) {
        auto page = parseSearchResponse(cached.payload, query);
        page.fromCache = true;
        page.cacheExpired = cached.expired;
        page.rateLimited = rateLimited;
        page.retryAfterSeconds = retryAfterSec;
        page.errorMessage = errMsg;
        emit searchFinished(page);
        return;
    }
    ProviderSearchPage fail;
    fail.providerId = ProviderId::CurseForge;
    fail.requestId = query.requestId;
    fail.ok = false;
    fail.rateLimited = rateLimited;
    fail.retryAfterSeconds = retryAfterSec;
    fail.errorMessage = errMsg;
    emit searchFinished(fail);
}

void CurseForgeProvider::search(const ProviderSearchQuery& query) {
    cancelSearch();
    m_activeSearchReqId = query.requestId;

    if (m_apiKey.isEmpty()) {
        ProviderSearchPage needKey;
        needKey.providerId = ProviderId::CurseForge;
        needKey.requestId = query.requestId;
        needKey.ok = false;
        needKey.errorMessage = "CurseForge requires a configured personal API key (Settings -> Content Sources).";
        emit searchFinished(needKey);
        return;
    }

    const QUrl url = buildSearchUrl(query);
    const QString cacheKey = "curseforge:search:" + url.toString();
    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};

    if (!query.bypassCache && cached.found && !cached.expired) {
        auto page = parseSearchResponse(cached.payload, query);
        page.fromCache = true;
        emit searchFinished(page);
        return;
    }

    if (m_offlineMode) {
        emitCachedOrErrorSearch(query, cached,
                                cached.found ? "Offline mode: showing cached CurseForge results."
                                             : "Offline mode enabled and no cached CurseForge results exist.",
                                false, 0);
        return;
    }

    QNetworkReply* reply = m_nam.get(makeRequest(url));
    m_activeSearchReply = reply;
    const quint64 reqId = query.requestId;

    connect(reply, &QNetworkReply::finished, this, [this, reply, query, reqId, cacheKey, cached]() {
        if (m_activeSearchReply == reply) m_activeSearchReply = nullptr;
        if (m_destroying) { reply->deleteLater(); return; }

        const auto netErr = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        reply->deleteLater();

        if (reqId != m_activeSearchReqId) return;
        if (netErr == QNetworkReply::OperationCanceledError) {
            ProviderSearchPage c;
            c.providerId = ProviderId::CurseForge; c.requestId = reqId; c.cancelled = true;
            emit searchFinished(c);
            return;
        }
        if (status == 403) {
            m_state = ProviderRuntimeState::RequiresConfiguration;
            m_statusMessage = "CurseForge API key rejected (HTTP 403). Check your key in Settings -> Content Sources.";
            emit stateChanged(ProviderId::CurseForge);
            emitCachedOrErrorSearch(query, cached, m_statusMessage, false, 0);
            return;
        }
        if (status == 429) {
            m_state = ProviderRuntimeState::RateLimited;
            m_statusMessage = "CurseForge API rate limited (HTTP 429).";
            emit stateChanged(ProviderId::CurseForge);
            emitCachedOrErrorSearch(query, cached, m_statusMessage, true, 30);
            return;
        }
        if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
            emitCachedOrErrorSearch(query, cached, QString("CurseForge search failed (HTTP %1).").arg(status), false, 0);
            return;
        }

        QString parseErr;
        auto page = parseSearchResponse(payload, query, &parseErr);
        if (!page.ok) {
            emitCachedOrErrorSearch(query, cached, parseErr, false, 0);
            return;
        }
        if (m_cache) {
            m_cache->put(cacheKey, ProviderId::CurseForge, "search", payload, ProviderCache::kSearchTtlMs);
        }
        emit searchFinished(page);
    });
}

void CurseForgeProvider::fetchProjectDetails(const QString& projectId, bool bypassCache) {
    const QString cleanId = projectId.trimmed();
    if (cleanId.isEmpty()) return;
    if (m_apiKey.isEmpty()) {
        emit projectDetailsFinished(ProviderId::CurseForge, cleanId, {},
                                    "CurseForge requires a configured API key.");
        return;
    }

    const QString cacheKey = "curseforge:project:" + cleanId;
    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};
    if (!bypassCache && cached.found && !cached.expired) {
        auto det = parseProjectDetailsResponse(cached.payload);
        det.fromCache = true;
        emit projectDetailsFinished(ProviderId::CurseForge, cleanId, det, {});
        return;
    }
    if (m_offlineMode) {
        if (cached.found) {
            auto det = parseProjectDetailsResponse(cached.payload);
            det.fromCache = true; det.cacheExpired = cached.expired;
            emit projectDetailsFinished(ProviderId::CurseForge, cleanId, det, {});
        } else {
            emit projectDetailsFinished(ProviderId::CurseForge, cleanId, {}, "Offline mode: CurseForge details not cached.");
        }
        return;
    }

    const QUrl modUrl(QString("%1/mods/%2").arg(QString::fromLatin1(kBaseUrl), cleanId));
    QNetworkReply* reply = m_nam.get(makeRequest(modUrl));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cleanId, cacheKey, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto err = reply->error();
        const QByteArray modBody = reply->readAll();
        reply->deleteLater();

        if (err != QNetworkReply::NoError || status < 200 || status >= 300) {
            if (cached.found) {
                auto det = parseProjectDetailsResponse(cached.payload);
                det.fromCache = true; det.cacheExpired = cached.expired;
                emit projectDetailsFinished(ProviderId::CurseForge, cleanId, det, "Using cached CurseForge details.");
                return;
            }
            emit projectDetailsFinished(ProviderId::CurseForge, cleanId, {},
                                        QString("Failed to load CurseForge project (HTTP %1).").arg(status));
            return;
        }

        if (m_cache) m_cache->put(cacheKey, ProviderId::CurseForge, "project", modBody, ProviderCache::kDetailsTtlMs);

        const QUrl descUrl(QString("%1/mods/%2/description").arg(QString::fromLatin1(kBaseUrl), cleanId));
        QNetworkReply* dReply = m_nam.get(makeRequest(descUrl));
        connect(dReply, &QNetworkReply::finished, this, [this, dReply, cleanId, modBody]() {
            if (m_destroying) { dReply->deleteLater(); return; }
            const QByteArray descRaw = (dReply->error() == QNetworkReply::NoError) ? dReply->readAll() : QByteArray();
            dReply->deleteLater();
            QString parseErr;
            auto det = parseProjectDetailsResponse(modBody, descRaw, &parseErr);
            emit projectDetailsFinished(ProviderId::CurseForge, cleanId, det, parseErr);
        });
    });
}

void CurseForgeProvider::fetchVersions(const QString& projectId,
                                       const QString& mcVersionFilter,
                                       const QString& loaderFilter,
                                       bool bypassCache) {
    const QString cleanId = projectId.trimmed();
    if (cleanId.isEmpty()) return;
    if (m_apiKey.isEmpty()) {
        emit versionsFinished(ProviderId::CurseForge, cleanId, {}, false, false, "CurseForge requires a configured API key.");
        return;
    }

    const QUrl url = buildFilesUrl(cleanId, mcVersionFilter, loaderFilter);
    const QString cacheKey = "curseforge:files:" + url.toString();
    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};

    if (!bypassCache && cached.found && !cached.expired) {
        emit versionsFinished(ProviderId::CurseForge, cleanId, parseFilesResponse(cached.payload), true, false, {});
        return;
    }
    if (m_offlineMode) {
        if (cached.found) {
            emit versionsFinished(ProviderId::CurseForge, cleanId, parseFilesResponse(cached.payload), true, cached.expired, {});
        } else {
            emit versionsFinished(ProviderId::CurseForge, cleanId, {}, false, false, "Offline mode: CurseForge files not cached.");
        }
        return;
    }

    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cleanId, cacheKey, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (err != QNetworkReply::NoError || status < 200 || status >= 300) {
            if (cached.found) {
                emit versionsFinished(ProviderId::CurseForge, cleanId, parseFilesResponse(cached.payload), true, cached.expired,
                                      "Showing cached CurseForge files.");
                return;
            }
            emit versionsFinished(ProviderId::CurseForge, cleanId, {}, false, false,
                                  QString("Failed to load CurseForge files (HTTP %1).").arg(status));
            return;
        }
        QString parseErr;
        const auto files = parseFilesResponse(body, QString(), true, &parseErr);
        if (parseErr.isEmpty() && m_cache) {
            m_cache->put(cacheKey, ProviderId::CurseForge, "versions", body, ProviderCache::kVersionsTtlMs);
        }
        emit versionsFinished(ProviderId::CurseForge, cleanId, files, false, false, parseErr);
    });
}

void CurseForgeProvider::identifyInstalledFiles(const QString& profileId,
                                                const QVector<InstalledContentItem>& items) {
    if (m_offlineMode || m_apiKey.isEmpty() || items.isEmpty()) return;

    QHash<quint32, InstalledContentItem> fpMap;
    QJsonArray fpArr;
    for (const auto& it : items) {
        if (!it.isDirectory && it.providerId.isEmpty() && !it.absolutePath.isEmpty()) {
            const quint32 fp = computeFileFingerprint(it.absolutePath);
            if (fp != 0 && !fpMap.contains(fp)) {
                fpMap.insert(fp, it);
                fpArr.push_back(static_cast<qint64>(fp));
            }
        }
    }
    if (fpArr.isEmpty()) return;

    QJsonObject reqObj;
    reqObj["fingerprints"] = fpArr;
    const QUrl url(QString("%1/fingerprints/%2").arg(QString::fromLatin1(kBaseUrl)).arg(kMinecraftGameId));
    QNetworkRequest req = makeRequest(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply* reply = m_nam.post(req, QJsonDocument(reqObj).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, profileId, fpMap]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto err = reply->error();
        const QByteArray body = reply->readAll();
        reply->deleteLater();
        if (err != QNetworkReply::NoError || status < 200 || status >= 300) return;
        const auto matches = parseFingerprintsResponse(body, fpMap);
        if (!matches.isEmpty()) {
            emit filesIdentified(ProviderId::CurseForge, profileId, matches);
        }
    });
}

void CurseForgeProvider::testConnection() {
    if (m_apiKey.isEmpty()) {
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::CurseForge;
        res.ok = false;
        res.resultingState = ProviderRuntimeState::RequiresConfiguration;
        res.message = "No CurseForge API key configured. Enter your personal CurseForge API key to enable live CurseForge access.";
        emit connectionTestFinished(res);
        return;
    }
    if (m_offlineMode) {
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::CurseForge;
        res.ok = false;
        res.resultingState = ProviderRuntimeState::TemporarilyUnavailable;
        res.message = "Offline mode is enabled.";
        emit connectionTestFinished(res);
        return;
    }

    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    const QUrl url(QString("%1/games/%2").arg(QString::fromLatin1(kBaseUrl)).arg(kMinecraftGameId));
    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, timer]() {
        if (m_destroying) { reply->deleteLater(); return; }
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::CurseForge;
        res.latencyMs = timer->elapsed();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError && status >= 200 && status < 300) {
            res.ok = true;
            res.resultingState = ProviderRuntimeState::Enabled;
            res.message = QString("Connected to CurseForge Core API v1 (%1 ms).").arg(res.latencyMs);
            m_state = ProviderRuntimeState::Enabled;
            m_statusMessage = res.message;
        } else if (status == 403) {
            res.ok = false;
            res.resultingState = ProviderRuntimeState::RequiresConfiguration;
            res.message = "CurseForge rejected the API key (HTTP 403 Forbidden). Verify your personal API key.";
            m_state = ProviderRuntimeState::RequiresConfiguration;
            m_statusMessage = res.message;
        } else if (status == 429) {
            res.ok = false;
            res.resultingState = ProviderRuntimeState::RateLimited;
            res.message = "CurseForge API rate limited (HTTP 429).";
            m_state = ProviderRuntimeState::RateLimited;
            m_statusMessage = res.message;
        } else {
            res.ok = false;
            res.resultingState = ProviderRuntimeState::TemporarilyUnavailable;
            res.message = QString("CurseForge connection failed (HTTP %1).").arg(status);
            m_state = ProviderRuntimeState::TemporarilyUnavailable;
            m_statusMessage = res.message;
        }
        emit stateChanged(ProviderId::CurseForge);
        emit connectionTestFinished(res);
    });
}

} // namespace hiko
