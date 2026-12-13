#include "ModrinthProvider.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTimer>
#include <QUrlQuery>
#include <memory>

namespace hiko {

namespace {

QString modrinthProjectTypeFacet(ContentType t) {
    switch (t) {
        case ContentType::Mod: return "project_type:mod";
        case ContentType::ResourcePack: return "project_type:resourcepack";
        case ContentType::ShaderPack: return "project_type:shader";
        case ContentType::DataPack: return "categories:datapack";
        case ContentType::Modpack: return "project_type:modpack";
        default: return {};
    }
}

ContentType parseModrinthContentType(const QString& projectType, const QStringList& categories, const QStringList& loaders) {
    if (projectType == "resourcepack") return ContentType::ResourcePack;
    if (projectType == "shader") return ContentType::ShaderPack;
    if (projectType == "modpack") return ContentType::Modpack;
    if (projectType == "datapack") return ContentType::DataPack;
    if (loaders.contains("datapack", Qt::CaseInsensitive) &&
        !loaders.contains("fabric", Qt::CaseInsensitive) &&
        !loaders.contains("forge", Qt::CaseInsensitive) &&
        !loaders.contains("neoforge", Qt::CaseInsensitive)) {
        return ContentType::DataPack;
    }
    if (projectType == "mod" && categories.contains("datapack", Qt::CaseInsensitive) &&
        !categories.contains("fabric", Qt::CaseInsensitive) &&
        !categories.contains("forge", Qt::CaseInsensitive) &&
        !categories.contains("neoforge", Qt::CaseInsensitive)) {
        return ContentType::DataPack;
    }
    return ContentType::Mod;
}

QString normalizeLoaderLabel(const QString& raw) {
    const QString l = raw.trimmed().toLower();
    if (l == "fabric") return "Fabric";
    if (l == "forge") return "Forge";
    if (l == "neoforge") return "NeoForge";
    if (l == "quilt") return "Quilt";
    if (l == "datapack") return "DataPack";
    if (l == "iris") return "Iris";
    if (l == "optifine") return "OptiFine";
    if (l == "vanilla") return "Vanilla";
    return raw.trimmed();
}

ModSide parseModrinthSide(const QString& clientRaw, const QString& serverRaw) {
    const bool c = (clientRaw == "required" || clientRaw == "optional");
    const bool s = (serverRaw == "required" || serverRaw == "optional");
    if (c && s) return ModSide::Both;
    if (c) return ModSide::Client;
    if (s) return ModSide::Server;
    return ModSide::Unknown;
}

RemoteReleaseChannel parseReleaseChannel(const QString& vtype) {
    const QString low = vtype.trimmed().toLower();
    if (low == "release") return RemoteReleaseChannel::Release;
    if (low == "beta") return RemoteReleaseChannel::Beta;
    if (low == "alpha") return RemoteReleaseChannel::Alpha;
    return RemoteReleaseChannel::Unknown;
}

RemoteDependencyType parseDependencyType(const QString& dtype) {
    const QString low = dtype.trimmed().toLower();
    if (low == "required") return RemoteDependencyType::Required;
    if (low == "optional") return RemoteDependencyType::Optional;
    if (low == "incompatible") return RemoteDependencyType::Incompatible;
    if (low == "embedded") return RemoteDependencyType::Embedded;
    return RemoteDependencyType::Optional;
}

QString modrinthWebsiteUrl(ContentType type, const QString& slugOrId) {
    if (slugOrId.isEmpty()) return {};
    QString seg = "mod";
    if (type == ContentType::ResourcePack) seg = "resourcepack";
    else if (type == ContentType::ShaderPack) seg = "shader";
    else if (type == ContentType::DataPack) seg = "datapack";
    else if (type == ContentType::Modpack) seg = "modpack";
    return QString("https://modrinth.com/%1/%2").arg(seg, slugOrId);
}

QString modrinthSortIndex(SearchSortMode mode) {
    switch (mode) {
        case SearchSortMode::Relevance: return "relevance";
        case SearchSortMode::Downloads: return "downloads";
        case SearchSortMode::Updated: return "updated";
        case SearchSortMode::Newest: return "newest";
        case SearchSortMode::Followers: return "follows";
    }
    return "relevance";
}

} // namespace

ModrinthProvider::ModrinthProvider(ProviderCache* cache, QObject* parent)
    : IContentProvider(parent), m_cache(cache) {}

ModrinthProvider::~ModrinthProvider() {
    m_destroying = true;
    cancelSearch();
}

ProviderDescriptor ModrinthProvider::descriptor() const {
    ProviderDescriptor d;
    d.id = ProviderId::Modrinth;
    d.key = providerIdKey(ProviderId::Modrinth);
    d.displayName = providerDisplayName(ProviderId::Modrinth);
    d.capabilities = ProviderCapability::Search |
                     ProviderCapability::ProjectDetails |
                     ProviderCapability::VersionList |
                     ProviderCapability::McVersionFilter |
                     ProviderCapability::LoaderFilter |
                     ProviderCapability::CategoryFilter |
                     ProviderCapability::DirectDownload |
                     ProviderCapability::Dependencies |
                     ProviderCapability::MediaGallery |
                     ProviderCapability::HashIdentification;
    d.state = m_state;
    d.userEnabled = true;
    d.priority = 1;
    d.supportedTypesText = "Mods, Shaders, Resource Packs, Data Packs, Modpacks";
    d.statusMessage = m_statusMessage;
    d.notes = "Official Modrinth API v2 (https://api.modrinth.com/v2). No API key required.";
    d.apiBaseUrl = kBaseUrl;
    d.rateLimitResetMs = m_rateLimitResetMs;
    return d;
}

QNetworkRequest ModrinthProvider::makeRequest(const QUrl& url) const {
    QNetworkRequest req(url);
    req.setTransferTimeout(12000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.5.4 (Linux; Qt6)");
    req.setRawHeader("Accept", "application/json");
    return req;
}

void ModrinthProvider::updateRateLimitFromReply(QNetworkReply* reply) {
    if (!reply) return;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray rem = reply->rawHeader("X-Ratelimit-Remaining");
    const QByteArray reset = reply->rawHeader("X-Ratelimit-Reset");
    const int resetSec = reset.toInt();
    if (status == 429 || (!rem.isEmpty() && rem.toInt() <= 0)) {
        m_rateLimitResetMs = QDateTime::currentMSecsSinceEpoch() + qMax(5, resetSec) * 1000LL;
        m_state = ProviderRuntimeState::RateLimited;
        m_statusMessage = QString("Rate limited by Modrinth (retry in ~%1s)").arg(qMax(5, resetSec));
        emit stateChanged(ProviderId::Modrinth);
    } else if (status >= 200 && status < 300 && m_state != ProviderRuntimeState::Enabled) {
        m_state = ProviderRuntimeState::Enabled;
        m_statusMessage = "Ready (Official Modrinth API v2)";
        emit stateChanged(ProviderId::Modrinth);
    }
}

QUrl ModrinthProvider::buildSearchUrl(const ProviderSearchQuery& query) {
    QUrl url(QString::fromLatin1(kBaseUrl) + "/search");
    QUrlQuery uq;
    if (!query.queryText.trimmed().isEmpty()) {
        uq.addQueryItem("query", query.queryText.trimmed());
    }
    uq.addQueryItem("index", modrinthSortIndex(query.sortMode));
    uq.addQueryItem("offset", QString::number(qMax(0, query.offset)));
    uq.addQueryItem("limit", QString::number(qBound(1, query.limit, 50)));

    QJsonArray facets;
    const QString typeFacet = modrinthProjectTypeFacet(query.contentType);
    if (!typeFacet.isEmpty()) {
        facets.push_back(QJsonArray{typeFacet});
    }
    if (!query.mcVersion.trimmed().isEmpty()) {
        facets.push_back(QJsonArray{QString("versions:%1").arg(query.mcVersion.trimmed())});
    }
    if (!query.loader.trimmed().isEmpty() &&
        (query.contentType == ContentType::Mod || query.contentType == ContentType::Modpack)) {
        const QString ld = query.loader.trimmed().toLower();
        if (ld == "fabric" || ld == "forge" || ld == "neoforge" || ld == "quilt") {
            facets.push_back(QJsonArray{QString("categories:%1").arg(ld)});
        }
    }
    if (!query.category.trimmed().isEmpty() &&
        query.category.compare("All Categories", Qt::CaseInsensitive) != 0) {
        facets.push_back(QJsonArray{QString("categories:%1").arg(query.category.trimmed().toLower())});
    }

    if (!facets.isEmpty()) {
        uq.addQueryItem("facets", QString::fromUtf8(QJsonDocument(facets).toJson(QJsonDocument::Compact)));
    }
    url.setQuery(uq);
    return url;
}

QUrl ModrinthProvider::buildVersionsUrl(const QString& projectId,
                                        const QString& mcVersionFilter,
                                        const QString& loaderFilter) {
    QUrl url(QString("%1/project/%2/version").arg(QString::fromLatin1(kBaseUrl), QString::fromUtf8(QUrl::toPercentEncoding(projectId))));
    QUrlQuery uq;
    if (!mcVersionFilter.trimmed().isEmpty()) {
        QJsonArray gv{mcVersionFilter.trimmed()};
        uq.addQueryItem("game_versions", QString::fromUtf8(QJsonDocument(gv).toJson(QJsonDocument::Compact)));
    }
    if (!loaderFilter.trimmed().isEmpty()) {
        const QString ld = loaderFilter.trimmed().toLower();
        if (ld == "fabric" || ld == "forge" || ld == "neoforge" || ld == "quilt" || ld == "datapack") {
            QJsonArray la{ld};
            uq.addQueryItem("loaders", QString::fromUtf8(QJsonDocument(la).toJson(QJsonDocument::Compact)));
        }
    }
    if (!uq.isEmpty()) url.setQuery(uq);
    return url;
}

ProviderSearchPage ModrinthProvider::parseSearchResponse(const QByteArray& json,
                                                         const ProviderSearchQuery& query,
                                                         QString* errorOut) {
    ProviderSearchPage page;
    page.providerId = ProviderId::Modrinth;
    page.requestId = query.requestId;
    page.offset = query.offset;
    page.limit = query.limit;

    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        page.errorMessage = "Invalid JSON received from Modrinth search API.";
        if (errorOut) *errorOut = page.errorMessage;
        return page;
    }

    const auto root = doc.object();
    page.totalHits = root.value("total_hits").toInt(0);
    page.offset = root.value("offset").toInt(query.offset);
    page.limit = root.value("limit").toInt(query.limit);

    const auto hits = root.value("hits").toArray();
    page.items.reserve(hits.size());
    for (const auto& hv : hits) {
        if (!hv.isObject()) continue;
        const auto o = hv.toObject();
        RemoteProjectSummary p;
        p.providerId = ProviderId::Modrinth;
        p.projectId = o.value("project_id").toString().trimmed();
        if (p.projectId.isEmpty()) p.projectId = o.value("id").toString().trimmed();
        if (p.projectId.isEmpty()) continue;

        p.slug = o.value("slug").toString().trimmed();
        p.name = o.value("title").toString().trimmed();
        p.summary = o.value("description").toString().trimmed();
        const QString author = o.value("author").toString().trimmed();
        if (!author.isEmpty()) p.authors << author;
        p.iconUrl = o.value("icon_url").toString().trimmed();
        p.downloads = static_cast<qint64>(o.value("downloads").toDouble(0));
        p.followers = static_cast<qint64>(o.value("follows").toDouble(0));
        p.updatedAt = o.value("date_modified").toString().left(10);
        p.createdAt = o.value("date_created").toString().left(10);
        p.clientSideRaw = o.value("client_side").toString().trimmed();
        p.serverSideRaw = o.value("server_side").toString().trimmed();
        p.side = parseModrinthSide(p.clientSideRaw, p.serverSideRaw);
        p.allowsDirectDownload = true;

        QStringList cats;
        QStringList loaders;
        for (const auto& cv : o.value("categories").toArray()) {
            const QString s = cv.toString().trimmed();
            const QString low = s.toLower();
            if (low == "fabric" || low == "forge" || low == "neoforge" || low == "quilt" || low == "datapack") {
                const QString norm = normalizeLoaderLabel(s);
                if (!loaders.contains(norm)) loaders << norm;
            } else if (!s.isEmpty()) {
                cats << s;
            }
        }
        for (const auto& dv : o.value("display_categories").toArray()) {
            const QString s = dv.toString().trimmed();
            if (!s.isEmpty() && !cats.contains(s)) cats << s;
        }
        p.categories = cats;
        p.loaders = loaders;

        for (const auto& vv : o.value("versions").toArray()) {
            const QString vs = vv.toString().trimmed();
            if (!vs.isEmpty()) p.mcVersions << vs;
        }

        const QString ptype = o.value("project_type").toString().trimmed();
        p.contentType = (query.contentType == ContentType::DataPack)
                            ? ContentType::DataPack
                            : parseModrinthContentType(ptype, cats, loaders);
        p.websiteUrl = modrinthWebsiteUrl(p.contentType, p.slug.isEmpty() ? p.projectId : p.slug);
        page.items.push_back(std::move(p));
    }

    page.ok = true;
    return page;
}

RemoteProjectDetails ModrinthProvider::parseProjectDetailsResponse(const QByteArray& projectJson,
                                                                   const QByteArray& membersJson,
                                                                   QString* errorOut) {
    RemoteProjectDetails det;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(projectJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid project details JSON from Modrinth.";
        return det;
    }

    const auto o = doc.object();
    auto& s = det.summary;
    s.providerId = ProviderId::Modrinth;
    s.projectId = o.value("id").toString().trimmed();
    s.slug = o.value("slug").toString().trimmed();
    s.name = o.value("title").toString().trimmed();
    s.summary = o.value("description").toString().trimmed();
    s.iconUrl = o.value("icon_url").toString().trimmed();
    s.sourceRepoUrl = o.value("source_url").toString().trimmed();
    s.downloads = static_cast<qint64>(o.value("downloads").toDouble(0));
    s.followers = static_cast<qint64>(o.value("followers").toDouble(0));
    s.updatedAt = o.value("updated").toString().left(10);
    s.createdAt = o.value("published").toString().left(10);
    s.clientSideRaw = o.value("client_side").toString().trimmed();
    s.serverSideRaw = o.value("server_side").toString().trimmed();
    s.side = parseModrinthSide(s.clientSideRaw, s.serverSideRaw);
    s.allowsDirectDownload = true;

    for (const auto& gv : o.value("game_versions").toArray()) {
        const QString v = gv.toString().trimmed();
        if (!v.isEmpty()) s.mcVersions << v;
    }
    for (const auto& lv : o.value("loaders").toArray()) {
        const QString norm = normalizeLoaderLabel(lv.toString());
        if (!norm.isEmpty() && !s.loaders.contains(norm)) s.loaders << norm;
    }
    for (const auto& cv : o.value("categories").toArray()) {
        const QString c = cv.toString().trimmed();
        if (!c.isEmpty()) s.categories << c;
    }

    s.contentType = parseModrinthContentType(o.value("project_type").toString(), s.categories, s.loaders);
    s.websiteUrl = modrinthWebsiteUrl(s.contentType, s.slug.isEmpty() ? s.projectId : s.slug);

    det.fullDescription = o.value("body").toString();
    det.bodyFormat = "markdown";
    det.issuesUrl = o.value("issues_url").toString().trimmed();
    det.wikiUrl = o.value("wiki_url").toString().trimmed();
    if (o.value("license").isObject()) {
        det.licenseId = o.value("license").toObject().value("id").toString().trimmed();
    }

    for (const auto& gv : o.value("gallery").toArray()) {
        if (!gv.isObject()) continue;
        const auto go = gv.toObject();
        RemoteGalleryImage img;
        img.url = go.value("url").toString().trimmed();
        img.title = go.value("title").toString().trimmed();
        img.description = go.value("description").toString().trimmed();
        img.featured = go.value("featured").toBool(false);
        if (!img.url.isEmpty()) det.gallery.push_back(std::move(img));
    }

    if (!membersJson.isEmpty()) {
        const auto mdoc = QJsonDocument::fromJson(membersJson);
        if (mdoc.isArray()) {
            for (const auto& mv : mdoc.array()) {
                const auto uo = mv.toObject().value("user").toObject();
                const QString uname = uo.value("username").toString().trimmed();
                if (!uname.isEmpty() && !s.authors.contains(uname)) s.authors << uname;
            }
        }
    }

    det.loaded = !s.projectId.isEmpty();
    det.fetchedAtMs = QDateTime::currentMSecsSinceEpoch();
    return det;
}

QVector<RemoteVersionInfo> ModrinthProvider::parseVersionsResponse(const QByteArray& versionsJson,
                                                                   const QString& fallbackProjectId,
                                                                   QString* errorOut) {
    QVector<RemoteVersionInfo> out;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(versionsJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        if (errorOut) *errorOut = "Invalid versions JSON from Modrinth.";
        return out;
    }

    const auto arr = doc.array();
    out.reserve(arr.size());
    for (const auto& vv : arr) {
        if (!vv.isObject()) continue;
        const auto o = vv.toObject();
        RemoteVersionInfo v;
        v.providerId = ProviderId::Modrinth;
        v.projectId = o.value("project_id").toString(fallbackProjectId).trimmed();
        v.versionId = o.value("id").toString().trimmed();
        v.name = o.value("name").toString().trimmed();
        v.versionNumber = o.value("version_number").toString().trimmed();
        if (v.name.isEmpty()) v.name = v.versionNumber;
        v.channel = parseReleaseChannel(o.value("version_type").toString());
        v.publishedAt = o.value("date_published").toString().left(10);
        v.changelog = o.value("changelog").toString();
        v.allowsDirectDownload = true;

        for (const auto& gv : o.value("game_versions").toArray()) {
            const QString s = gv.toString().trimmed();
            if (!s.isEmpty()) v.mcVersions << s;
        }
        for (const auto& lv : o.value("loaders").toArray()) {
            const QString norm = normalizeLoaderLabel(lv.toString());
            if (!norm.isEmpty() && !v.loaders.contains(norm)) v.loaders << norm;
        }

        for (const auto& dv : o.value("dependencies").toArray()) {
            if (!dv.isObject()) continue;
            const auto doObj = dv.toObject();
            RemoteDependency dep;
            dep.providerId = ProviderId::Modrinth;
            dep.projectId = doObj.value("project_id").toString().trimmed();
            dep.versionId = doObj.value("version_id").toString().trimmed();
            dep.fileName = doObj.value("file_name").toString().trimmed();
            dep.type = parseDependencyType(doObj.value("dependency_type").toString());
            if (!dep.projectId.isEmpty() || !dep.fileName.isEmpty()) {
                v.dependencies.push_back(std::move(dep));
            }
        }

        for (const auto& fv : o.value("files").toArray()) {
            if (!fv.isObject()) continue;
            const auto fo = fv.toObject();
            RemoteVersionFile f;
            f.fileName = fo.value("filename").toString().trimmed();
            f.downloadUrl = fo.value("url").toString().trimmed();
            f.sizeBytes = static_cast<qint64>(fo.value("size").toDouble(-1));
            f.primary = fo.value("primary").toBool(false);
            const auto hashes = fo.value("hashes").toObject();
            f.sha1 = hashes.value("sha1").toString().trimmed().toLower();
            f.sha512 = hashes.value("sha512").toString().trimmed().toLower();
            if (!f.fileName.isEmpty() && !f.downloadUrl.isEmpty()) {
                v.files.push_back(std::move(f));
            }
        }

        if (!v.versionId.isEmpty() && !v.files.isEmpty()) {
            out.push_back(std::move(v));
        }
    }
    return out;
}

QVector<IdentifiedFileMatch> ModrinthProvider::parseVersionFilesHashResponse(
    const QByteArray& versionFilesJson,
    const QHash<QString, InstalledContentItem>& hashToItem) {
    QVector<IdentifiedFileMatch> matches;
    const auto doc = QJsonDocument::fromJson(versionFilesJson);
    if (!doc.isObject()) return matches;

    const auto root = doc.object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QString hashKey = it.key().trimmed().toLower();
        if (!hashToItem.contains(hashKey) || !it.value().isObject()) continue;
        const auto& localItem = hashToItem.value(hashKey);
        const auto vo = it.value().toObject();

        IdentifiedFileMatch m;
        m.relativePath = localItem.relativePath;
        m.sha1 = localItem.sha1;
        m.sha512 = localItem.sha512;
        m.providerId = ProviderId::Modrinth;
        m.projectId = vo.value("project_id").toString().trimmed();
        m.versionId = vo.value("id").toString().trimmed();
        m.versionNumber = vo.value("version_number").toString().trimmed();
        m.sourceUrl = m.projectId.isEmpty() ? QString() : QString("https://modrinth.com/project/%1").arg(m.projectId);
        if (!m.projectId.isEmpty() && !m.versionId.isEmpty()) {
            matches.push_back(std::move(m));
        }
    }
    return matches;
}

