#include "ContentUpdateService.h"
#include "ContentMetadataParser.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <algorithm>

namespace hiko {

namespace {

ContentType toBrowseContentType(LocalContentType t) {
    switch (t) {
        case LocalContentType::Mod:          return ContentType::Mod;
        case LocalContentType::ResourcePack: return ContentType::ResourcePack;
        case LocalContentType::ShaderPack:   return ContentType::ShaderPack;
        case LocalContentType::DataPack:     return ContentType::DataPack;
        case LocalContentType::TexturePack:  return ContentType::TexturePack;
        case LocalContentType::World:        return ContentType::WorldMap;
    }
    return ContentType::Mod;
}

bool versionMatchesInstalledArtifact(const InstalledContentItem& item, const RemoteVersionInfo& v) {
    if (!item.versionId.trimmed().isEmpty()
        && v.versionId.compare(item.versionId.trimmed(), Qt::CaseInsensitive) == 0) {
        return true;
    }
    for (const auto& f : v.files) {
        if (!item.sha512.trimmed().isEmpty() && !f.sha512.trimmed().isEmpty()
            && f.sha512.compare(item.sha512.trimmed(), Qt::CaseInsensitive) == 0) {
            return true;
        }
        if (!item.sha1.trimmed().isEmpty() && !f.sha1.trimmed().isEmpty()
            && f.sha1.compare(item.sha1.trimmed(), Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

qint64 parseIsoTimestampMs(const QString& iso) {
    if (iso.trimmed().isEmpty()) return 0;
    const QDateTime dt = QDateTime::fromString(iso.trimmed(), Qt::ISODateWithMs);
    if (dt.isValid()) return dt.toMSecsSinceEpoch();
    const QDateTime dt2 = QDateTime::fromString(iso.trimmed(), Qt::ISODate);
    return dt2.isValid() ? dt2.toMSecsSinceEpoch() : 0;
}

} // namespace

ContentUpdateService::ContentUpdateService(Database* db,
                                           ProfileRepository* profileRepo,
                                           InstalledContentService* contentService,
                                           ContentBrowserManager* browserManager,
                                           QObject* parent)
    : QObject(parent),
      m_db(db),
      m_profileRepo(profileRepo),
      m_contentService(contentService),
      m_browser(browserManager) {
    loadDefaultChannels();
    if (m_browser) {
        connect(m_browser, &ContentBrowserManager::versionsFinished,
                this, &ContentUpdateService::onVersionsFinished);
    }
}

void ContentUpdateService::loadDefaultChannels() {
    if (!m_db || !m_db->isOpen()) return;
    const QString stored = m_db->getMetadataValue("default_update_channels", "1");
    bool ok = false;
    const int val = stored.toInt(&ok);
    if (ok && val > 0) {
        m_defaultChannels = ReleaseChannelMask::fromInt(val);
    } else {
        m_defaultChannels = ReleaseChannelFlag::Release;
    }
}

void ContentUpdateService::setDefaultAllowedChannels(ReleaseChannelMask mask) {
    if (mask == ReleaseChannelFlag::None) mask = ReleaseChannelFlag::Release;
    m_defaultChannels = mask;
    if (m_db && m_db->isOpen()) {
        m_db->setMetadataValue("default_update_channels", QString::number(mask.toInt()));
    }
}

QVector<ContentPinRecord> ContentUpdateService::pinsForProfile(const QString& profileId) const {
    QVector<ContentPinRecord> out;
    if (!m_db || !m_db->isOpen() || profileId.isEmpty()) return out;

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        SELECT content_type, relative_path, provider_id, project_id,
               pinned_version_id, pinned_version_number, exclude_from_bulk_updates, allowed_channels, updated_at
        FROM content_pins
        WHERE profile_id = ?
    )");
    q.addBindValue(profileId);
    if (q.exec()) {
        while (q.next()) {
            ContentPinRecord p;
            p.profileId = profileId;
            p.contentType = static_cast<LocalContentType>(q.value(0).toInt());
            p.relativePath = q.value(1).toString();
            p.providerId = q.value(2).toString();
            p.projectId = q.value(3).toString();
            p.pinnedVersionId = q.value(4).toString();
            p.pinnedVersionNumber = q.value(5).toString();
            p.excludeFromBulkUpdates = (q.value(6).toInt() != 0);
            p.allowedChannels = ReleaseChannelMask::fromInt(q.value(7).toInt());
            p.updatedAt = q.value(8).toString();
            out.push_back(std::move(p));
        }
    }
    return out;
}

ContentPinRecord ContentUpdateService::pinForItem(const QString& profileId,
                                                  LocalContentType type,
                                                  const QString& relativePath) const {
    ContentPinRecord p;
    p.profileId = profileId;
    p.contentType = type;
    p.relativePath = relativePath;
    p.allowedChannels = m_defaultChannels;

    if (!m_db || !m_db->isOpen() || profileId.isEmpty() || relativePath.isEmpty()) return p;

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        SELECT provider_id, project_id, pinned_version_id, pinned_version_number,
               exclude_from_bulk_updates, allowed_channels, updated_at
        FROM content_pins
        WHERE profile_id = ? AND content_type = ? AND relative_path = ?
    )");
    q.addBindValue(profileId);
    q.addBindValue(static_cast<int>(type));
    q.addBindValue(relativePath);
    if (q.exec() && q.next()) {
        p.providerId = q.value(0).toString();
        p.projectId = q.value(1).toString();
        p.pinnedVersionId = q.value(2).toString();
        p.pinnedVersionNumber = q.value(3).toString();
        p.excludeFromBulkUpdates = (q.value(4).toInt() != 0);
        p.allowedChannels = ReleaseChannelMask::fromInt(q.value(5).toInt());
        p.updatedAt = q.value(6).toString();
    }
    return p;
}

bool ContentUpdateService::pinItemVersion(const QString& profileId,
                                          const InstalledContentItem& item,
                                          bool excludeFromBulk) {
    if (!m_db || !m_db->isOpen() || profileId.isEmpty() || item.relativePath.isEmpty()) return false;

    const auto existing = pinForItem(profileId, item.type, item.relativePath);
    const QString verNum = item.version.isEmpty() ? item.fileName : item.version;
    const QString verId = item.versionId.isEmpty() ? verNum : item.versionId;

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        INSERT INTO content_pins(
            profile_id, content_type, relative_path, provider_id, project_id,
            pinned_version_id, pinned_version_number, exclude_from_bulk_updates, allowed_channels, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(profile_id, content_type, relative_path) DO UPDATE SET
            provider_id = excluded.provider_id,
            project_id = excluded.project_id,
            pinned_version_id = excluded.pinned_version_id,
            pinned_version_number = excluded.pinned_version_number,
            exclude_from_bulk_updates = excluded.exclude_from_bulk_updates,
            updated_at = excluded.updated_at
    )");
    auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
    q.addBindValue(nonNull(profileId));
    q.addBindValue(static_cast<int>(item.type));
    q.addBindValue(nonNull(item.relativePath));
    q.addBindValue(nonNull(item.providerId));
    q.addBindValue(nonNull(item.projectId));
    q.addBindValue(nonNull(verId));
    q.addBindValue(nonNull(verNum));
    q.addBindValue(excludeFromBulk ? 1 : 0);
    q.addBindValue(existing.allowedChannels.toInt() > 0 ? existing.allowedChannels.toInt() : m_defaultChannels.toInt());
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    if (!q.exec()) return false;

    emit pinsChanged(profileId);
    return true;
}

bool ContentUpdateService::unpinItem(const QString& profileId,
                                     LocalContentType type,
                                     const QString& relativePath) {
    if (!m_db || !m_db->isOpen() || profileId.isEmpty() || relativePath.isEmpty()) return false;

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        UPDATE content_pins
        SET pinned_version_id = '', pinned_version_number = '', exclude_from_bulk_updates = 0, updated_at = ?
        WHERE profile_id = ? AND content_type = ? AND relative_path = ?
    )");
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    q.addBindValue(profileId);
    q.addBindValue(static_cast<int>(type));
    q.addBindValue(relativePath);
    if (!q.exec()) return false;

    emit pinsChanged(profileId);
    return true;
}

bool ContentUpdateService::setItemAllowedChannels(const QString& profileId,
                                                  const InstalledContentItem& item,
                                                  ReleaseChannelMask channels) {
    if (!m_db || !m_db->isOpen() || profileId.isEmpty() || item.relativePath.isEmpty()) return false;
    if (channels == ReleaseChannelFlag::None) channels = ReleaseChannelFlag::Release;

    const auto existing = pinForItem(profileId, item.type, item.relativePath);
    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        INSERT INTO content_pins(
            profile_id, content_type, relative_path, provider_id, project_id,
            pinned_version_id, pinned_version_number, exclude_from_bulk_updates, allowed_channels, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(profile_id, content_type, relative_path) DO UPDATE SET
            allowed_channels = excluded.allowed_channels,
            updated_at = excluded.updated_at
    )");
    auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
    q.addBindValue(nonNull(profileId));
    q.addBindValue(static_cast<int>(item.type));
    q.addBindValue(nonNull(item.relativePath));
    q.addBindValue(nonNull(item.providerId));
    q.addBindValue(nonNull(item.projectId));
    q.addBindValue(nonNull(existing.pinnedVersionId));
    q.addBindValue(nonNull(existing.pinnedVersionNumber));
    q.addBindValue(existing.excludeFromBulkUpdates ? 1 : 0);
    q.addBindValue(channels.toInt());
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    if (!q.exec()) return false;

    emit pinsChanged(profileId);
    return true;
}

ContentUpdateEntry ContentUpdateService::evaluateItemUpdate(const GameProfile& profile,
                                                            const InstalledContentItem& item,
                                                            const ContentPinRecord& pin,
                                                            const QVector<RemoteVersionInfo>& availableVersions,
                                                            ReleaseChannelMask defaultChannels,
                                                            bool versionsAvailable,
                                                            bool fromCache,
                                                            qint64 checkedAtMs) {
    ContentUpdateEntry entry;
    entry.installedItem = item;
    entry.pin = pin;
    entry.currentVersionDisplay = item.version.isEmpty() ? item.fileName : item.version;
    entry.currentVersionId = item.versionId;
    entry.fromCache = fromCache;
    entry.checkedAtMs = checkedAtMs;

    const bool isPinned = pin.isPinned();
    const ReleaseChannelMask effectiveChannels = (pin.allowedChannels != ReleaseChannelFlag::None)
                                                     ? pin.allowedChannels
                                                     : defaultChannels;

    // 1. Check verified provider attribution
    ProviderId pid = ProviderId::Modrinth;
    if (item.providerId.trimmed().isEmpty() || item.projectId.trimmed().isEmpty()
        || !providerIdFromKey(item.providerId, &pid)) {
        entry.hasProviderIdentity = false;
        entry.status = isPinned ? ContentUpdateStatus::Pinned : ContentUpdateStatus::UnknownSource;
        entry.explanation = isPinned
                                ? QString("Pinned to %1 (local/unknown provider source).").arg(entry.currentVersionDisplay)
                                : "Unknown Source: no verified Modrinth or CurseForge identity found for this local file.";
        return entry;
    }

    entry.providerId = pid;
    entry.hasProviderIdentity = true;

    // 2. GitHub / GitLab / DirectUrl lack structured MC release guarantees -> manual only (§18)
    if (pid == ProviderId::GitHub || pid == ProviderId::GitLab || pid == ProviderId::DirectUrl || pid == ProviderId::LocalFiles) {
        entry.status = isPinned ? ContentUpdateStatus::Pinned : ContentUpdateStatus::ManualOnly;
        entry.officialPageUrl = item.sourceUrl;
        entry.explanation = QString("Installed via %1: automatic updates are unavailable because repository/direct URLs do not guarantee structured Minecraft version compatibility. Replace manually if needed.")
                                .arg(providerDisplayName(pid));
        return entry;
    }

    // 3. Offline / network unavailable -> NEVER claim "Up to date"! (§19)
    if (!versionsAvailable) {
        entry.status = isPinned ? ContentUpdateStatus::Pinned : ContentUpdateStatus::UnavailableOffline;
        entry.explanation = "Update metadata unavailable (offline or provider unreachable).";
        return entry;
    }

    // 4. Identify current version position & timestamp in provider list (NEVER lexicographic filename comparison!)
    int currentIdx = -1;
    qint64 currentPubMs = 0;
    for (int i = 0; i < availableVersions.size(); ++i) {
        if (versionMatchesInstalledArtifact(item, availableVersions[i])) {
            currentIdx = i;
            currentPubMs = parseIsoTimestampMs(availableVersions[i].publishedAt);
            if (entry.currentVersionId.isEmpty()) entry.currentVersionId = availableVersions[i].versionId;
            break;
        }
    }

    // 5. Filter strictly compatible candidates for CURRENT profile MC version, loader & channel (§13)
    const ContentType browseType = toBrowseContentType(item.type);
    QVector<RemoteVersionInfo> eligible;
    RemoteVersionInfo restrictedNewer;
    bool sawRestrictedNewer = false;

    for (const auto& v : availableVersions) {
        // Never silently switch providers
        if (v.providerId != pid) continue;

        // Check MC version + loader + channel strictly
        if (!v.mcVersions.isEmpty() && !v.mcVersions.contains(profile.mcVersion, Qt::CaseInsensitive)) {
            continue;
        }
        if (browseType == ContentType::Mod) {
            if (profile.loader == LoaderType::Vanilla) continue;
            if (!v.loaders.isEmpty() && !v.loaders.contains(loaderName(profile.loader), Qt::CaseInsensitive)) {
                continue;
            }
        }
        if (!isReleaseChannelAllowed(v.channel, effectiveChannels)) {
            continue;
        }
        if (!v.allowsDirectDownload || v.primaryFile() == nullptr || v.primaryFile()->downloadUrl.trimmed().isEmpty()) {
            if (!sawRestrictedNewer && !versionMatchesInstalledArtifact(item, v)) {
                sawRestrictedNewer = true;
                restrictedNewer = v;
            }
            continue;
        }
        eligible.push_back(v);
    }

    if (eligible.isEmpty()) {
        if (sawRestrictedNewer) {
            entry.status = isPinned ? ContentUpdateStatus::Pinned : ContentUpdateStatus::DistributionRestricted;
            entry.officialPageUrl = restrictedNewer.officialPageUrl.isEmpty() ? item.sourceUrl : restrictedNewer.officialPageUrl;
            entry.explanation = QString("Compatible release %1 exists on %2 but restricts third-party downloads. Open official page to update manually.")
                                    .arg(restrictedNewer.versionNumber, providerDisplayName(pid));
            return entry;
        }
        entry.status = isPinned ? ContentUpdateStatus::Pinned : ContentUpdateStatus::NoCompatibleUpdate;
        entry.explanation = QString("No eligible %1 release available for MC %2 (%3) — keeping current version %4.")
                                .arg(releaseChannelMaskText(effectiveChannels), profile.mcVersion,
                                     loaderName(profile.loader), entry.currentVersionDisplay);
        return entry;
    }

    // Order eligible candidates newest-first by publishedAt (preserving provider order as tie-breaker),
    // preferring stable Release when timestamps are identical.
    std::stable_sort(eligible.begin(), eligible.end(), [](const RemoteVersionInfo& a, const RemoteVersionInfo& b) {
        const qint64 ta = parseIsoTimestampMs(a.publishedAt);
        const qint64 tb = parseIsoTimestampMs(b.publishedAt);
        if (ta != tb && ta > 0 && tb > 0) return ta > tb;
        if (a.channel != b.channel) return static_cast<int>(a.channel) < static_cast<int>(b.channel);
        return false;
    });

    const auto& best = eligible.first();

    // 6. Determine if 'best' is genuinely NEWER than currently installed artifact (never classify older artifact as update!)
    bool isActuallyNewer = false;
    if (versionMatchesInstalledArtifact(item, best)) {
        isActuallyNewer = false;
    } else {
        const qint64 bestPubMs = parseIsoTimestampMs(best.publishedAt);
        if (currentPubMs > 0 && bestPubMs > 0) {
            // Authoritative provider publish date ordering
            isActuallyNewer = (bestPubMs > currentPubMs);
        } else if (currentIdx >= 0) {
            // Find best's index in original newest-first provider list
            int bestIdx = -1;
            for (int i = 0; i < availableVersions.size(); ++i) {
                if (availableVersions[i].versionId == best.versionId) { bestIdx = i; break; }
            }
            isActuallyNewer = (bestIdx >= 0 && bestIdx < currentIdx);
        } else if (!item.version.trimmed().isEmpty() && !best.versionNumber.trimmed().isEmpty()) {
            // Conservative semantic version comparison fallback when current release isn't in the returned list
            isActuallyNewer = (ContentMetadataParser::compareVersions(best.versionNumber, item.version) > 0);
        } else {
            isActuallyNewer = false;
        }
    }

    if (!isActuallyNewer) {
        if (sawRestrictedNewer) {
            const qint64 restPubMs = parseIsoTimestampMs(restrictedNewer.publishedAt);
            bool restrictedIsNewer = false;
            if (currentPubMs > 0 && restPubMs > 0) {
                restrictedIsNewer = (restPubMs > currentPubMs);
            } else if (!item.version.trimmed().isEmpty() && !restrictedNewer.versionNumber.trimmed().isEmpty()) {
                restrictedIsNewer = (ContentMetadataParser::compareVersions(restrictedNewer.versionNumber, item.version) > 0);
            } else {
                restrictedIsNewer = true;
            }
            if (restrictedIsNewer) {
                entry.hasNewerCompatible = true;
                entry.latestEligibleVersion = restrictedNewer;
                entry.status = isPinned ? ContentUpdateStatus::Pinned : ContentUpdateStatus::DistributionRestricted;
                entry.officialPageUrl = restrictedNewer.officialPageUrl.isEmpty() ? item.sourceUrl : restrictedNewer.officialPageUrl;
                entry.explanation = QString("Newer compatible release %1 exists on %2 but restricts third-party downloads. Open official page to update manually.")
                                        .arg(restrictedNewer.versionNumber, providerDisplayName(pid));
                return entry;
            }
        }
        entry.status = isPinned ? ContentUpdateStatus::Pinned : ContentUpdateStatus::UpToDate;
        entry.explanation = isPinned
                                ? QString("Pinned to %1 (no newer compatible %2 release available).")
                                      .arg(entry.currentVersionDisplay, releaseChannelMaskText(effectiveChannels))
                                : QString("Up to date for MC %1 (%2 · %3).")
                                      .arg(profile.mcVersion, loaderName(profile.loader), releaseChannelMaskText(effectiveChannels));
        return entry;
    }

    // Genuine compatible newer release found!
    entry.hasNewerCompatible = true;
    entry.latestEligibleVersion = best;
    if (const auto* pf = best.primaryFile()) {
        entry.latestEligibleFile = *pf;
        entry.downloadSizeBytes = pf->sizeBytes;
    }
    entry.changelog = best.changelog;
    entry.officialPageUrl = best.officialPageUrl.isEmpty() ? item.sourceUrl : best.officialPageUrl;

    if (isPinned) {
        entry.status = ContentUpdateStatus::Pinned;
        entry.explanation = QString("Pinned to %1 (excluded from bulk updates; newer compatible release %2 exists).")
                                .arg(pin.pinnedVersionNumber.isEmpty() ? entry.currentVersionDisplay : pin.pinnedVersionNumber,
                                     best.versionNumber);
    } else {
        entry.status = ContentUpdateStatus::UpdateAvailable;
        entry.explanation = QString("Compatible %1 update: %2 -> %3")
                                .arg(remoteReleaseChannelName(best.channel), entry.currentVersionDisplay, best.versionNumber);
    }
    return entry;
}

void ContentUpdateService::checkUpdatesForProfile(const QString& profileId, bool bypassCache) {
    cancelCheck();

    const auto* prof = m_profileRepo ? m_profileRepo->findById(profileId) : nullptr;
    if (!prof || !m_contentService || !m_browser) return;

    m_checking = true;
    m_activeProfileId = profileId;
    m_activeBypassCache = bypassCache;
    m_activeItems.clear();
    m_activePinsByRel.clear();
    m_pendingProjectKeys.clear();
    m_fetchedVersions.clear();
    m_fetchedFromCache.clear();
    m_fetchedOk.clear();

    const auto snap = m_contentService->snapshot(profileId);
    auto appendAll = [&](const QVector<InstalledContentItem>& list) {
        for (const auto& it : list) {
            if (!it.isDirectory) m_activeItems.push_back(it);
        }
    };
    appendAll(snap.mods);
    appendAll(snap.resourcePacks);
    appendAll(snap.shaderPacks);
    for (const auto& w : snap.worlds) appendAll(w.dataPacks);

    for (const auto& pin : pinsForProfile(profileId)) {
        m_activePinsByRel.insert(pin.relativePath, pin);
    }

    // Trigger hash identification asynchronously for any unidentified files when online
    if (!m_browser->isOfflineMode()) {
        m_browser->identifyInstalledContent(profileId);
    }

    // Collect distinct (providerId, projectId) pairs eligible for remote version lookup
    struct FetchReq {
        ProviderId pid;
        QString projectId;
        ContentType ct;
    };
    QVector<FetchReq> toFetch;
    QSet<QString> seen;

    for (const auto& it : m_activeItems) {
        ProviderId pid = ProviderId::Modrinth;
        if (it.providerId.trimmed().isEmpty() || it.projectId.trimmed().isEmpty()) continue;
        if (!providerIdFromKey(it.providerId, &pid)) continue;
        if (pid != ProviderId::Modrinth && pid != ProviderId::CurseForge) continue;

        const QString key = makeProviderProjectKey(pid, it.projectId);
        if (seen.contains(key)) continue;
        seen.insert(key);
        m_pendingProjectKeys.insert(key);
        toFetch.push_back({pid, it.projectId, toBrowseContentType(it.type)});
    }

    emit updateCheckProgress(profileId,
                             QString("Checking updates for %1 installed item(s)...").arg(m_activeItems.size()));

    if (toFetch.isEmpty()) {
        finalizeCheckIfDone();
        return;
    }

    const QString mcVer = prof->mcVersion;
    const QString loaderStr = (prof->loader != LoaderType::Vanilla) ? loaderName(prof->loader) : QString();

    for (const auto& fr : toFetch) {
        if (!m_checking) break;
        const QString effLoader = (fr.ct == ContentType::Mod) ? loaderStr : QString();
        m_browser->fetchVersions(fr.pid, fr.projectId, mcVer, effLoader, bypassCache);
    }
    finalizeCheckIfDone();
}

void ContentUpdateService::cancelCheck() {
    m_checking = false;
    m_pendingProjectKeys.clear();
}

void ContentUpdateService::onVersionsFinished(ProviderId providerId,
                                              const QString& projectId,
                                              const QVector<RemoteVersionInfo>& versions,
                                              bool fromCache,
                                              bool /*cacheExpired*/,
                                              const QString& errorMessage) {
    if (!m_checking) return;
    const QString key = makeProviderProjectKey(providerId, projectId);
    if (!m_pendingProjectKeys.contains(key)) return;

    m_pendingProjectKeys.remove(key);
    m_fetchedVersions.insert(key, versions);
    m_fetchedFromCache.insert(key, fromCache);
    m_fetchedOk.insert(key, errorMessage.isEmpty());

    emit updateCheckProgress(m_activeProfileId,
                             QString("Checked %1 remaining project(s)...").arg(m_pendingProjectKeys.size()));
    finalizeCheckIfDone();
}

void ContentUpdateService::finalizeCheckIfDone() {
    if (!m_checking || !m_pendingProjectKeys.isEmpty()) return;
    m_checking = false;

    const auto* prof = m_profileRepo ? m_profileRepo->findById(m_activeProfileId) : nullptr;
    if (!prof) return;

    ProfileUpdateReport report;
    report.profileId = m_activeProfileId;
    report.offlineMode = m_browser ? m_browser->isOfflineMode() : false;
    report.checkedAtMs = QDateTime::currentMSecsSinceEpoch();

    bool anyFromCache = false;
    for (const auto& item : m_activeItems) {
        ContentPinRecord pin = m_activePinsByRel.value(item.relativePath);
        if (pin.relativePath.isEmpty()) {
            pin.profileId = m_activeProfileId;
            pin.contentType = item.type;
            pin.relativePath = item.relativePath;
            pin.allowedChannels = m_defaultChannels;
        }

        const QString key = (!item.providerId.isEmpty() && !item.projectId.isEmpty())
                                ? makeProviderProjectKey(item.providerId, item.projectId)
                                : QString();
        const bool ok = m_fetchedOk.value(key, false);
        const bool cached = m_fetchedFromCache.value(key, false);
        if (cached) anyFromCache = true;

        auto entry = evaluateItemUpdate(*prof, item, pin, m_fetchedVersions.value(key),
                                        m_defaultChannels, ok, cached, report.checkedAtMs);
        report.entries.push_back(std::move(entry));
    }
    report.fromCache = anyFromCache;

    m_lastReports.insert(report.profileId, report);
    saveReportToDb(report);

    emit logMessage(LogSeverity::Info, "Updates",
                    QString("Update check complete for '%1': %2 compatible update(s), %3 pinned.")
                        .arg(prof->name).arg(report.updatableCount()).arg(report.pinnedCount()));
    emit updateCheckFinished(report);
}

void ContentUpdateService::saveReportToDb(const ProfileUpdateReport& report) {
    if (!m_db || !m_db->isOpen() || report.profileId.isEmpty()) return;

    for (const auto& e : report.entries) {
        // Preserve last valid update info when current check was unavailable offline (§19)
        if (e.status == ContentUpdateStatus::UnavailableOffline) continue;

        QJsonObject payload;
        payload.insert("explanation", e.explanation);
        payload.insert("officialPageUrl", e.officialPageUrl);
        payload.insert("changelog", e.changelog);
        payload.insert("downloadSizeBytes", e.downloadSizeBytes);

        QSqlQuery q(m_db->connection());
        q.prepare(R"(
            INSERT INTO content_update_cache(
                profile_id, content_type, relative_path, provider_id, project_id,
                current_version_id, latest_version_id, latest_version_number,
                latest_channel, update_status, payload_json, checked_at_ms
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(profile_id, content_type, relative_path) DO UPDATE SET
                provider_id = excluded.provider_id,
                project_id = excluded.project_id,
                current_version_id = excluded.current_version_id,
                latest_version_id = excluded.latest_version_id,
                latest_version_number = excluded.latest_version_number,
                latest_channel = excluded.latest_channel,
                update_status = excluded.update_status,
                payload_json = excluded.payload_json,
                checked_at_ms = excluded.checked_at_ms
        )");
        auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
        q.addBindValue(nonNull(report.profileId));
        q.addBindValue(static_cast<int>(e.installedItem.type));
        q.addBindValue(nonNull(e.installedItem.relativePath));
        q.addBindValue(nonNull(e.installedItem.providerId));
        q.addBindValue(nonNull(e.installedItem.projectId));
        q.addBindValue(nonNull(e.currentVersionId));
        q.addBindValue(nonNull(e.latestEligibleVersion.versionId));
        q.addBindValue(nonNull(e.latestEligibleVersion.versionNumber));
        q.addBindValue(static_cast<int>(e.latestEligibleVersion.channel));
        q.addBindValue(static_cast<int>(e.status));
        q.addBindValue(QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)));
        q.addBindValue(e.checkedAtMs);
        q.exec();
    }
}

ProfileUpdateReport ContentUpdateService::lastReportForProfile(const QString& profileId) const {
    if (m_lastReports.contains(profileId)) return m_lastReports.value(profileId);
    return loadCachedReportFromDb(profileId);
}

ProfileUpdateReport ContentUpdateService::loadCachedReportFromDb(const QString& profileId) const {
    ProfileUpdateReport report;
    report.profileId = profileId;
    report.fromCache = true;
    if (!m_db || !m_db->isOpen() || !m_contentService || profileId.isEmpty()) return report;

    const auto snap = m_contentService->snapshot(profileId);
    QHash<QString, InstalledContentItem> itemByRel;
    auto idx = [&](const QVector<InstalledContentItem>& list) {
        for (const auto& it : list) itemByRel.insert(it.relativePath, it);
    };
    idx(snap.mods); idx(snap.resourcePacks); idx(snap.shaderPacks);
    for (const auto& w : snap.worlds) idx(w.dataPacks);

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        SELECT content_type, relative_path, provider_id, project_id,
               current_version_id, latest_version_id, latest_version_number,
               latest_channel, update_status, payload_json, checked_at_ms
        FROM content_update_cache
        WHERE profile_id = ?
    )");
    q.addBindValue(profileId);
    if (q.exec()) {
        while (q.next()) {
            const QString rel = q.value(1).toString();
            if (!itemByRel.contains(rel)) continue;
            ContentUpdateEntry e;
            e.installedItem = itemByRel.value(rel);
            e.pin = pinForItem(profileId, static_cast<LocalContentType>(q.value(0).toInt()), rel);
            e.currentVersionId = q.value(4).toString();
            e.currentVersionDisplay = e.installedItem.version.isEmpty() ? e.installedItem.fileName : e.installedItem.version;
            e.latestEligibleVersion.versionId = q.value(5).toString();
            e.latestEligibleVersion.versionNumber = q.value(6).toString();
            e.latestEligibleVersion.channel = static_cast<RemoteReleaseChannel>(q.value(7).toInt());
            e.status = static_cast<ContentUpdateStatus>(q.value(8).toInt());
            e.hasNewerCompatible = (e.status == ContentUpdateStatus::UpdateAvailable || !e.latestEligibleVersion.versionId.isEmpty());
            const auto doc = QJsonDocument::fromJson(q.value(9).toByteArray());
            if (doc.isObject()) {
                e.explanation = doc.object().value("explanation").toString();
                e.officialPageUrl = doc.object().value("officialPageUrl").toString();
                e.changelog = doc.object().value("changelog").toString();
                e.downloadSizeBytes = doc.object().value("downloadSizeBytes").toInteger(-1);
            }
            e.checkedAtMs = q.value(10).toLongLong();
            e.fromCache = true;
            ProviderId pid = ProviderId::Modrinth;
            if (providerIdFromKey(q.value(2).toString(), &pid)) {
                e.providerId = pid;
                e.hasProviderIdentity = true;
            }
            report.checkedAtMs = qMax(report.checkedAtMs, e.checkedAtMs);
            report.entries.push_back(std::move(e));
        }
    }
    return report;
}

