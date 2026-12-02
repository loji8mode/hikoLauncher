#include "RepoDirectProvider.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrlQuery>

namespace hiko {

namespace {

constexpr const char* kUserAgent = "hikoLauncher/0.3.1 (Linux; Qt6)";
constexpr qint64 kRepoDetailsTtlMs = 20LL * 60LL * 1000LL;
constexpr qint64 kRepoReleasesTtlMs = 10LL * 60LL * 1000LL;

bool isSafeSegment(const QString& seg) {
    static const QRegularExpression re("^[A-Za-z0-9._-]+$");
    return !seg.isEmpty() && seg != "." && seg != ".." && re.match(seg).hasMatch();
}

bool isCandidateContentAsset(const QString& fileName) {
    const QString lower = fileName.trimmed().toLower();
    if (!(lower.endsWith(".jar") || lower.endsWith(".zip") || lower.endsWith(".litemod"))) {
        return false;
    }
    if (lower.endsWith("-sources.jar") || lower.endsWith("-javadoc.jar")
        || lower.endsWith("-dev.jar") || lower.endsWith("-dev-shadow.jar")
        || lower.endsWith("-api.jar")) {
        return false;
    }
    return true;
}

bool isAllowedDirectExtension(const QString& fileName, ContentType type) {
    const QString lower = fileName.trimmed().toLower();
    switch (type) {
        case ContentType::Mod:
            return lower.endsWith(".jar") || lower.endsWith(".zip") || lower.endsWith(".litemod");
        case ContentType::ResourcePack:
        case ContentType::ShaderPack:
        case ContentType::DataPack:
        case ContentType::TexturePack:
        case ContentType::WorldMap:
            return lower.endsWith(".zip");
        case ContentType::Modpack:
            return lower.endsWith(".mrpack") || lower.endsWith(".zip");
        case ContentType::ServerPlugin:
            return lower.endsWith(".jar");
    }
    return lower.endsWith(".jar") || lower.endsWith(".zip");
}

} // namespace

// ================= GitHubProvider =================

GitHubProvider::GitHubProvider(ProviderCache* cache, QObject* parent)
    : IContentProvider(parent), m_cache(cache) {}

GitHubProvider::~GitHubProvider() {
    m_destroying = true;
}

ProviderDescriptor GitHubProvider::descriptor() const {
    ProviderDescriptor d;
    d.id = ProviderId::GitHub;
    d.key = providerIdKey(ProviderId::GitHub);
    d.displayName = providerDisplayName(ProviderId::GitHub);
    d.capabilities = ProviderCapability::RepositoryReleases
                   | ProviderCapability::DirectDownload
                   | ProviderCapability::ProjectDetails
                   | ProviderCapability::VersionList;
    d.state = m_state;
    d.supportedTypesText = "Mods, Resource Packs, Shaders, Data Packs (via repo URL)";
    d.statusMessage = m_statusMessage;
    d.notes = "Inspects public GitHub repository releases via GitHub REST API v3. Does not provide structured Minecraft search; compatibility is marked unknown until locally inspected.";
    d.apiBaseUrl = kBaseUrl;
    d.rateLimitResetMs = m_rateLimitResetMs;
    return d;
}

bool GitHubProvider::parseRepoIdentifier(const QString& input,
                                         QString* ownerOut,
                                         QString* repoOut,
                                         QString* errorOut) {
    QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) {
        if (errorOut) *errorOut = "Enter a GitHub repository URL or owner/repo.";
        return false;
    }

    QString path;
    if (trimmed.contains("://")) {
        const QUrl u(trimmed);
        if (!u.isValid() || u.scheme().toLower() != "https") {
            if (errorOut) *errorOut = "GitHub repository URLs must use https://.";
            return false;
        }
        const QString host = u.host().toLower();
        if (host != "github.com" && host != "www.github.com") {
            if (errorOut) *errorOut = "Repository URL must point to github.com.";
            return false;
        }
        path = u.path();
    } else if (trimmed.startsWith("github.com/", Qt::CaseInsensitive)) {
        path = trimmed.mid(QStringLiteral("github.com/").size());
    } else if (trimmed.startsWith("www.github.com/", Qt::CaseInsensitive)) {
        path = trimmed.mid(QStringLiteral("www.github.com/").size());
    } else {
        path = trimmed;
    }

    const QStringList parts = path.split('/', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        if (errorOut) *errorOut = "Expected format 'https://github.com/owner/repo' or 'owner/repo'.";
        return false;
    }

    QString owner = parts[0].trimmed();
    QString repo = parts[1].trimmed();
    if (repo.endsWith(".git", Qt::CaseInsensitive)) repo.chop(4);
    if (!isSafeSegment(owner) || !isSafeSegment(repo)) {
        if (errorOut) *errorOut = "Invalid GitHub owner or repository name.";
        return false;
    }
    if (ownerOut) *ownerOut = owner;
    if (repoOut) *repoOut = repo;
    return true;
}

QUrl GitHubProvider::buildRepoUrl(const QString& owner, const QString& repo) {
    return QUrl(QString("%1/repos/%2/%3").arg(kBaseUrl, QString::fromUtf8(QUrl::toPercentEncoding(owner)),
                                              QString::fromUtf8(QUrl::toPercentEncoding(repo))));
}