void ModrinthProvider::cancelSearch() {
    if (m_activeSearchReply) {
        QNetworkReply* r = m_activeSearchReply;
        m_activeSearchReply = nullptr;
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
}

void ModrinthProvider::emitCachedOrErrorSearch(const ProviderSearchQuery& query,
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
    fail.providerId = ProviderId::Modrinth;
    fail.requestId = query.requestId;
    fail.ok = false;
    fail.rateLimited = rateLimited;
    fail.retryAfterSeconds = retryAfterSec;
    fail.errorMessage = errMsg;
    emit searchFinished(fail);
}

void ModrinthProvider::search(const ProviderSearchQuery& query) {
    cancelSearch();
    m_activeSearchReqId = query.requestId;

    if (query.contentType == ContentType::WorldMap ||
        query.contentType == ContentType::TexturePack ||
        query.contentType == ContentType::ServerPlugin) {
        ProviderSearchPage unsupported;
        unsupported.providerId = ProviderId::Modrinth;
        unsupported.requestId = query.requestId;
        unsupported.ok = true;
        unsupported.unsupported = true;
        unsupported.totalHits = 0;
        unsupported.errorMessage = QString("Modrinth does not list %1. Use the CurseForge button or Repo / URL to import manually.")
                                       .arg(contentTypeName(query.contentType));
        emit searchFinished(unsupported);
        return;
    }

    const QUrl url = buildSearchUrl(query);
    const QString cacheKey = "modrinth:search:" + url.toString();
    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};

    if (!query.bypassCache && cached.found && !cached.expired) {
        auto page = parseSearchResponse(cached.payload, query);
        page.fromCache = true;
        page.cacheExpired = false;
        emit searchFinished(page);
        return;
    }

    if (m_offlineMode) {
        emitCachedOrErrorSearch(query, cached,
                                cached.found ? "Offline mode: showing cached Modrinth results."
                                             : "Offline mode enabled and no cached Modrinth search results exist for these filters.",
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
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const int retryAfter = reply->rawHeader("X-Ratelimit-Reset").toInt();
        const QByteArray payload = reply->readAll();
        const QString errStr = reply->errorString();
        updateRateLimitFromReply(reply);
        reply->deleteLater();

        // Stale-response protection: ignore replies from superseded searches
        if (reqId != m_activeSearchReqId) return;

        if (netErr == QNetworkReply::OperationCanceledError) {
            ProviderSearchPage cancelled;
            cancelled.providerId = ProviderId::Modrinth;
            cancelled.requestId = reqId;
            cancelled.cancelled = true;
            emit searchFinished(cancelled);
            return;
        }

        if (httpStatus == 429) {
            emitCachedOrErrorSearch(query, cached,
                                    QString("Modrinth rate limit reached (HTTP 429). Retry after ~%1s.").arg(qMax(5, retryAfter)),
                                    true, qMax(5, retryAfter));
            return;
        }

        if (netErr == QNetworkReply::TimeoutError) {
            if (cached.found) {
                emitCachedOrErrorSearch(query, cached,
                                        "Modrinth request timed out (showing cached results).",
                                        false, 0);
            } else {
                ProviderSearchPage toPage;
                toPage.providerId = ProviderId::Modrinth;
                toPage.requestId = reqId;
                toPage.ok = false;
                toPage.timedOut = true;
                toPage.errorMessage = "Modrinth request timed out after 12 seconds. Click Retry to try again.";
                emit searchFinished(toPage);
            }
            return;
        }

        if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
            emitCachedOrErrorSearch(query, cached,
                                    QString("Modrinth search request failed (%1).").arg(errStr),
                                    false, 0);
            return;
        }

        QString parseErr;
        auto page = parseSearchResponse(payload, query, &parseErr);
        if (!page.ok) {
            emitCachedOrErrorSearch(query, cached, parseErr, false, 0);
            return;
        }

        if (m_cache) {
            m_cache->put(cacheKey, ProviderId::Modrinth, "search", payload, ProviderCache::kSearchTtlMs);
        }
        emit searchFinished(page);
    });
}