DependencyResolutionRequest ContentUpdateService::buildUpdateResolutionRequest(
    const QString& profileId,
    const QVector<ContentUpdateEntry>& selectedEntries,
    const QSet<QString>& selectedOptionalKeys,
    const QSet<QString>& allowEnableDisabledKeys) const {
    DependencyResolutionRequest req;
    const auto* prof = m_profileRepo ? m_profileRepo->findById(profileId) : nullptr;
    if (!prof || !m_contentService) return req;

    req.profile = *prof;
    req.installedSnapshot = m_contentService->snapshot(profileId);
    req.pins = pinsForProfile(profileId);
    req.selectedOptionalKeys = selectedOptionalKeys;
    req.allowEnableDisabledKeys = allowEnableDisabledKeys;
    req.defaultAllowedChannels = m_defaultChannels;

    for (const auto& e : selectedEntries) {
        if (!e.hasProviderIdentity || !e.hasNewerCompatible) continue;
        if (e.latestEligibleVersion.versionId.isEmpty()) continue;

        RequestedInstallTarget t;
        t.providerId = e.providerId;
        t.projectId = e.installedItem.projectId;
        t.preferredVersionId = e.latestEligibleVersion.versionId;
        t.contentType = toBrowseContentType(e.installedItem.type);
        t.worldFolder = e.installedItem.worldFolder;
        t.isUpdate = true;
        t.existingRelativePath = e.installedItem.relativePath;
        t.preserveDisabledState = !e.installedItem.enabled;
        req.targets.push_back(std::move(t));
    }
    return req;
}

} // namespace hiko