QUrl GitHubProvider::buildReleasesUrl(const QString& owner, const QString& repo, int perPage) {
    QUrl u(QString("%1/repos/%2/%3/releases").arg(kBaseUrl, QString::fromUtf8(QUrl::toPercentEncoding(owner)),
                                                  QString::fromUtf8(QUrl::toPercentEncoding(repo))));
    QUrlQuery q;
    q.addQueryItem("per_page", QString::number(qBound(1, perPage, 50)));
    u.setQuery(q);
    return u;
}

RemoteProjectDetails GitHubProvider::parseRepoDetailsResponse(const QByteArray& json,
                                                              ContentType contentType,
                                                              QString* errorOut) {
    RemoteProjectDetails det;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid JSON received from GitHub repository API.";
        return det;
    }

    const auto o = doc.object();
    const QString fullName = o.value("full_name").toString().trimmed();
    if (fullName.isEmpty()) {
        if (errorOut) *errorOut = o.value("message").toString("GitHub repository not found.");
        return det;
    }

    det.summary.providerId = ProviderId::GitHub;
    det.summary.projectId = fullName;
    det.summary.slug = fullName;
    det.summary.name = o.value("name").toString(fullName);
    det.summary.summary = o.value("description").toString().trimmed();
    if (det.summary.summary.isEmpty()) {
        det.summary.summary = "GitHub repository release source (compatibility verified locally on install).";
    }
    det.summary.contentType = contentType;
    const auto ownerObj = o.value("owner").toObject();
    const QString ownerLogin = ownerObj.value("login").toString().trimmed();
    if (!ownerLogin.isEmpty()) det.summary.authors << ownerLogin;
    det.summary.iconUrl = ownerObj.value("avatar_url").toString().trimmed();
    det.summary.websiteUrl = o.value("html_url").toString().trimmed();
    det.summary.sourceRepoUrl = det.summary.websiteUrl;
    det.summary.followers = o.value("stargazers_count").toInteger(0);
    det.summary.updatedAt = o.value("pushed_at").toString(o.value("updated_at").toString());
    det.summary.createdAt = o.value("created_at").toString();
    det.summary.allowsDirectDownload = true;

    for (const auto& tv : o.value("topics").toArray()) {
        const QString t = tv.toString().trimmed();
        if (!t.isEmpty()) det.summary.categories << t;
    }

    det.issuesUrl = det.summary.websiteUrl.isEmpty() ? QString() : (det.summary.websiteUrl + "/issues");
    det.licenseId = o.value("license").toObject().value("spdx_id").toString().trimmed();
    det.fullDescription = QString("# %1\n\n%2\n\n*Source: GitHub repository (`%3`). Release artifacts are not structured by Minecraft version/loader; hikoLauncher inspects downloaded files locally before installation.*")
                              .arg(det.summary.name, det.summary.summary, fullName);
    det.bodyFormat = "markdown";
    det.loaded = true;
    det.fetchedAtMs = QDateTime::currentMSecsSinceEpoch();
    return det;
}

QVector<RemoteVersionInfo> GitHubProvider::parseReleasesResponse(const QByteArray& json,
                                                                 const QString& canonicalRepoId,
                                                                 QString* errorOut) {
    QVector<RemoteVersionInfo> out;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        if (errorOut) *errorOut = "Invalid JSON received from GitHub releases API.";
        return out;
    }

    const auto arr = doc.array();
    out.reserve(arr.size());
    for (const auto& rv : arr) {
        if (!rv.isObject()) continue;
        const auto o = rv.toObject();
        if (o.value("draft").toBool(false)) continue;

        RemoteVersionInfo v;
        v.providerId = ProviderId::GitHub;
        v.projectId = canonicalRepoId;
        v.versionId = QString::number(o.value("id").toInteger(0));
        const QString tag = o.value("tag_name").toString().trimmed();
        v.versionNumber = tag.isEmpty() ? v.versionId : tag;
        v.name = o.value("name").toString().trimmed();
        if (v.name.isEmpty()) v.name = v.versionNumber;
        v.channel = o.value("prerelease").toBool(false)
                        ? RemoteReleaseChannel::Beta
                        : RemoteReleaseChannel::Release;
        v.publishedAt = o.value("published_at").toString().trimmed();
        v.changelog = o.value("body").toString();
        v.officialPageUrl = o.value("html_url").toString().trimmed();

        const auto assets = o.value("assets").toArray();
        bool foundPrimary = false;
        for (const auto& av : assets) {
            if (!av.isObject()) continue;
            const auto ao = av.toObject();
            const QString fname = ao.value("name").toString().trimmed();
            const QString dlUrl = ao.value("browser_download_url").toString().trimmed();
            if (!isCandidateContentAsset(fname)) continue;
            const QUrl u(dlUrl);
            if (!u.isValid() || u.scheme().toLower() != "https") continue;

            RemoteVersionFile f;
            f.fileName = fname;
            f.downloadUrl = dlUrl;
            f.sizeBytes = ao.value("size").toInteger(-1);
            f.primary = !foundPrimary;
            foundPrimary = true;
            v.files.push_back(std::move(f));
        }

        if (!v.files.isEmpty()) {
            v.allowsDirectDownload = true;
            out.push_back(std::move(v));
        }
    }
    return out;
}