void ModrinthProvider::fetchProjectDetails(const QString& projectId, bool bypassCache) {
    const QString cleanId = projectId.trimmed();
    if (cleanId.isEmpty()) return;

    const QString cacheKey = "modrinth:project:" + cleanId;
    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};

    if (!bypassCache && cached.found && !cached.expired) {
        auto det = parseProjectDetailsResponse(cached.payload);
        det.fromCache = true;
        det.cacheExpired = false;
        det.fetchedAtMs = cached.fetchedAtMs;
        emit projectDetailsFinished(ProviderId::Modrinth, cleanId, det, {});
        return;
    }

    if (m_offlineMode) {
        if (cached.found) {
            auto det = parseProjectDetailsResponse(cached.payload);
            det.fromCache = true;
            det.cacheExpired = cached.expired;
            det.fetchedAtMs = cached.fetchedAtMs;
            emit projectDetailsFinished(ProviderId::Modrinth, cleanId, det, {});
        } else {
            emit projectDetailsFinished(ProviderId::Modrinth, cleanId, {},
                                        "Offline mode: project details are not cached locally.");
        }
        return;
    }

    const QUrl url(QString("%1/project/%2").arg(QString::fromLatin1(kBaseUrl), QString::fromUtf8(QUrl::toPercentEncoding(cleanId))));
    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cleanId, cacheKey, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const auto err = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QString errStr = reply->errorString();
        updateRateLimitFromReply(reply);
        reply->deleteLater();

        if (err != QNetworkReply::NoError || status < 200 || status >= 300) {
            if (cached.found) {
                auto det = parseProjectDetailsResponse(cached.payload);
                det.fromCache = true;
                det.cacheExpired = cached.expired;
                det.fetchedAtMs = cached.fetchedAtMs;
                emit projectDetailsFinished(ProviderId::Modrinth, cleanId, det,
                                            QString("Using cached details (live refresh failed: %1)").arg(errStr));
                return;
            }
            emit projectDetailsFinished(ProviderId::Modrinth, cleanId, {},
                                        QString("Failed to load Modrinth project details: %1").arg(errStr));
            return;
        }

        if (m_cache) {
            m_cache->put(cacheKey, ProviderId::Modrinth, "project", body, ProviderCache::kDetailsTtlMs);
        }

        // Also fetch team members for full author attribution asynchronously
        const QUrl membersUrl(QString("%1/project/%2/members")
                                  .arg(QString::fromLatin1(kBaseUrl), QString::fromUtf8(QUrl::toPercentEncoding(cleanId))));
        QNetworkReply* mReply = m_nam.get(makeRequest(membersUrl));
        connect(mReply, &QNetworkReply::finished, this, [this, mReply, cleanId, body]() {
            if (m_destroying) { mReply->deleteLater(); return; }
            const QByteArray membersRaw = (mReply->error() == QNetworkReply::NoError) ? mReply->readAll() : QByteArray();
            mReply->deleteLater();
            QString parseErr;
            auto det = parseProjectDetailsResponse(body, membersRaw, &parseErr);
            emit projectDetailsFinished(ProviderId::Modrinth, cleanId, det, parseErr);
        });
    });
}

