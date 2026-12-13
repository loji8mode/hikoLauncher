#include "ContentBrowserManager.h"

#include <QDateTime>
#include <QMetaObject>
#include <QSqlQuery>
#include <algorithm>

namespace hiko {

ContentBrowserManager::ContentBrowserManager(Database* db,
                                             const DataPaths* paths,
                                             ProfileRepository* profileRepo,
                                             InstalledContentService* contentService,
                                             QObject* parent)
    : QObject(parent),
      m_db(db),
      m_profileRepo(profileRepo),
      m_contentService(contentService),
      m_cache(db),
      m_mediaCache(paths, this),
      m_registry(paths, &m_cache, this),
      m_installService(db, paths, profileRepo, contentService, this),
      m_transactionService(db, paths, profileRepo, contentService, &m_installService, this) {
    // Modrinth is the primary native online catalog; GitHub/GitLab/DirectUrl are explicit-URL only.
    auto* mr = new ModrinthProvider(&m_cache, &m_registry);
    auto* gh = new GitHubProvider(&m_cache, &m_registry);
    auto* gl = new GitLabProvider(&m_cache, &m_registry);
    auto* du = new DirectUrlProvider(&m_registry);

    m_registry.registerProvider(mr);
    m_registry.registerProvider(gh);
    m_registry.registerProvider(gl);
    m_registry.registerProvider(du);

    wireProviderSignals(mr);
    wireProviderSignals(gh);
    wireProviderSignals(gl);
    wireProviderSignals(du);

    m_searchDeadlineTimer.setSingleShot(true);
    connect(&m_searchDeadlineTimer, &QTimer::timeout, this, &ContentBrowserManager::onSearchDeadlineExpired);

    connect(&m_registry, &ContentProviderRegistry::logMessage, this, &ContentBrowserManager::logMessage);
    connect(&m_installService, &ContentInstallService::logMessage, this, &ContentBrowserManager::logMessage);
    connect(&m_transactionService, &ContentTransactionService::logMessage, this, &ContentBrowserManager::logMessage);

    // Recover any interrupted multi-file content transaction journals on startup (§11)
    m_transactionService.recoverInterruptedTransactions();
}

void ContentBrowserManager::wireProviderSignals(IContentProvider* prov) {
    if (!prov) return;
    connect(prov, &IContentProvider::searchFinished, this, &ContentBrowserManager::onProviderSearchFinished);
    connect(prov, &IContentProvider::projectDetailsFinished, this, &ContentBrowserManager::projectDetailsFinished);
    connect(prov, &IContentProvider::versionsFinished, this, &ContentBrowserManager::versionsFinished);
    connect(prov, &IContentProvider::filesIdentified, this, &ContentBrowserManager::onProviderFilesIdentified);
    connect(prov, &IContentProvider::connectionTestFinished, this, &ContentBrowserManager::connectionTestFinished);
    connect(prov, &IContentProvider::logMessage, this, [this](LogSeverity sev, const QString& src, const QString& msg) {
        emit logMessage(sev, src, m_registry.redactSecrets(msg));
    });
}

void ContentBrowserManager::setOfflineMode(bool offline) {
    m_offlineMode = offline;
    m_registry.setOfflineMode(offline);
}

quint64 ContentBrowserManager::search(const ProviderSearchQuery& query) {
    cancelSearch();

    const quint64 reqId = m_nextRequestId++;
    m_activeRequestId = reqId;
    m_pendingQuery = query;
    m_pendingQuery.requestId = reqId;
    m_pendingProviders.clear();
    m_receivedPages.clear();

    QVector<IContentProvider*> targets;
    if (!query.providers.isEmpty()) {
        for (ProviderId pid : query.providers) {
            IContentProvider* p = m_registry.provider(pid);
            if (!p) continue;
            targets.push_back(p);
        }
    } else {
        targets = m_registry.searchCapableEnabledProviders();
    }

    emit searchStarted(reqId);

    if (targets.isEmpty()) {
        UnifiedSearchResult res;
        res.requestId = reqId;
        res.query = m_pendingQuery;
        res.ok = false;
        res.terminalState = SearchTerminalState::Failed;
        res.errorMessage = "Modrinth content provider is currently disabled. Re-enable Modrinth in Settings -> Content Sources.";
        m_activeRequestId = 0;
        emitTerminalResultQueued(res);
        return reqId;
    }

    // Register all pending provider IDs and start bounded overall search deadline BEFORE dispatching
    for (IContentProvider* p : targets) {
        m_pendingProviders.insert(static_cast<int>(p->id()));
    }
    m_searchDeadlineTimer.start(m_searchDeadlineMs);

    for (IContentProvider* p : targets) {
        if (m_activeRequestId != reqId) break;
        p->search(m_pendingQuery);
    }

    return reqId;
}

void ContentBrowserManager::cancelSearch() {
    m_searchDeadlineTimer.stop();
    m_activeRequestId = 0;
    m_pendingProviders.clear();
    m_receivedPages.clear();
    for (ProviderId pid : {ProviderId::Modrinth, ProviderId::GitHub, ProviderId::GitLab, ProviderId::DirectUrl}) {
        if (auto* p = m_registry.provider(pid)) {
            p->cancelSearch();
        }
    }
}

void ContentBrowserManager::onSearchDeadlineExpired() {
    if (m_activeRequestId == 0 || m_pendingProviders.isEmpty()) return;
    const quint64 timedOutId = m_activeRequestId;
    const QSet<int> stillPending = m_pendingProviders;
    for (int pidInt : stillPending) {
        const auto pid = static_cast<ProviderId>(pidInt);
        if (auto* p = m_registry.provider(pid)) {
            p->cancelSearch();
        }
        ProviderSearchPage tp;
        tp.providerId = pid;
        tp.requestId = timedOutId;
        tp.ok = false;
        tp.timedOut = true;
        tp.errorMessage = QString("%1 request timed out after %2 seconds. Check your internet connection and click Retry.")
                              .arg(providerDisplayName(pid))
                              .arg(qMax(1, m_searchDeadlineMs / 1000));
        m_receivedPages.push_back(tp);
    }
    m_pendingProviders.clear();
    finalizePendingSearch();
}

void ContentBrowserManager::emitTerminalResultQueued(const UnifiedSearchResult& res) {
    QMetaObject::invokeMethod(this, [this, res]() {
        emit unifiedSearchFinished(res);
    }, Qt::QueuedConnection);
}

void ContentBrowserManager::onProviderSearchFinished(const ProviderSearchPage& page) {
    // Reject stale responses from superseded or cancelled requests (§14)
    if (page.requestId == 0 || page.requestId != m_activeRequestId) {
        return;
    }
    const int pidInt = static_cast<int>(page.providerId);
    if (!m_pendingProviders.contains(pidInt)) {
        return;
    }
    m_pendingProviders.remove(pidInt);
    m_receivedPages.push_back(page);

    if (m_pendingProviders.isEmpty()) {
        finalizePendingSearch();
    }
}

void ContentBrowserManager::finalizePendingSearch() {
    m_searchDeadlineTimer.stop();

    UnifiedSearchResult res;
    res.requestId = m_activeRequestId;
    res.query = m_pendingQuery;
    m_activeRequestId = 0;

    int okCount = 0;
    int allCachedCount = 0;
    int timedOutCount = 0;
    int unsupportedCount = 0;
    QVector<RemoteProjectSummary> combined;
    QStringList hardErrors;

    // Sort received pages by configured provider priority
    std::sort(m_receivedPages.begin(), m_receivedPages.end(), [this](const ProviderSearchPage& a, const ProviderSearchPage& b) {
        return m_registry.descriptorFor(a.providerId).priority < m_registry.descriptorFor(b.providerId).priority;
    });

    for (const auto& p : m_receivedPages) {
        const QString pname = providerDisplayName(p.providerId);
        if (p.cancelled) {
            res.cancelled = true;
            continue;
        }
        if (p.rateLimited) {
            res.anyRateLimited = true;
        }
        if (p.unsupported) {
            ++unsupportedCount;
        }
        if (p.timedOut) {
            ++timedOutCount;
        }
        if (p.ok) {
            ++okCount;
            if (p.fromCache) ++allCachedCount;
            if (p.cacheExpired) res.cacheExpired = true;
            res.totalHits += p.totalHits;
            if (p.offset + p.items.size() < p.totalHits) {
                res.hasMore = true;
            }
            for (const auto& item : p.items) {
                combined.push_back(item);
            }
            if (p.fromCache && p.cacheExpired) {
                res.providerNotices << QString("%1: showing expired cached results.").arg(pname);
            } else if (p.fromCache) {
                res.providerNotices << QString("%1: cached results.").arg(pname);
            }
            if (!p.errorMessage.isEmpty()) {
                res.providerNotices << QString("%1: %2").arg(pname, m_registry.redactSecrets(p.errorMessage));
            }
        } else {
            const QString cleanErr = m_registry.redactSecrets(p.errorMessage);
            hardErrors << QString("%1: %2").arg(pname, cleanErr);
            res.providerNotices << QString("%1 unavailable: %2").arg(pname, cleanErr);
        }
    }
    m_receivedPages.clear();

    // Conservative cross-provider identity grouping (ONLY on verified links / identical normalized source repo URL)
    res.items = CanonicalIdentityMatcher::mergeVerifiedMultiSource(combined, &m_cache);
    res.ok = (okCount > 0);
    res.fromCache = (okCount > 0 && allCachedCount == okCount);
    res.timedOut = (!res.ok && timedOutCount > 0);
    res.unsupported = (unsupportedCount > 0 && res.items.isEmpty());

    if (res.cancelled && okCount == 0 && hardErrors.isEmpty()) {
        res.terminalState = SearchTerminalState::Cancelled;
    } else if (res.timedOut) {
        res.terminalState = SearchTerminalState::TimedOut;
        res.errorMessage = hardErrors.join(" | ");
    } else if (res.unsupported && okCount == 0) {
        res.terminalState = SearchTerminalState::Unsupported;
        if (!hardErrors.isEmpty()) res.errorMessage = hardErrors.join(" | ");
    } else if (!res.ok) {
        res.terminalState = SearchTerminalState::Failed;
        res.errorMessage = hardErrors.isEmpty() ? QStringLiteral("Content search failed.") : hardErrors.join(" | ");
    } else if (res.unsupported) {
        res.terminalState = SearchTerminalState::Unsupported;
    } else if (res.items.isEmpty()) {
        res.terminalState = SearchTerminalState::Empty;
    } else {
        res.terminalState = SearchTerminalState::Success;
    }

    // Always deliver asynchronously via QueuedConnection so synchronous cache hits / unsupported
    // responses NEVER arrive before callers capture the returned requestId!
    emitTerminalResultQueued(res);
}

void ContentBrowserManager::fetchProjectDetails(ProviderId pid, const QString& projectId, bool bypassCache) {
    IContentProvider* p = m_registry.provider(pid);
    if (!p) {
        emit projectDetailsFinished(pid, projectId, {},
                                    QString("Provider '%1' is not implemented.").arg(providerDisplayName(pid)));
        return;
    }
    p->fetchProjectDetails(projectId, bypassCache);
}

void ContentBrowserManager::fetchVersions(ProviderId pid,
                                          const QString& projectId,
                                          const QString& mcVersionFilter,
                                          const QString& loaderFilter,
                                          bool bypassCache) {
    IContentProvider* p = m_registry.provider(pid);
    if (!p) {
        emit versionsFinished(pid, projectId, {}, false, false,
                              QString("Provider '%1' is not implemented.").arg(providerDisplayName(pid)));
        return;
    }
    p->fetchVersions(projectId, mcVersionFilter, loaderFilter, bypassCache);
}

void ContentBrowserManager::testProviderConnection(ProviderId pid) {
    IContentProvider* p = m_registry.provider(pid);
    if (!p) {
        ProviderConnectionTestResult res;
        res.providerId = pid;
        res.ok = false;
        res.resultingState = ProviderRuntimeState::NotImplemented;
        res.message = QString("%1 is not implemented in v0.5.4.").arg(providerDisplayName(pid));
        emit connectionTestFinished(res);
        return;
    }
    p->testConnection();
}

void ContentBrowserManager::identifyInstalledContent(const QString& profileId) {
    if (!m_contentService || profileId.isEmpty() || m_offlineMode) return;

    const ProfileContentSnapshot snap = m_contentService->snapshot(profileId);
    QVector<InstalledContentItem> candidates;
    auto collect = [&candidates](const QVector<InstalledContentItem>& list) {
        for (const auto& item : list) {
            if (item.isDirectory) continue;
            if (!item.providerId.trimmed().isEmpty() && !item.projectId.trimmed().isEmpty()) continue;
            candidates.push_back(item);
        }
    };
    collect(snap.mods);
    collect(snap.resourcePacks);
    collect(snap.shaderPacks);
    for (const auto& w : snap.worlds) {
        collect(w.dataPacks);
    }

    if (candidates.isEmpty()) return;

    for (ProviderId pid : {ProviderId::Modrinth, ProviderId::CurseForge}) {
        const auto desc = m_registry.descriptorFor(pid);
        IContentProvider* p = m_registry.provider(pid);
        if (!p || !desc.userEnabled || !p->supports(ProviderCapability::HashIdentification)) continue;
        if (desc.state == ProviderRuntimeState::RequiresConfiguration
            || desc.state == ProviderRuntimeState::Disabled) {
            continue;
        }
        p->identifyInstalledFiles(profileId, candidates);
    }
}

void ContentBrowserManager::onProviderFilesIdentified(ProviderId providerId,
                                                      const QString& profileId,
                                                      const QVector<IdentifiedFileMatch>& matches) {
    if (matches.isEmpty() || !m_db || !m_db->isOpen()) return;

    int updated = 0;
    const QString provKey = providerIdKey(providerId);

    for (const auto& m : matches) {
        if (m.relativePath.isEmpty() || m.projectId.isEmpty()) continue;

        QSqlQuery q(m_db->connection());
        q.prepare(R"(
            UPDATE content_metadata_cache
            SET provider_id = ?, project_id = ?, version_id = ?, source_url = COALESCE(NULLIF(?, ''), source_url)
            WHERE profile_id = ? AND relative_path = ?
              AND (provider_id IS NULL OR provider_id = '')
        )");
        q.addBindValue(provKey);
        q.addBindValue(m.projectId);
        q.addBindValue(m.versionId);
        q.addBindValue(m.sourceUrl);
        q.addBindValue(profileId);
        q.addBindValue(m.relativePath);
        if (q.exec() && q.numRowsAffected() > 0) {
            ++updated;
        }
    }

    if (updated > 0) {
        emit logMessage(LogSeverity::Info, "Browser",
                        QString("Identified %1 locally installed file(s) via %2 hashes.")
                            .arg(updated).arg(providerDisplayName(providerId)));
        if (m_contentService) {
            m_contentService->refreshProfileAsync(profileId);
        }
        emit installedAttributionUpdated(profileId, updated);
    }
}

void ContentBrowserManager::clearAllCaches() {
    m_cache.clearAll();
    m_mediaCache.clearCache();
    emit logMessage(LogSeverity::Info, "Browser", "Cleared provider API cache and remote media cache.");
}

bool ContentBrowserManager::isRemoteProjectInstalled(const QString& profileId,
                                                     const RemoteProjectSummary& project,
                                                     QString* installedVersionOut,
                                                     bool* verifiedProviderMatchOut) const {
    if (!m_contentService || profileId.isEmpty()) return false;
    const ProfileContentSnapshot snap = m_contentService->snapshot(profileId);

    auto scanList = [&](const QVector<InstalledContentItem>& list) -> bool {
        // Pass 1: Verified provider + projectId attribution (primary source or verified alternate source)
        const QString primaryKey = providerIdKey(project.providerId);
        for (const auto& item : list) {
            if (!item.providerId.isEmpty() && !item.projectId.isEmpty()) {
                if (item.providerId.compare(primaryKey, Qt::CaseInsensitive) == 0
                    && item.projectId == project.projectId) {
                    if (installedVersionOut) *installedVersionOut = item.version.isEmpty() ? item.versionId : item.version;
                    if (verifiedProviderMatchOut) *verifiedProviderMatchOut = true;
                    return true;
                }
                for (const auto& alt : project.alternateSources) {
                    if (item.providerId.compare(providerIdKey(alt.providerId), Qt::CaseInsensitive) == 0
                        && item.projectId == alt.projectId) {
                        if (installedVersionOut) *installedVersionOut = item.version.isEmpty() ? item.versionId : item.version;
                        if (verifiedProviderMatchOut) *verifiedProviderMatchOut = true;
                        return true;
                    }
                }
            }
        }
        // Pass 2: Fallback exact modId == slug match for manually dropped mods
        if (project.contentType == ContentType::Mod && !project.slug.isEmpty()) {
            const QString slugNorm = project.slug.trimmed().toLower();
            for (const auto& item : list) {
                if (!item.modId.isEmpty() && item.modId.trimmed().toLower() == slugNorm) {
                    if (installedVersionOut) *installedVersionOut = item.version;
                    if (verifiedProviderMatchOut) *verifiedProviderMatchOut = false;
                    return true;
                }
            }
        }
        return false;
    };

    switch (project.contentType) {
        case ContentType::Mod:          return scanList(snap.mods);
        case ContentType::ResourcePack: return scanList(snap.resourcePacks);
        case ContentType::ShaderPack:   return scanList(snap.shaderPacks);
        case ContentType::DataPack: {
            for (const auto& w : snap.worlds) {
                if (scanList(w.dataPacks)) return true;
            }
            return false;
        }
        case ContentType::TexturePack:  return scanList(snap.texturePacks);
        default:                        return false;
    }
}

int ContentBrowserManager::selectBestVersionIndex(const QVector<RemoteVersionInfo>& versions,
                                                  const GameProfile* profile,
                                                  ContentType contentType) {
    if (versions.isEmpty()) return -1;

    const QString profMc = profile ? profile->mcVersion : QString();
    const QString profLoader = profile ? loaderName(profile->loader) : QString();
    const bool needsLoader = (contentType == ContentType::Mod && profile && profile->loader != LoaderType::Vanilla);

    int bestIdx = 0;
    int bestScore = -10000;

    for (int i = 0; i < versions.size(); ++i) {
        const auto& v = versions[i];
        int score = 0;

        if (v.allowsDirectDownload && v.primaryFile() != nullptr) score += 200;
        if (!profMc.isEmpty()) {
            if (v.mcVersions.contains(profMc, Qt::CaseInsensitive)) score += 100;
            else if (!v.mcVersions.isEmpty()) score -= 120;
        }
        if (needsLoader) {
            if (v.loaders.contains(profLoader, Qt::CaseInsensitive)) score += 100;
            else if (!v.loaders.isEmpty()) score -= 120;
        }

        switch (v.channel) {
            case RemoteReleaseChannel::Release: score += 30; break;
            case RemoteReleaseChannel::Beta:    score += 15; break;
            case RemoteReleaseChannel::Alpha:   score += 5;  break;
            case RemoteReleaseChannel::Unknown: score += 0;  break;
        }
        // Slight preference for newer versions (API lists newest first)
        score -= std::min(i, 20);

        if (score > bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }
    return bestIdx;
}

} // namespace hiko