QNetworkRequest GitHubProvider::makeRequest(const QUrl& url) const {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    if (!m_token.isEmpty()) {
        req.setRawHeader("Authorization", ("Bearer " + m_token).toUtf8());
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);
    return req;
}

void GitHubProvider::search(const ProviderSearchQuery& query) {
    ProviderSearchPage page;
    page.providerId = ProviderId::GitHub;
    page.requestId = query.requestId;
    page.ok = false;
    page.errorMessage = "GitHub does not provide general Minecraft catalog search. Use 'Repo / URL' to inspect a specific GitHub repository's releases.";
    emit searchFinished(page);
}

void GitHubProvider::fetchProjectDetails(const QString& repoSpec, bool bypassCache) {
    QString owner, repo, err;
    if (!parseRepoIdentifier(repoSpec, &owner, &repo, &err)) {
        emit projectDetailsFinished(ProviderId::GitHub, repoSpec, {}, err);
        return;
    }

    const QString canonical = owner + "/" + repo;
    const QUrl url = buildRepoUrl(owner, repo);
    const QString cacheKey = "github:repo:" + url.toString();

    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};
    if (cached.found && !cached.expired && !bypassCache) {
        auto det = parseRepoDetailsResponse(cached.payload, ContentType::Mod);
        if (det.loaded) {
            det.fromCache = true;
            emit projectDetailsFinished(ProviderId::GitHub, canonical, det, {});
            return;
        }
    }

    if (m_offlineMode) {
        if (cached.found) {
            auto det = parseRepoDetailsResponse(cached.payload);
            if (det.loaded) {
                det.fromCache = true;
                det.cacheExpired = cached.expired;
                emit projectDetailsFinished(ProviderId::GitHub, canonical, det, {});
                return;
            }
        }
        emit projectDetailsFinished(ProviderId::GitHub, canonical, {},
                                    "Offline mode is active and no cached GitHub repository metadata is available.");
        return;
    }

    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cacheKey, canonical, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QByteArray remHdr = reply->rawHeader("X-RateLimit-Remaining");
        const QByteArray resetHdr = reply->rawHeader("X-RateLimit-Reset");
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if ((httpStatus == 403 && remHdr == "0") || httpStatus == 429) {
            const qint64 resetSec = resetHdr.toLongLong();
            m_rateLimitResetMs = resetSec > 0 ? resetSec * 1000LL : (QDateTime::currentMSecsSinceEpoch() + 60000LL);
            m_state = ProviderRuntimeState::RateLimited;
            m_statusMessage = "GitHub API rate limit reached.";
            emit stateChanged(ProviderId::GitHub);
            if (cached.found) {
                auto det = parseRepoDetailsResponse(cached.payload);
                if (det.loaded) {
                    det.fromCache = true;
                    det.cacheExpired = true;
                    emit projectDetailsFinished(ProviderId::GitHub, canonical, det, {});
                    return;
                }
            }
            emit projectDetailsFinished(ProviderId::GitHub, canonical, {},
                                        "GitHub API rate limit exceeded. Try again later.");
            return;
        }

        if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
            if (cached.found) {
                auto det = parseRepoDetailsResponse(cached.payload);
                if (det.loaded) {
                    det.fromCache = true;
                    det.cacheExpired = true;
                    emit projectDetailsFinished(ProviderId::GitHub, canonical, det, {});
                    return;
                }
            }
            const QString msg = httpStatus == 404
                                    ? QString("GitHub repository '%1' was not found (or is private).").arg(canonical)
                                    : QString("GitHub API error (%1): %2").arg(httpStatus).arg(errStr);
            emit projectDetailsFinished(ProviderId::GitHub, canonical, {}, msg);
            return;
        }

        QString perr;
        auto det = parseRepoDetailsResponse(body, ContentType::Mod, &perr);
        if (!det.loaded) {
            emit projectDetailsFinished(ProviderId::GitHub, canonical, {}, perr);
            return;
        }
        if (m_cache) m_cache->put(cacheKey, ProviderId::GitHub, "details", body, kRepoDetailsTtlMs);
        if (m_state != ProviderRuntimeState::Available) {
            m_state = ProviderRuntimeState::Available;
            m_statusMessage = "Ready for GitHub repository release URLs";
            emit stateChanged(ProviderId::GitHub);
        }
        emit projectDetailsFinished(ProviderId::GitHub, canonical, det, {});
    });
}