void ModrinthProvider::fetchVersions(const QString& projectId,
                                     const QString& mcVersionFilter,
                                     const QString& loaderFilter,
                                     bool bypassCache) {
    const QString cleanId = projectId.trimmed();
    if (cleanId.isEmpty()) return;

    const QUrl url = buildVersionsUrl(cleanId, mcVersionFilter, loaderFilter);
    const QString cacheKey = "modrinth:versions:" + url.toString();
    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};

    if (!bypassCache && cached.found && !cached.expired) {
        const auto vers = parseVersionsResponse(cached.payload, cleanId);
        emit versionsFinished(ProviderId::Modrinth, cleanId, vers, true, false, {});
        return;
    }

    if (m_offlineMode) {
        if (cached.found) {
            const auto vers = parseVersionsResponse(cached.payload, cleanId);
            emit versionsFinished(ProviderId::Modrinth, cleanId, vers, true, cached.expired, {});
        } else {
            emit versionsFinished(ProviderId::Modrinth, cleanId, {}, false, false,
                                  "Offline mode: no cached release list available for this project.");
        }
        return;
    }

    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cleanId, cacheKey, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const auto err = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QString errStr = reply->errorString();
        updateRateLimitFromReply(reply);
        reply->deleteLater();

        if (err != QNetworkReply::NoError || status < 200 || status >= 300) {
            if (cached.found) {
                const auto vers = parseVersionsResponse(cached.payload, cleanId);
                emit versionsFinished(ProviderId::Modrinth, cleanId, vers, true, cached.expired,
                                      QString("Showing cached releases (live refresh failed: %1)").arg(errStr));
                return;
            }
            emit versionsFinished(ProviderId::Modrinth, cleanId, {}, false, false,
                                  QString("Failed to load Modrinth versions: %1").arg(errStr));
            return;
        }

        QString parseErr;
        const auto vers = parseVersionsResponse(body, cleanId, &parseErr);
        if (parseErr.isEmpty() && m_cache) {
            m_cache->put(cacheKey, ProviderId::Modrinth, "versions", body, ProviderCache::kVersionsTtlMs);
        }
        emit versionsFinished(ProviderId::Modrinth, cleanId, vers, false, false, parseErr);
    });
}