void GitHubProvider::fetchVersions(const QString& repoSpec,
                                   const QString& /*mcVersionFilter*/,
                                   const QString& /*loaderFilter*/,
                                   bool bypassCache) {
    QString owner, repo, err;
    if (!parseRepoIdentifier(repoSpec, &owner, &repo, &err)) {
        emit versionsFinished(ProviderId::GitHub, repoSpec, {}, false, false, err);
        return;
    }

    const QString canonical = owner + "/" + repo;
    const QUrl url = buildReleasesUrl(owner, repo);
    const QString cacheKey = "github:releases:" + url.toString();

    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};
    if (cached.found && !cached.expired && !bypassCache) {
        QString perr;
        const auto vers = parseReleasesResponse(cached.payload, canonical, &perr);
        if (perr.isEmpty()) {
            emit versionsFinished(ProviderId::GitHub, canonical, vers, true, false, {});
            return;
        }
    }

    if (m_offlineMode) {
        if (cached.found) {
            QString perr;
            const auto vers = parseReleasesResponse(cached.payload, canonical, &perr);
            if (perr.isEmpty()) {
                emit versionsFinished(ProviderId::GitHub, canonical, vers, true, cached.expired, {});
                return;
            }
        }
        emit versionsFinished(ProviderId::GitHub, canonical, {}, false, false,
                              "Offline mode is active and no cached GitHub releases are available.");
        return;
    }

    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cacheKey, canonical, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
            if (cached.found) {
                QString perr;
                const auto vers = parseReleasesResponse(cached.payload, canonical, &perr);
                if (perr.isEmpty()) {
                    emit versionsFinished(ProviderId::GitHub, canonical, vers, true, true, {});
                    return;
                }
            }
            emit versionsFinished(ProviderId::GitHub, canonical, {}, false, false,
                                  QString("Failed to load GitHub releases (%1): %2").arg(httpStatus).arg(errStr));
            return;
        }

        QString perr;
        const auto vers = parseReleasesResponse(body, canonical, &perr);
        if (!perr.isEmpty()) {
            emit versionsFinished(ProviderId::GitHub, canonical, {}, false, false, perr);
            return;
        }
        if (m_cache) m_cache->put(cacheKey, ProviderId::GitHub, "versions", body, kRepoReleasesTtlMs);
        emit versionsFinished(ProviderId::GitHub, canonical, vers, false, false, {});
    });
}

void GitHubProvider::testConnection() {
    if (m_offlineMode) {
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::GitHub;
        res.ok = false;
        res.resultingState = ProviderRuntimeState::TemporarilyUnavailable;
        res.message = "Launcher is in Offline Mode.";
        emit connectionTestFinished(res);
        return;
    }

    QElapsedTimer timer;
    timer.start();
    QNetworkReply* reply = m_nam.get(makeRequest(QUrl(QString("%1/rate_limit").arg(kBaseUrl))));
    connect(reply, &QNetworkReply::finished, this, [this, reply, timer]() {
        if (m_destroying) { reply->deleteLater(); return; }
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::GitHub;
        res.latencyMs = timer.elapsed();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray rem = reply->rawHeader("X-RateLimit-Remaining");
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (netErr == QNetworkReply::NoError && status >= 200 && status < 300) {
            res.ok = true;
            res.resultingState = ProviderRuntimeState::Available;
            res.message = QString("GitHub API reachable (%1 ms; %2 requests remaining).")
                              .arg(res.latencyMs)
                              .arg(rem.isEmpty() ? QString("?") : QString::fromUtf8(rem));
        } else {
            res.ok = false;
            res.resultingState = (status == 403 || status == 429)
                                     ? ProviderRuntimeState::RateLimited
                                     : ProviderRuntimeState::TemporarilyUnavailable;
            res.message = QString("GitHub API test failed (%1): %2").arg(status).arg(errStr);
        }
        m_state = res.resultingState;
        m_statusMessage = res.message;
        emit stateChanged(ProviderId::GitHub);
        emit connectionTestFinished(res);
    });
}

// ================= GitLabProvider =================

GitLabProvider::GitLabProvider(ProviderCache* cache, QObject* parent)
    : IContentProvider(parent), m_cache(cache) {}

GitLabProvider::~GitLabProvider() {
    m_destroying = true;
}

ProviderDescriptor GitLabProvider::descriptor() const {
    ProviderDescriptor d;
    d.id = ProviderId::GitLab;
    d.key = providerIdKey(ProviderId::GitLab);
    d.displayName = providerDisplayName(ProviderId::GitLab);
    d.capabilities = ProviderCapability::RepositoryReleases
                   | ProviderCapability::DirectDownload
                   | ProviderCapability::ProjectDetails
                   | ProviderCapability::VersionList;
    d.state = m_state;
    d.supportedTypesText = "Mods, Resource Packs, Shaders, Data Packs (via project URL)";
    d.statusMessage = m_statusMessage;
    d.notes = "Inspects public GitLab.com project releases via GitLab REST API v4. Compatibility is marked unknown until downloaded artifacts are locally inspected.";
    d.apiBaseUrl = kBaseUrl;
    d.rateLimitResetMs = m_rateLimitResetMs;
    return d;
}

bool GitLabProvider::parseProjectPath(const QString& input, QString* fullPathOut, QString* errorOut) {
    QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) {
        if (errorOut) *errorOut = "Enter a GitLab project URL or group/project path.";
        return false;
    }

    QString path;
    if (trimmed.contains("://")) {
        const QUrl u(trimmed);
        if (!u.isValid() || u.scheme().toLower() != "https") {
            if (errorOut) *errorOut = "GitLab project URLs must use https://.";
            return false;
        }
        const QString host = u.host().toLower();
        if (host != "gitlab.com" && host != "www.gitlab.com") {
            if (errorOut) *errorOut = "Project URL must point to gitlab.com.";
            return false;
        }
        path = u.path();
    } else if (trimmed.startsWith("gitlab.com/", Qt::CaseInsensitive)) {
        path = trimmed.mid(QStringLiteral("gitlab.com/").size());
    } else {
        path = trimmed;
    }

    const int dashIdx = path.indexOf("/-/");
    if (dashIdx >= 0) path = path.left(dashIdx);

    QStringList parts = path.split('/', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        if (errorOut) *errorOut = "Expected format 'https://gitlab.com/group/project' (subgroups supported).";
        return false;
    }
    if (parts.last().endsWith(".git", Qt::CaseInsensitive)) {
        parts.last().chop(4);
    }
    for (const QString& seg : parts) {
        if (!isSafeSegment(seg)) {
            if (errorOut) *errorOut = "Invalid GitLab group or project path segment.";
            return false;
        }
    }
    if (fullPathOut) *fullPathOut = parts.join('/');
    return true;
}

QUrl GitLabProvider::buildProjectUrl(const QString& fullPath) {
    const QString enc = QString::fromUtf8(QUrl::toPercentEncoding(fullPath));
    return QUrl(QString("%1/projects/%2").arg(kBaseUrl, enc));
}

QUrl GitLabProvider::buildReleasesUrl(const QString& fullPath, int perPage) {
    const QString enc = QString::fromUtf8(QUrl::toPercentEncoding(fullPath));
    QUrl u(QString("%1/projects/%2/releases").arg(kBaseUrl, enc));
    QUrlQuery q;
    q.addQueryItem("per_page", QString::number(qBound(1, perPage, 50)));
    u.setQuery(q);
    return u;
}

RemoteProjectDetails GitLabProvider::parseProjectDetailsResponse(const QByteArray& json,
                                                                 ContentType contentType,
                                                                 QString* errorOut) {
    RemoteProjectDetails det;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid JSON received from GitLab project API.";
        return det;
    }

    const auto o = doc.object();
    const QString pathWithNs = o.value("path_with_namespace").toString().trimmed();
    if (pathWithNs.isEmpty()) {
        if (errorOut) *errorOut = o.value("message").toString("GitLab project not found.");
        return det;
    }

    det.summary.providerId = ProviderId::GitLab;
    det.summary.projectId = pathWithNs;
    det.summary.slug = pathWithNs;
    det.summary.name = o.value("name").toString(pathWithNs);
    det.summary.summary = o.value("description").toString().trimmed();
    if (det.summary.summary.isEmpty()) {
        det.summary.summary = "GitLab project release source (compatibility verified locally on install).";
    }
    det.summary.contentType = contentType;
    const QString nsName = o.value("namespace").toObject().value("name").toString().trimmed();
    if (!nsName.isEmpty()) det.summary.authors << nsName;
    det.summary.iconUrl = o.value("avatar_url").toString().trimmed();
    det.summary.websiteUrl = o.value("web_url").toString().trimmed();
    det.summary.sourceRepoUrl = det.summary.websiteUrl;
    det.summary.followers = o.value("star_count").toInteger(0);
    det.summary.updatedAt = o.value("last_activity_at").toString();
    det.summary.createdAt = o.value("created_at").toString();
    det.summary.allowsDirectDownload = true;

    for (const auto& tv : o.value("topics").toArray()) {
        const QString t = tv.toString().trimmed();
        if (!t.isEmpty()) det.summary.categories << t;
    }

    det.issuesUrl = det.summary.websiteUrl.isEmpty() ? QString() : (det.summary.websiteUrl + "/-/issues");
    det.fullDescription = QString("# %1\n\n%2\n\n*Source: GitLab project (`%3`). Release artifacts are not structured by Minecraft version/loader; hikoLauncher inspects downloaded files locally before installation.*")
                              .arg(det.summary.name, det.summary.summary, pathWithNs);
    det.bodyFormat = "markdown";
    det.loaded = true;
    det.fetchedAtMs = QDateTime::currentMSecsSinceEpoch();
    return det;
}