void ModrinthProvider::identifyInstalledFiles(const QString& profileId,
                                              const QVector<InstalledContentItem>& items) {
    if (m_offlineMode || items.isEmpty()) return;

    QHash<QString, InstalledContentItem> sha512Map;
    QJsonArray hashesArr;
    for (const auto& it : items) {
        if (!it.isDirectory && !it.sha512.isEmpty() && it.providerId.isEmpty()) {
            const QString h = it.sha512.trimmed().toLower();
            if (!sha512Map.contains(h)) {
                sha512Map.insert(h, it);
                hashesArr.push_back(h);
            }
        }
    }
    if (hashesArr.isEmpty()) return;

    QJsonObject reqBody;
    reqBody["hashes"] = hashesArr;
    reqBody["algorithm"] = "sha512";

    const QUrl url(QString::fromLatin1(kBaseUrl) + "/version_files");
    QNetworkRequest req = makeRequest(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QNetworkReply* reply = m_nam.post(req, QJsonDocument(reqBody).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, profileId, sha512Map]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const auto err = reply->error();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        updateRateLimitFromReply(reply);
        reply->deleteLater();

        if (err != QNetworkReply::NoError || status < 200 || status >= 300) return;
        const auto matches = parseVersionFilesHashResponse(body, sha512Map);
        if (!matches.isEmpty()) {
            emit logMessage(LogSeverity::Info, "Modrinth",
                            QString("Identified %1 local file(s) via Modrinth SHA-512 hash lookup.")
                                .arg(matches.size()));
            emit filesIdentified(ProviderId::Modrinth, profileId, matches);
        }
    });
}