QVector<RemoteVersionInfo> GitLabProvider::parseReleasesResponse(const QByteArray& json,
                                                                 const QString& canonicalPath,
                                                                 QString* errorOut) {
    QVector<RemoteVersionInfo> out;
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        if (errorOut) *errorOut = "Invalid JSON received from GitLab releases API.";
        return out;
    }

    const auto arr = doc.array();
    out.reserve(arr.size());
    for (const auto& rv : arr) {
        if (!rv.isObject()) continue;
        const auto o = rv.toObject();
        RemoteVersionInfo v;
        v.providerId = ProviderId::GitLab;
        v.projectId = canonicalPath;
        const QString tag = o.value("tag_name").toString().trimmed();
        v.versionId = tag;
        v.versionNumber = tag;
        v.name = o.value("name").toString(tag).trimmed();
        v.channel = (tag.contains("alpha", Qt::CaseInsensitive) || tag.contains("beta", Qt::CaseInsensitive)
                     || tag.contains("rc", Qt::CaseInsensitive))
                        ? RemoteReleaseChannel::Beta
                        : RemoteReleaseChannel::Release;
        v.publishedAt = o.value("released_at").toString(o.value("created_at").toString()).trimmed();
        v.changelog = o.value("description").toString();
        v.officialPageUrl = o.value("_links").toObject().value("self").toString().trimmed();

        const auto links = o.value("assets").toObject().value("links").toArray();
        bool foundPrimary = false;
        for (const auto& lv : links) {
            if (!lv.isObject()) continue;
            const auto lo = lv.toObject();
            const QString dlUrl = lo.value("direct_asset_url").toString(lo.value("url").toString()).trimmed();
            const QUrl u(dlUrl);
            if (!u.isValid() || u.scheme().toLower() != "https") continue;

            QString fname = lo.value("name").toString().trimmed();
            if (!isCandidateContentAsset(fname)) {
                fname = QFileInfo(u.path()).fileName();
            }
            if (!isCandidateContentAsset(fname)) continue;

            RemoteVersionFile f;
            f.fileName = fname;
            f.downloadUrl = dlUrl;
            f.sizeBytes = -1;
            f.primary = !foundPrimary;
            foundPrimary = true;
            v.files.push_back(std::move(f));
        }

        if (!v.files.isEmpty()) {
            v.allowsDirectDownload = true;
            out.push_back(std::move(v));
        }
    }
    return out;
}

QNetworkRequest GitLabProvider::makeRequest(const QUrl& url) const {
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept", "application/json");
    if (!m_token.isEmpty()) {
        req.setRawHeader("PRIVATE-TOKEN", m_token.toUtf8());
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);
    return req;
}

void GitLabProvider::search(const ProviderSearchQuery& query) {
    ProviderSearchPage page;
    page.providerId = ProviderId::GitLab;
    page.requestId = query.requestId;
    page.ok = false;
    page.errorMessage = "GitLab does not provide general Minecraft catalog search. Use 'Repo / URL' to inspect a specific GitLab project's releases.";
    emit searchFinished(page);
}

void GitLabProvider::fetchProjectDetails(const QString& projectSpec, bool bypassCache) {
    QString fullPath, err;
    if (!parseProjectPath(projectSpec, &fullPath, &err)) {
        emit projectDetailsFinished(ProviderId::GitLab, projectSpec, {}, err);
        return;
    }

    const QUrl url = buildProjectUrl(fullPath);
    const QString cacheKey = "gitlab:project:" + url.toString();

    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};
    if (cached.found && !cached.expired && !bypassCache) {
        auto det = parseProjectDetailsResponse(cached.payload, ContentType::Mod);
        if (det.loaded) {
            det.fromCache = true;
            emit projectDetailsFinished(ProviderId::GitLab, fullPath, det, {});
            return;
        }
    }

    if (m_offlineMode) {
        if (cached.found) {
            auto det = parseProjectDetailsResponse(cached.payload);
            if (det.loaded) {
                det.fromCache = true;
                det.cacheExpired = cached.expired;
                emit projectDetailsFinished(ProviderId::GitLab, fullPath, det, {});
                return;
            }
        }
        emit projectDetailsFinished(ProviderId::GitLab, fullPath, {},
                                    "Offline mode is active and no cached GitLab project metadata is available.");
        return;
    }

    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cacheKey, fullPath, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
            if (cached.found) {
                auto det = parseProjectDetailsResponse(cached.payload);
                if (det.loaded) {
                    det.fromCache = true;
                    det.cacheExpired = true;
                    emit projectDetailsFinished(ProviderId::GitLab, fullPath, det, {});
                    return;
                }
            }
            const QString msg = httpStatus == 404
                                    ? QString("GitLab project '%1' was not found (or is private).").arg(fullPath)
                                    : QString("GitLab API error (%1): %2").arg(httpStatus).arg(errStr);
            emit projectDetailsFinished(ProviderId::GitLab, fullPath, {}, msg);
            return;
        }

        QString perr;
        auto det = parseProjectDetailsResponse(body, ContentType::Mod, &perr);
        if (!det.loaded) {
            emit projectDetailsFinished(ProviderId::GitLab, fullPath, {}, perr);
            return;
        }
        if (m_cache) m_cache->put(cacheKey, ProviderId::GitLab, "details", body, kRepoDetailsTtlMs);
        emit projectDetailsFinished(ProviderId::GitLab, fullPath, det, {});
    });
}

void GitLabProvider::fetchVersions(const QString& projectSpec,
                                   const QString& /*mcVersionFilter*/,
                                   const QString& /*loaderFilter*/,
                                   bool bypassCache) {
    QString fullPath, err;
    if (!parseProjectPath(projectSpec, &fullPath, &err)) {
        emit versionsFinished(ProviderId::GitLab, projectSpec, {}, false, false, err);
        return;
    }

    const QUrl url = buildReleasesUrl(fullPath);
    const QString cacheKey = "gitlab:releases:" + url.toString();

    const CachedApiEntry cached = m_cache ? m_cache->get(cacheKey) : CachedApiEntry{};
    if (cached.found && !cached.expired && !bypassCache) {
        QString perr;
        const auto vers = parseReleasesResponse(cached.payload, fullPath, &perr);
        if (perr.isEmpty()) {
            emit versionsFinished(ProviderId::GitLab, fullPath, vers, true, false, {});
            return;
        }
    }

    if (m_offlineMode) {
        if (cached.found) {
            QString perr;
            const auto vers = parseReleasesResponse(cached.payload, fullPath, &perr);
            if (perr.isEmpty()) {
                emit versionsFinished(ProviderId::GitLab, fullPath, vers, true, cached.expired, {});
                return;
            }
        }
        emit versionsFinished(ProviderId::GitLab, fullPath, {}, false, false,
                              "Offline mode is active and no cached GitLab releases are available.");
        return;
    }

    QNetworkReply* reply = m_nam.get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cacheKey, fullPath, cached]() {
        if (m_destroying) { reply->deleteLater(); return; }
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
            if (cached.found) {
                QString perr;
                const auto vers = parseReleasesResponse(cached.payload, fullPath, &perr);
                if (perr.isEmpty()) {
                    emit versionsFinished(ProviderId::GitLab, fullPath, vers, true, true, {});
                    return;
                }
            }
            emit versionsFinished(ProviderId::GitLab, fullPath, {}, false, false,
                                  QString("Failed to load GitLab releases (%1): %2").arg(httpStatus).arg(errStr));
            return;
        }

        QString perr;
        const auto vers = parseReleasesResponse(body, fullPath, &perr);
        if (!perr.isEmpty()) {
            emit versionsFinished(ProviderId::GitLab, fullPath, {}, false, false, perr);
            return;
        }
        if (m_cache) m_cache->put(cacheKey, ProviderId::GitLab, "versions", body, kRepoReleasesTtlMs);
        emit versionsFinished(ProviderId::GitLab, fullPath, vers, false, false, {});
    });
}

void GitLabProvider::testConnection() {
    if (m_offlineMode) {
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::GitLab;
        res.ok = false;
        res.resultingState = ProviderRuntimeState::TemporarilyUnavailable;
        res.message = "Launcher is in Offline Mode.";
        emit connectionTestFinished(res);
        return;
    }

    QElapsedTimer timer;
    timer.start();
    QNetworkReply* reply = m_nam.get(makeRequest(QUrl(QString("%1/projects?per_page=1&visibility=public&simple=true").arg(kBaseUrl))));
    connect(reply, &QNetworkReply::finished, this, [this, reply, timer]() {
        if (m_destroying) { reply->deleteLater(); return; }
        ProviderConnectionTestResult res;
        res.providerId = ProviderId::GitLab;
        res.latencyMs = timer.elapsed();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (netErr == QNetworkReply::NoError && status >= 200 && status < 300) {
            res.ok = true;
            res.resultingState = ProviderRuntimeState::Available;
            res.message = QString("GitLab API v4 reachable (%1 ms).").arg(res.latencyMs);
        } else {
            res.ok = false;
            res.resultingState = (status == 429)
                                     ? ProviderRuntimeState::RateLimited
                                     : ProviderRuntimeState::TemporarilyUnavailable;
            res.message = QString("GitLab API test failed (%1): %2").arg(status).arg(errStr);
        }
        m_state = res.resultingState;
        m_statusMessage = res.message;
        emit stateChanged(ProviderId::GitLab);
        emit connectionTestFinished(res);
    });
}

// ================= DirectUrlProvider =================

DirectUrlProvider::DirectUrlProvider(QObject* parent)
    : IContentProvider(parent) {}

ProviderDescriptor DirectUrlProvider::descriptor() const {
    ProviderDescriptor d;
    d.id = ProviderId::DirectUrl;
    d.key = providerIdKey(ProviderId::DirectUrl);
    d.displayName = providerDisplayName(ProviderId::DirectUrl);
    d.capabilities = ProviderCapability::DirectUrlImport | ProviderCapability::DirectDownload;
    d.state = ProviderRuntimeState::Available;
    d.supportedTypesText = "Direct HTTPS .jar / .zip links";
    d.statusMessage = "Ready for validated direct HTTPS downloads (local archive inspection enforced)";
    d.notes = "Downloads user-provided HTTPS file URLs into staging, verifies ZIP/JAR integrity and local metadata before publishing.";
    return d;
}