void ModrinthProvider::testConnection() {
    if (m_offlineMode) {
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::Modrinth;
        res.ok = false;
        res.resultingState = ProviderRuntimeState::TemporarilyUnavailable;
        res.message = "Offline mode is enabled. Disable Offline Mode to test live Modrinth API connectivity.";
        emit connectionTestFinished(res);
        return;
    }

    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    const QUrl url(QString::fromLatin1(kBaseUrl) + "/tag/loader");
    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, timer]() {
        if (m_destroying) { reply->deleteLater(); return; }
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::Modrinth;
        res.latencyMs = timer->elapsed();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        updateRateLimitFromReply(reply);
        reply->deleteLater();

        if (err == QNetworkReply::NoError && status >= 200 && status < 300) {
            res.ok = true;
            res.resultingState = ProviderRuntimeState::Enabled;
            res.message = QString("Connected to official Modrinth API v2 (%1 ms).").arg(res.latencyMs);
            m_state = ProviderRuntimeState::Enabled;
            m_statusMessage = res.message;
        } else if (status == 429) {
            res.ok = false;
            res.resultingState = ProviderRuntimeState::RateLimited;
            res.message = "Modrinth API rate limit reached (HTTP 429).";
        } else {
            res.ok = false;
            res.resultingState = ProviderRuntimeState::TemporarilyUnavailable;
            res.message = QString("Modrinth connection failed (HTTP %1: %2).").arg(status).arg(errStr);
            m_state = ProviderRuntimeState::TemporarilyUnavailable;
            m_statusMessage = res.message;
        }
        emit stateChanged(ProviderId::Modrinth);
        emit connectionTestFinished(res);
    });
}