bool DirectUrlProvider::validateDirectUrl(const QString& rawUrl,
                                          ContentType contentType,
                                          QString* normalizedUrlOut,
                                          QString* safeFileNameOut,
                                          QString* errorOut) {
    const QString trimmed = rawUrl.trimmed();
    const QUrl url(trimmed);
    if (!url.isValid() || url.scheme().toLower() != "https") {
        if (errorOut) *errorOut = "Direct downloads require a valid https:// URL (http:// and file:// are rejected).";
        return false;
    }
    if (url.host().trimmed().isEmpty()) {
        if (errorOut) *errorOut = "Direct URL must include a valid hostname.";
        return false;
    }
    if (!url.userInfo().isEmpty()) {
        if (errorOut) *errorOut = "Direct URLs with embedded credentials are not allowed.";
        return false;
    }

    const QString decodedPath = QUrl::fromPercentEncoding(url.path().toUtf8());
    if (decodedPath.contains("..") || decodedPath.contains('\\')) {
        if (errorOut) *errorOut = "Direct URL contains unsafe path segments.";
        return false;
    }

    QString fileName = QFileInfo(decodedPath).fileName().trimmed();
    if (fileName.isEmpty() || fileName == "." || fileName == ".." || fileName.startsWith('.')) {
        if (errorOut) *errorOut = "Direct URL must end with a valid content filename (.jar or .zip).";
        return false;
    }
    if (!isAllowedDirectExtension(fileName, contentType)) {
        if (errorOut) {
            *errorOut = QString("Filename '%1' does not have an allowed archive extension for %2.")
                            .arg(fileName, contentTypeName(contentType));
        }
        return false;
    }

    if (normalizedUrlOut) *normalizedUrlOut = url.toString(QUrl::FullyEncoded);
    if (safeFileNameOut) *safeFileNameOut = fileName;
    return true;
}

bool DirectUrlProvider::buildDirectInstallArtifacts(const QString& rawUrl,
                                                    ContentType contentType,
                                                    RemoteProjectSummary* summaryOut,
                                                    RemoteVersionInfo* versionOut,
                                                    QString* errorOut) {
    QString normUrl, fileName;
    if (!validateDirectUrl(rawUrl, contentType, &normUrl, &fileName, errorOut)) {
        return false;
    }

    const QUrl u(normUrl);
    if (summaryOut) {
        RemoteProjectSummary s;
        s.providerId = ProviderId::DirectUrl;
        s.projectId = normUrl;
        s.slug = fileName;
        s.name = QFileInfo(fileName).completeBaseName();
        s.summary = QString("Direct HTTPS download from %1 (compatibility unknown until locally inspected).").arg(u.host());
        s.contentType = contentType;
        s.authors << u.host();
        s.websiteUrl = normUrl;
        s.allowsDirectDownload = true;
        *summaryOut = std::move(s);
    }

    if (versionOut) {
        RemoteVersionInfo v;
        v.providerId = ProviderId::DirectUrl;
        v.projectId = normUrl;
        v.versionId = fileName;
        v.name = fileName;
        v.versionNumber = "direct";
        v.channel = RemoteReleaseChannel::Unknown;
        v.allowsDirectDownload = true;
        v.officialPageUrl = normUrl;

        RemoteVersionFile f;
        f.fileName = fileName;
        f.downloadUrl = normUrl;
        f.primary = true;
        v.files.push_back(std::move(f));
        *versionOut = std::move(v);
    }
    return true;
}

void DirectUrlProvider::search(const ProviderSearchQuery& query) {
    ProviderSearchPage page;
    page.providerId = ProviderId::DirectUrl;
    page.requestId = query.requestId;
    page.ok = false;
    page.errorMessage = "Direct URL does not support catalog search. Use 'Repo / URL' to import an HTTPS archive link.";
    emit searchFinished(page);
}

void DirectUrlProvider::fetchProjectDetails(const QString& urlSpec, bool /*bypassCache*/) {
    RemoteProjectSummary sum;
    RemoteVersionInfo ver;
    QString err;
    if (!buildDirectInstallArtifacts(urlSpec, ContentType::Mod, &sum, &ver, &err)) {
        emit projectDetailsFinished(ProviderId::DirectUrl, urlSpec, {}, err);
        return;
    }
    RemoteProjectDetails det;
    det.summary = sum;
    det.fullDescription = sum.summary;
    det.bodyFormat = "plain";
    det.loaded = true;
    det.fetchedAtMs = QDateTime::currentMSecsSinceEpoch();
    emit projectDetailsFinished(ProviderId::DirectUrl, urlSpec, det, {});
}

void DirectUrlProvider::fetchVersions(const QString& urlSpec,
                                      const QString& /*mcVersionFilter*/,
                                      const QString& /*loaderFilter*/,
                                      bool /*bypassCache*/) {
    RemoteProjectSummary sum;
    RemoteVersionInfo ver;
    QString err;
    if (!buildDirectInstallArtifacts(urlSpec, ContentType::Mod, &sum, &ver, &err)) {
        emit versionsFinished(ProviderId::DirectUrl, urlSpec, {}, false, false, err);
        return;
    }
    emit versionsFinished(ProviderId::DirectUrl, urlSpec, {ver}, false, false, {});
}

void DirectUrlProvider::testConnection() {
    ProviderConnectionTestResult res;
    res.providerId = ProviderId::DirectUrl;
    res.ok = !m_offlineMode;
    res.resultingState = m_offlineMode ? ProviderRuntimeState::TemporarilyUnavailable : ProviderRuntimeState::Available;
    res.message = m_offlineMode ? "Offline mode active." : "Direct HTTPS URL validation ready.";
    emit connectionTestFinished(res);
}

} // namespace hiko