QUrl ModrinthProvider::buildProjectsBatchUrl(const QStringList& projectIds) {
    QJsonArray arr;
    for (const QString& id : projectIds) {
        const QString c = id.trimmed();
        if (!c.isEmpty()) arr.push_back(c);
    }
    QUrl url(QString::fromLatin1(kBaseUrl) + "/projects");
    QUrlQuery q;
    q.addQueryItem("ids", QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    url.setQuery(q);
    return url;
}

QHash<QString, RemoteProjectSummary> ModrinthProvider::parseProjectsBatchResponse(const QByteArray& projectsJson) {
    QHash<QString, RemoteProjectSummary> out;
    const auto doc = QJsonDocument::fromJson(projectsJson);
    if (!doc.isArray()) return out;
    for (const auto& pv : doc.array()) {
        if (!pv.isObject()) continue;
        const QByteArray single = QJsonDocument(pv.toObject()).toJson(QJsonDocument::Compact);
        const auto det = parseProjectDetailsResponse(single);
        if (!det.summary.projectId.isEmpty()) {
            out.insert(det.summary.projectId, det.summary);
        }
    }
    return out;
}

QHash<QString, RemoteVersionInfo> ModrinthProvider::parseVersionFilesDetailedResponse(const QByteArray& versionFilesJson) {
    QHash<QString, RemoteVersionInfo> out;
    const auto doc = QJsonDocument::fromJson(versionFilesJson);
    if (!doc.isObject()) return out;
    const auto root = doc.object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QString hashKey = it.key().trimmed().toLower();
        if (hashKey.isEmpty() || !it.value().isObject()) continue;
        QJsonArray singleArr;
        singleArr.push_back(it.value().toObject());
        const auto parsed = parseVersionsResponse(QJsonDocument(singleArr).toJson(QJsonDocument::Compact));
        if (!parsed.isEmpty()) {
            out.insert(hashKey, parsed.first());
        }
    }
    return out;
}

void ModrinthProvider::fetchVersionFilesBySha512Batch(const QStringList& sha512Hashes, bool bypassCache) {
    QStringList uniqueHashes;
    QSet<QString> seen;
    for (const QString& h : sha512Hashes) {
        const QString low = h.trimmed().toLower();
        if (!low.isEmpty() && !seen.contains(low)) {
            seen.insert(low);
            uniqueHashes.push_back(low);
        }
    }

    auto resultMap = std::make_shared<QHash<QString, RemoteVersionInfo>>();
    QStringList missing;
    bool usedCache = false;
    for (const QString& h : uniqueHashes) {
        const QString cKey = "modrinth:vfile:sha512:" + h;
        const CachedApiEntry cached = m_cache ? m_cache->get(cKey) : CachedApiEntry{};
        if (cached.found && (!cached.expired || m_offlineMode) && !bypassCache) {
            usedCache = true;
            if (!cached.payload.isEmpty() && cached.payload != "{}") {
                QJsonObject wrap;
                wrap.insert(h, QJsonDocument::fromJson(cached.payload).object());
                const auto parsed = parseVersionFilesDetailedResponse(QJsonDocument(wrap).toJson(QJsonDocument::Compact));
                if (parsed.contains(h)) resultMap->insert(h, parsed.value(h));
            }
        } else if (!m_offlineMode) {
            missing.push_back(h);
        }
    }

    if (missing.isEmpty() || m_offlineMode) {
        const QString notice = m_offlineMode
                                   ? QString("Offline mode: used cached hash metadata (%1 matched).").arg(resultMap->size())
                                   : QString();
        QTimer::singleShot(0, this, [this, resultMap, usedCache, notice]() {
            if (!m_destroying) emit versionFilesBatchFinished(*resultMap, 0, usedCache, notice);
        });
        return;
    }

    // Chunk into batches of <=100 hashes per Modrinth POST /v2/version_files call (§21)
    static constexpr int kBatchSize = 100;
    QVector<QStringList> chunks;
    for (int i = 0; i < missing.size(); i += kBatchSize) {
        chunks.push_back(missing.mid(i, kBatchSize));
    }

    struct State {
        int remaining = 0;
        int requestsMade = 0;
        bool usedCache = false;
        QStringList notices;
    };
    auto st = std::make_shared<State>();
    st->remaining = chunks.size();
    st->usedCache = usedCache;

    for (const QStringList& chunk : chunks) {
        QJsonObject reqBody;
        reqBody["hashes"] = QJsonArray::fromStringList(chunk);
        reqBody["algorithm"] = "sha512";

        const QUrl url(QString::fromLatin1(kBaseUrl) + "/version_files");
        QNetworkRequest req = makeRequest(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        ++st->requestsMade;

        QNetworkReply* reply = m_nam.post(req, QJsonDocument(reqBody).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this, [this, reply, chunk, resultMap, st]() {
            if (m_destroying) { reply->deleteLater(); return; }
            const auto err = reply->error();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            updateRateLimitFromReply(reply);
            reply->deleteLater();

            if (err == QNetworkReply::NoError && status >= 200 && status < 300) {
                const auto parsed = parseVersionFilesDetailedResponse(body);
                const auto rootObj = QJsonDocument::fromJson(body).object();
                for (const QString& h : chunk) {
                    if (parsed.contains(h)) {
                        resultMap->insert(h, parsed.value(h));
                        if (m_cache && rootObj.value(h).isObject()) {
                            m_cache->put("modrinth:vfile:sha512:" + h, ProviderId::Modrinth, "version_file",
                                         QJsonDocument(rootObj.value(h).toObject()).toJson(QJsonDocument::Compact),
                                         ProviderCache::kDetailsTtlMs);
                        }
                    } else if (m_cache) {
                        // Cache negative hash miss briefly (6h) to avoid re-querying local custom JARs repeatedly
                        m_cache->put("modrinth:vfile:sha512:" + h, ProviderId::Modrinth, "version_file",
                                     QByteArray("{}"), 6LL * 3600LL * 1000LL);
                    }
                }
            } else {
                st->notices << QString("Modrinth hash lookup batch returned HTTP %1.").arg(status);
            }

            if (--st->remaining == 0) {
                emit versionFilesBatchFinished(*resultMap, st->requestsMade, st->usedCache, st->notices.join(" "));
            }
        });
    }
}

void ModrinthProvider::fetchProjectsBatch(const QStringList& projectIds, bool bypassCache) {
    QStringList uniqueIds;
    QSet<QString> seen;
    for (const QString& id : projectIds) {
        const QString c = id.trimmed();
        if (!c.isEmpty() && !seen.contains(c)) {
            seen.insert(c);
            uniqueIds.push_back(c);
        }
    }

    auto resultMap = std::make_shared<QHash<QString, RemoteProjectSummary>>();
    QStringList missing;
    bool usedCache = false;
    for (const QString& id : uniqueIds) {
        const QString cKey = "modrinth:project:" + id;
        const CachedApiEntry cached = m_cache ? m_cache->get(cKey) : CachedApiEntry{};
        if (cached.found && (!cached.expired || m_offlineMode) && !bypassCache) {
            usedCache = true;
            const auto det = parseProjectDetailsResponse(cached.payload);
            if (!det.summary.projectId.isEmpty()) resultMap->insert(det.summary.projectId, det.summary);
        } else if (!m_offlineMode) {
            missing.push_back(id);
        }
    }

    if (missing.isEmpty() || m_offlineMode) {
        const QString notice = m_offlineMode
                                   ? QString("Offline mode: used cached project metadata (%1 loaded).").arg(resultMap->size())
                                   : QString();
        QTimer::singleShot(0, this, [this, resultMap, usedCache, notice]() {
            if (!m_destroying) emit projectsBatchFinished(*resultMap, 0, usedCache, notice);
        });
        return;
    }

    static constexpr int kBatchSize = 100;
    QVector<QStringList> chunks;
    for (int i = 0; i < missing.size(); i += kBatchSize) {
        chunks.push_back(missing.mid(i, kBatchSize));
    }

    struct State {
        int remaining = 0;
        int requestsMade = 0;
        bool usedCache = false;
        QStringList notices;
    };
    auto st = std::make_shared<State>();
    st->remaining = chunks.size();
    st->usedCache = usedCache;

    for (const QStringList& chunk : chunks) {
        const QUrl url = buildProjectsBatchUrl(chunk);
        ++st->requestsMade;
        QNetworkReply* reply = m_nam.get(makeRequest(url));
        connect(reply, &QNetworkReply::finished, this, [this, reply, resultMap, st]() {
            if (m_destroying) { reply->deleteLater(); return; }
            const auto err = reply->error();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            updateRateLimitFromReply(reply);
            reply->deleteLater();

            if (err == QNetworkReply::NoError && status >= 200 && status < 300) {
                const auto parsed = parseProjectsBatchResponse(body);
                const auto arr = QJsonDocument::fromJson(body).array();
                for (const auto& pv : arr) {
                    if (!pv.isObject()) continue;
                    const auto po = pv.toObject();
                    const QString pid = po.value("id").toString().trimmed();
                    if (!pid.isEmpty() && m_cache) {
                        m_cache->put("modrinth:project:" + pid, ProviderId::Modrinth, "project_details",
                                     QJsonDocument(po).toJson(QJsonDocument::Compact),
                                     ProviderCache::kDetailsTtlMs);
                    }
                }
                for (auto it = parsed.constBegin(); it != parsed.constEnd(); ++it) {
                    resultMap->insert(it.key(), it.value());
                }
            } else {
                st->notices << QString("Modrinth batch projects lookup returned HTTP %1.").arg(status);
            }

            if (--st->remaining == 0) {
                emit projectsBatchFinished(*resultMap, st->requestsMade, st->usedCache, st->notices.join(" "));
            }
        });
    }
}

} // namespace hiko
