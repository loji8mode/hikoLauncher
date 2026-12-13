#include "DependencyResolver.h"
#include "ContentMetadataParser.h"

#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace hiko {

namespace {

struct InstalledLookup {
    QHash<QString, InstalledContentItem> byProviderProjectKey;
    QHash<QString, InstalledContentItem> byRelativePath;
    QHash<QString, QString> enabledModIdToProjectKey;
    QHash<QString, QString> enabledModIdToName;
};

InstalledLookup buildInstalledLookup(const ProfileContentSnapshot& snap) {
    InstalledLookup out;
    auto indexList = [&](const QVector<InstalledContentItem>& list) {
        for (const auto& it : list) {
            if (!it.relativePath.isEmpty()) {
                out.byRelativePath.insert(it.relativePath, it);
            }
            if (!it.providerId.trimmed().isEmpty() && !it.projectId.trimmed().isEmpty()) {
                const QString key = makeProviderProjectKey(it.providerId, it.projectId);
                // Prefer enabled item if both exist
                if (!out.byProviderProjectKey.contains(key) || it.enabled) {
                    out.byProviderProjectKey.insert(key, it);
                }
            }
            if (it.type == LocalContentType::Mod && it.enabled) {
                const QString pkey = (!it.providerId.isEmpty() && !it.projectId.isEmpty())
                                         ? makeProviderProjectKey(it.providerId, it.projectId)
                                         : ("local:" + it.relativePath);
                const QString dname = it.displayName.isEmpty() ? it.fileName : it.displayName;
                if (!it.modId.trimmed().isEmpty()) {
                    const QString mid = it.modId.trimmed().toLower();
                    out.enabledModIdToProjectKey.insert(mid, pkey);
                    out.enabledModIdToName.insert(mid, dname);
                }
                for (const QString& extra : it.additionalModIds) {
                    const QString emid = extra.trimmed().toLower();
                    if (!emid.isEmpty() && !out.enabledModIdToProjectKey.contains(emid)) {
                        out.enabledModIdToProjectKey.insert(emid, pkey);
                        out.enabledModIdToName.insert(emid, dname);
                    }
                }
            }
        }
    };
    indexList(snap.mods);
    indexList(snap.resourcePacks);
    indexList(snap.shaderPacks);
    indexList(snap.texturePacks);
    for (const auto& w : snap.worlds) {
        indexList(w.dataPacks);
    }
    return out;
}

struct ActiveConstraint {
    QString fromProjectKey;
    QString fromDisplayName;
    QString exactVersionId;
    QString versionRange;
};

struct CandidateChoice {
    bool keepInstalled = false;
    bool installedWasDisabled = false;
    bool compatibilityUnknown = false;
    QString existingRelativePath;
    QString existingVersion;
    RemoteVersionInfo version;
    RemoteVersionFile primaryFile;
    QString declaredModId;
};

struct SolverState {
    const DependencyResolutionRequest* req = nullptr;
    const DependencyCandidateCatalog* catalog = nullptr;
    InstalledLookup installed;
    QHash<QString, ContentPinRecord> pinsByProjectKey;
    QHash<QString, RequestedInstallTarget> targetsByKey;
    QHash<QString, ContentType> contentTypeByKey;

    QHash<QString, CandidateChoice> chosen;
    QHash<QString, QVector<ActiveConstraint>> constraints;
    QHash<QString, QStringList> requiredBy;
    QHash<QString, int> nodeDepth;
    QHash<QString, QString> forbiddenBy; // forbiddenProjectKey -> forbiddingDisplayName
    QHash<QString, QString> activeModIds; // lowerModId -> projectKey

    int backtrackSteps = 0;
    int visitedNodes = 0;
    bool budgetExceeded = false;
    DependencyConflict bestConflict;
    bool hasBestConflict = false;

    void recordConflict(const DependencyConflict& c) {
        // Keep the most specific / deepest conflict explanation
        if (!hasBestConflict
            || (bestConflict.kind == DependencyConflictKind::NoCompatibleRelease
                && c.kind != DependencyConflictKind::NoCompatibleRelease)) {
            bestConflict = c;
            hasBestConflict = true;
        }
    }
};

bool candidateSatisfiesConstraint(const CandidateChoice& cand,
                                  const ActiveConstraint& con,
                                  LoaderType loader) {
    if (!con.exactVersionId.trimmed().isEmpty()) {
        if (cand.version.versionId.compare(con.exactVersionId.trimmed(), Qt::CaseInsensitive) != 0) {
            return false;
        }
    }
    if (!con.versionRange.trimmed().isEmpty()) {
        const QString verNum = cand.keepInstalled
                                   ? (cand.existingVersion.isEmpty() ? cand.version.versionNumber : cand.existingVersion)
                                   : cand.version.versionNumber;
        if (!DependencyResolver::satisfiesVersionConstraint(verNum, con.versionRange, loader)) {
            return false;
        }
    }
    return true;
}

QVector<CandidateChoice> buildCandidatesForNode(SolverState& st,
                                                const QString& key,
                                                DependencyConflict* noCandConflictOut) {
    QVector<CandidateChoice> out;
    const auto* entry = st.catalog->findByKey(key);
    const bool isRequestedTarget = st.targetsByKey.contains(key);
    const RequestedInstallTarget reqTarget = st.targetsByKey.value(key);
    const ContentType ctype = st.contentTypeByKey.value(key, entry ? entry->project.contentType : ContentType::Mod);
    bool hasInstalled = st.installed.byProviderProjectKey.contains(key);
    InstalledContentItem instItem = st.installed.byProviderProjectKey.value(key);
    if (!hasInstalled && isRequestedTarget && !reqTarget.existingRelativePath.isEmpty()
        && st.installed.byRelativePath.contains(reqTarget.existingRelativePath)) {
        hasInstalled = true;
        instItem = st.installed.byRelativePath.value(reqTarget.existingRelativePath);
    }
    const bool hasPin = st.pinsByProjectKey.contains(key) && st.pinsByProjectKey.value(key).isPinned();
    const ContentPinRecord pin = st.pinsByProjectKey.value(key);
    const bool pinEnforced = hasPin && !st.req->allowOverridePinKeys.contains(key);

    ReleaseChannelMask allowedCh = st.req->defaultAllowedChannels;
    if (st.pinsByProjectKey.contains(key)) {
        allowedCh = st.pinsByProjectKey.value(key).allowedChannels;
    }

    // Helper to look up RemoteVersionInfo for an already-installed item if present in catalog
    auto findCatalogVersion = [&](const QString& verId, RemoteVersionInfo* verOut) -> bool {
        if (!entry || verId.isEmpty()) return false;
        for (const auto& v : entry->versions) {
            if (v.versionId == verId) {
                if (verOut) *verOut = v;
                return true;
            }
        }
        return false;
    };

    // 1. If installed AND NOT explicitly requested as an update/reinstall target,
    //    prefer reusing the already-installed compatible version first! (§7)
    if (hasInstalled && (!isRequestedTarget || !reqTarget.isUpdate)) {
        RemoteVersionInfo instVer;
        const bool inCat = findCatalogVersion(instItem.versionId, &instVer);
        if (!inCat) {
            ProviderId parsedPid = ProviderId::Modrinth;
            providerIdFromKey(instItem.providerId, &parsedPid);
            instVer.providerId = parsedPid;
            instVer.projectId = instItem.projectId;
            instVer.versionId = instItem.versionId;
            instVer.versionNumber = instItem.version;
            instVer.name = instItem.displayName;
            instVer.allowsDirectDownload = true;
            // Already locally verified on profile
            if (instItem.compatStatus == LocalCompatStatus::Compatible) {
                instVer.mcVersions = {st.req->profile.mcVersion};
                if (ctype == ContentType::Mod) instVer.loaders = {loaderName(st.req->profile.loader)};
            }
        }

        const bool compatibleLocally = (instItem.compatStatus != LocalCompatStatus::Incompatible);
        bool matchesPref = true;
        if (isRequestedTarget && !reqTarget.preferredVersionId.isEmpty()) {
            matchesPref = (instItem.versionId == reqTarget.preferredVersionId);
        }

        if (compatibleLocally && matchesPref) {
            CandidateChoice keep;
            keep.keepInstalled = true;
            keep.installedWasDisabled = !instItem.enabled;
            keep.compatibilityUnknown = (instItem.compatStatus == LocalCompatStatus::UnknownCompatibility);
            keep.existingRelativePath = instItem.relativePath;
            keep.existingVersion = instItem.version.isEmpty() ? instItem.versionId : instItem.version;
            keep.version = instVer;
            keep.declaredModId = instItem.modId.trimmed().toLower();
            out.push_back(std::move(keep));
        }
    }

    // If pinned (and user did not allow overriding the pin), DO NOT offer alternative versions! (§16)
    if (pinEnforced) {
        if (out.isEmpty() && entry) {
            // Try matching exact pinned version from catalog if not already added via keepInstalled
            for (const auto& v : entry->versions) {
                if ((!pin.pinnedVersionId.isEmpty() && v.versionId == pin.pinnedVersionId)
                    || (!pin.pinnedVersionNumber.isEmpty() && v.versionNumber == pin.pinnedVersionNumber)) {
                    CandidateChoice c;
                    c.keepInstalled = hasInstalled && instItem.versionId == v.versionId;
                    c.installedWasDisabled = hasInstalled && !instItem.enabled;
                    c.existingRelativePath = hasInstalled ? instItem.relativePath : QString();
                    c.existingVersion = hasInstalled ? instItem.version : QString();
                    c.version = v;
                    if (const auto* pf = v.primaryFile()) c.primaryFile = *pf;
                    c.declaredModId = entry->declaredModIdByVersionId.value(v.versionId).trimmed().toLower();
                    out.push_back(std::move(c));
                    break;
                }
            }
        }
        if (out.isEmpty() && noCandConflictOut) {
            noCandConflictOut->kind = DependencyConflictKind::PinnedDependencyConflict;
            noCandConflictOut->blocking = true;
            noCandConflictOut->projectKey = key;
            noCandConflictOut->displayName = entry ? entry->project.name : instItem.displayName;
            noCandConflictOut->explanation = QString("'%1' is pinned to version '%2' and cannot be automatically changed.")
                                                 .arg(noCandConflictOut->displayName,
                                                      pin.pinnedVersionNumber.isEmpty() ? pin.pinnedVersionId : pin.pinnedVersionNumber);
        }
        return out;
    }

    if (!entry) {
        if (out.isEmpty() && noCandConflictOut) {
            noCandConflictOut->kind = DependencyConflictKind::MissingRequiredDependency;
            noCandConflictOut->blocking = true;
            noCandConflictOut->projectKey = key;
            noCandConflictOut->displayName = key;
            noCandConflictOut->explanation = QString("Required dependency '%1' metadata is unavailable from enabled providers.").arg(key);
        }
        return out;
    }

    if (ctype == ContentType::Modpack) {
        if (noCandConflictOut) {
            noCandConflictOut->kind = DependencyConflictKind::ModpackDeferred;
            noCandConflictOut->blocking = true;
            noCandConflictOut->projectKey = key;
            noCandConflictOut->displayName = entry->project.name;
            noCandConflictOut->explanation = "Ready-made modpack installation is deferred to Milestone 3.2.";
        }
        return {};
    }

    // 2. Collect compatible catalog versions
    DependencyConflictKind lastRejKind = DependencyConflictKind::NoCompatibleRelease;
    QString lastRejReason;
    QString lastOfficialUrl = entry->project.websiteUrl;

    auto tryAddVersion = [&](const RemoteVersionInfo& v) {
        // Skip duplicate of keepInstalled versionId
        for (const auto& ex : out) {
            if (ex.version.versionId == v.versionId) return;
        }
        bool isUnknown = false;
        DependencyConflictKind rk = DependencyConflictKind::NoCompatibleRelease;
        QString rmsg;
        // If user explicitly chose preferredVersionId for a main target, allow its release channel
        ReleaseChannelMask effMask = allowedCh;
        if (isRequestedTarget && !reqTarget.preferredVersionId.isEmpty() && v.versionId == reqTarget.preferredVersionId) {
            effMask = ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta | ReleaseChannelFlag::Alpha;
        }
        if (!DependencyResolver::isVersionCompatibleWithProfile(entry, v, st.req->profile, ctype, effMask,
                                                                &isUnknown, &rk, &rmsg)) {
            if (lastRejKind == DependencyConflictKind::NoCompatibleRelease
                || rk == DependencyConflictKind::DistributionRestricted
                || rk == DependencyConflictKind::IncompatibleLoaderVersion) {
                lastRejKind = rk;
                lastRejReason = rmsg;
                if (!v.officialPageUrl.isEmpty()) lastOfficialUrl = v.officialPageUrl;
            }
            return;
        }
        CandidateChoice c;
        c.keepInstalled = false;
        c.compatibilityUnknown = isUnknown;
        c.existingRelativePath = hasInstalled ? instItem.relativePath : reqTarget.existingRelativePath;
        c.existingVersion = hasInstalled ? (instItem.version.isEmpty() ? instItem.versionId : instItem.version) : QString();
        c.installedWasDisabled = hasInstalled && !instItem.enabled;
        c.version = v;
        if (const auto* pf = v.primaryFile()) c.primaryFile = *pf;
        c.declaredModId = entry->declaredModIdByVersionId.value(v.versionId).trimmed().toLower();
        out.push_back(std::move(c));
    };

    // If an explicit preferredVersionId was requested for this target, honor it strictly first
    if (isRequestedTarget && !reqTarget.preferredVersionId.isEmpty()) {
        bool foundPref = false;
        for (const auto& v : entry->versions) {
            if (v.versionId == reqTarget.preferredVersionId) {
                foundPref = true;
                tryAddVersion(v);
                break;
            }
        }
        // Only fall back to other versions if preferredVersionId wasn't found in catalog at all
        if (!foundPref) {
            for (const auto& v : entry->versions) tryAddVersion(v);
        }
    } else {
        // Order candidates deterministically: Release > Beta > Alpha, preserving newest-first within each channel
        QVector<RemoteVersionInfo> ordered = entry->versions;
        std::stable_sort(ordered.begin(), ordered.end(), [](const RemoteVersionInfo& a, const RemoteVersionInfo& b) {
            auto rank = [](RemoteReleaseChannel ch) {
                switch (ch) {
                    case RemoteReleaseChannel::Release: return 0;
                    case RemoteReleaseChannel::Beta:    return 1;
                    case RemoteReleaseChannel::Alpha:   return 2;
                    case RemoteReleaseChannel::Unknown: return 3;
                }
                return 3;
            };
            if (rank(a.channel) != rank(b.channel)) return rank(a.channel) < rank(b.channel);
            if (!a.publishedAt.isEmpty() && !b.publishedAt.isEmpty() && a.publishedAt != b.publishedAt) {
                return a.publishedAt > b.publishedAt;
            }
            return false;
        });
        for (const auto& v : ordered) tryAddVersion(v);
    }

    if (out.isEmpty() && noCandConflictOut) {
        noCandConflictOut->kind = lastRejKind;
        noCandConflictOut->blocking = true;
        noCandConflictOut->projectKey = key;
        noCandConflictOut->displayName = entry->project.name;
        noCandConflictOut->officialPageUrl = lastOfficialUrl;
        noCandConflictOut->explanation = lastRejReason.isEmpty()
                                             ? QString("No compatible release of '%1' found for Minecraft %2 (%3).")
                                                   .arg(entry->project.name, st.req->profile.mcVersion, loaderName(st.req->profile.loader))
                                             : lastRejReason;
    }
    return out;
}

bool solveRecursive(SolverState& st, const QStringList& pendingQueue) {
    if (st.backtrackSteps >= st.req->maxBacktrackSteps) {
        st.budgetExceeded = true;
        return false;
    }

    // Find next unassigned node in pendingQueue
    QString nextKey;
    QStringList remaining;
    for (int i = 0; i < pendingQueue.size(); ++i) {
        if (!st.chosen.contains(pendingQueue[i])) {
            nextKey = pendingQueue[i];
            remaining = pendingQueue.mid(i + 1);
            break;
        }
    }
    if (nextKey.isEmpty()) {
        return true; // All reachable required & selected optional nodes satisfied!
    }

    if (st.chosen.size() >= st.req->maxNodes) {
        st.budgetExceeded = true;
        return false;
    }

    st.visitedNodes++;

    // Check if this node is explicitly forbidden by an already-chosen node
    if (st.forbiddenBy.contains(nextKey)) {
        DependencyConflict c;
        c.kind = DependencyConflictKind::ExplicitIncompatibility;
        c.blocking = true;
        c.projectKey = nextKey;
        const auto* e = st.catalog->findByKey(nextKey);
        c.displayName = e ? e->project.name : nextKey;
        c.explanation = QString("'%1' is declared incompatible with '%2'.").arg(c.displayName, st.forbiddenBy.value(nextKey));
        c.involvedItems = {c.displayName, st.forbiddenBy.value(nextKey)};
        st.recordConflict(c);
        return false;
    }

    DependencyConflict noCandConflict;
    const auto candidates = buildCandidatesForNode(st, nextKey, &noCandConflict);
    if (candidates.isEmpty()) {
        st.recordConflict(noCandConflict);
        return false;
    }

    const auto* entry = st.catalog->findByKey(nextKey);
    const QString nodeName = entry ? entry->project.name : nextKey;
    const int depth = st.nodeDepth.value(nextKey, 0);
    const bool isPinned = st.pinsByProjectKey.contains(nextKey)
                          && st.pinsByProjectKey.value(nextKey).isPinned()
                          && !st.req->allowOverridePinKeys.contains(nextKey);

    for (const auto& cand : candidates) {
        // 1. Validate candidate against ALL active incoming constraints on nextKey
        bool constraintOk = true;
        for (const auto& con : st.constraints.value(nextKey)) {
            if (!candidateSatisfiesConstraint(cand, con, st.req->profile.loader)) {
                constraintOk = false;
                DependencyConflict c;
                if (isPinned) {
                    c.kind = DependencyConflictKind::PinnedDependencyConflict;
                    c.explanation = QString("'%1' is pinned to '%2', which does not satisfy requirement from '%3' (%4).")
                                        .arg(nodeName, cand.version.versionNumber, con.fromDisplayName,
                                             !con.exactVersionId.isEmpty() ? ("version " + con.exactVersionId) : con.versionRange);
                } else if (!con.exactVersionId.isEmpty()) {
                    c.kind = DependencyConflictKind::ExactVersionConflict;
                    c.explanation = QString("'%1' requires exact version '%2' of '%3', conflicting with another constraint.")
                                        .arg(con.fromDisplayName, con.exactVersionId, nodeName);
                } else {
                    c.kind = DependencyConflictKind::VersionRangeConflict;
                    c.explanation = QString("'%1' requires '%2' matching '%3', which conflicts with available candidates.")
                                        .arg(con.fromDisplayName, nodeName, con.versionRange);
                }
                c.blocking = true;
                c.projectKey = nextKey;
                c.displayName = nodeName;
                c.involvedItems = {con.fromDisplayName, nodeName};
                st.recordConflict(c);
                break;
            }
        }
        if (!constraintOk) continue;

        // 2. Check duplicate modId against already-chosen nodes and existing unrelated installed enabled mods
        if (!cand.declaredModId.isEmpty()) {
            if (st.activeModIds.contains(cand.declaredModId) && st.activeModIds.value(cand.declaredModId) != nextKey) {
                DependencyConflict c;
                c.kind = DependencyConflictKind::DuplicateModId;
                c.blocking = true;
                c.projectKey = nextKey;
                c.displayName = nodeName;
                c.explanation = QString("Duplicate mod ID '%1' conflicts with '%2'.")
                                    .arg(cand.declaredModId, st.activeModIds.value(cand.declaredModId));
                c.involvedItems = {nodeName, st.activeModIds.value(cand.declaredModId)};
                st.recordConflict(c);
                continue;
            }
            if (st.installed.enabledModIdToProjectKey.contains(cand.declaredModId)
                && st.installed.enabledModIdToProjectKey.value(cand.declaredModId) != nextKey) {
                const QString conflictOwner = st.installed.enabledModIdToProjectKey.value(cand.declaredModId);
                // Only conflict if the existing mod isn't the same file being updated
                if (conflictOwner != ("local:" + cand.existingRelativePath)) {
                    DependencyConflict c;
                    c.kind = DependencyConflictKind::DuplicateModId;
                    c.blocking = true;
                    c.projectKey = nextKey;
                    c.displayName = nodeName;
                    c.explanation = QString("Mod ID '%1' is already provided by installed mod '%2'.")
                                        .arg(cand.declaredModId, st.installed.enabledModIdToName.value(cand.declaredModId));
                    c.involvedItems = {nodeName, st.installed.enabledModIdToName.value(cand.declaredModId)};
                    st.recordConflict(c);
                    continue;
                }
            }
        }

        // 3. Inspect outgoing edges of cand.version
        const auto edges = DependencyResolver::normalizedEdgesForVersion(entry, cand.version);
        bool edgeConflict = false;
        QVector<QPair<QString, ActiveConstraint>> addedConstraints;
        QVector<QPair<QString, QString>> addedForbidden;
        QStringList nextQueue = remaining;

        for (const auto& edge : edges) {
            if (edge.relation == DependencyRelationType::Embedded || edge.relation == DependencyRelationType::Unknown) {
                continue;
            }
            const QString targetKey = edge.targetKey();
            if (targetKey.isEmpty()) continue;

            if (edge.relation == DependencyRelationType::Incompatible) {
                // Conflicts with an already-chosen node?
                if (st.chosen.contains(targetKey)) {
                    edgeConflict = true;
                    DependencyConflict c;
                    c.kind = DependencyConflictKind::ExplicitIncompatibility;
                    c.blocking = true;
                    c.projectKey = targetKey;
                    c.displayName = edge.targetDisplayName.isEmpty() ? targetKey : edge.targetDisplayName;
                    c.explanation = QString("'%1' declares an explicit incompatibility with '%2'.")
                                        .arg(nodeName, c.displayName);
                    c.involvedItems = {nodeName, c.displayName};
                    st.recordConflict(c);
                    break;
                }
                // Conflicts with an already-installed enabled mod?
                if (st.installed.byProviderProjectKey.contains(targetKey)
                    && st.installed.byProviderProjectKey.value(targetKey).enabled) {
                    edgeConflict = true;
                    const auto& bad = st.installed.byProviderProjectKey.value(targetKey);
                    DependencyConflict c;
                    c.kind = DependencyConflictKind::ExplicitIncompatibility;
                    c.blocking = true;
                    c.projectKey = targetKey;
                    c.displayName = bad.displayName.isEmpty() ? bad.fileName : bad.displayName;
                    c.explanation = QString("'%1' is incompatible with already-installed mod '%2'.")
                                        .arg(nodeName, c.displayName);
                    c.involvedItems = {nodeName, c.displayName};
                    st.recordConflict(c);
                    break;
                }
                addedForbidden.push_back({targetKey, nodeName});
                continue;
            }

            const bool followEdge = (edge.relation == DependencyRelationType::Required)
                                    || (edge.relation == DependencyRelationType::Optional
                                        && st.req->selectedOptionalKeys.contains(targetKey));
            if (!followEdge) continue;

            ActiveConstraint con;
            con.fromProjectKey = nextKey;
            con.fromDisplayName = nodeName;
            con.exactVersionId = edge.targetVersionId;
            con.versionRange = edge.versionConstraint;

            // Cycle or diamond: targetKey already chosen -> verify consistency!
            if (st.chosen.contains(targetKey)) {
                const auto& existingChoice = st.chosen.value(targetKey);
                if (!candidateSatisfiesConstraint(existingChoice, con, st.req->profile.loader)) {
                    edgeConflict = true;
                    DependencyConflict c;
                    c.kind = !con.exactVersionId.isEmpty()
                                 ? DependencyConflictKind::ExactVersionConflict
                                 : DependencyConflictKind::VersionRangeConflict;
                    c.blocking = true;
                    c.projectKey = targetKey;
                    const auto* te = st.catalog->findByKey(targetKey);
                    c.displayName = te ? te->project.name : targetKey;
                    c.explanation = QString("'%1' requires '%2' (%3), conflicting with already-selected version '%4'.")
                                        .arg(nodeName, c.displayName,
                                             !con.exactVersionId.isEmpty() ? con.exactVersionId : con.versionRange,
                                             existingChoice.version.versionNumber);
                    c.involvedItems = {nodeName, c.displayName};
                    st.recordConflict(c);
                    break;
                }
                addedConstraints.push_back({targetKey, con});
            } else {
                if (depth + 1 > st.req->maxDepth) {
                    edgeConflict = true;
                    DependencyConflict c;
                    c.kind = DependencyConflictKind::SearchBudgetExceeded;
                    c.blocking = true;
                    c.projectKey = targetKey;
                    c.displayName = targetKey;
                    c.explanation = QString("Dependency depth exceeded limit (%1) while resolving '%2'.").arg(st.req->maxDepth).arg(nodeName);
                    st.recordConflict(c);
                    break;
                }
                addedConstraints.push_back({targetKey, con});
                if (!nextQueue.contains(targetKey)) nextQueue.push_back(targetKey);
            }
        }
        if (edgeConflict) {
            st.backtrackSteps++;
            continue;
        }

        // 4. Commit tentative assignment and recurse
        st.chosen.insert(nextKey, cand);
        const bool insertedModId = !cand.declaredModId.isEmpty() && !st.activeModIds.contains(cand.declaredModId);
        if (insertedModId) st.activeModIds.insert(cand.declaredModId, nextKey);

        QHash<QString, int> prevDepths;
        for (const auto& ac : addedConstraints) {
            st.constraints[ac.first].push_back(ac.second);
            if (!st.requiredBy[ac.first].contains(nodeName)) {
                st.requiredBy[ac.first].push_back(nodeName);
            }
            if (!st.nodeDepth.contains(ac.first)) {
                prevDepths.insert(ac.first, -1);
                st.nodeDepth.insert(ac.first, depth + 1);
            }
        }
        QStringList addedForbKeys;
        for (const auto& fb : addedForbidden) {
            if (!st.forbiddenBy.contains(fb.first)) {
                st.forbiddenBy.insert(fb.first, fb.second);
                addedForbKeys.push_back(fb.first);
            }
        }

        if (solveRecursive(st, nextQueue)) {
            return true;
        }

        // 5. Backtrack cleanly
        st.backtrackSteps++;
        st.chosen.remove(nextKey);
        if (insertedModId) st.activeModIds.remove(cand.declaredModId);
        for (const auto& ac : addedConstraints) {
            auto& vec = st.constraints[ac.first];
            if (!vec.isEmpty()) vec.removeLast();
            st.requiredBy[ac.first].removeAll(nodeName);
        }
        for (auto it = prevDepths.constBegin(); it != prevDepths.constEnd(); ++it) {
            st.nodeDepth.remove(it.key());
        }
        for (const QString& fk : addedForbKeys) {
            st.forbiddenBy.remove(fk);
        }
    }

    return false;
}

} // namespace

// ================= DependencyResolver =================

bool DependencyResolver::satisfiesVersionConstraint(const QString& actualVersion,
                                                    const QString& constraintExpr,
                                                    LoaderType loaderHint) {
    const QString expr = constraintExpr.trimmed();
    if (expr.isEmpty() || expr == "*" || expr == "any") return true;
    const QString actual = actualVersion.trimmed();
    if (actual.isEmpty()) return false;

    auto evalOne = [&](const QString& verCandidate) -> bool {
        if (verCandidate.isEmpty()) return false;
        if (expr.startsWith('[') || expr.startsWith('(')) {
            return ContentMetadataParser::matchesMavenVersionRange(verCandidate, expr);
        }
        if (loaderHint == LoaderType::Forge || loaderHint == LoaderType::NeoForge) {
            if (expr.contains('[') || expr.contains('(')) {
                return ContentMetadataParser::matchesMavenVersionRange(verCandidate, expr);
            }
        }
        return ContentMetadataParser::matchesFabricVersionRange(verCandidate, expr);
    };

    if (evalOne(actual)) return true;

    // Normalize common Modrinth / CurseForge prefixed & loader-suffixed version strings such as:
    //   "mc26.3-0.9.3-fabric"    -> "0.9.3-fabric" -> "0.9.3"
    //   "mc1.21.1-0.8.13-fabric" -> "0.8.13-fabric" -> "0.8.13"
    //   "fabric-1.2.3+1.21.1"    -> "1.2.3+1.21.1" -> "1.2.3"
    //   "v2.1.0"                 -> "2.1.0"
    static const QRegularExpression rxMcPrefix(QStringLiteral("^(?:mc)?\\d+(?:\\.\\d+)+[-+_](.+)$"),
                                               QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression rxLoaderPrefix(QStringLiteral("^(?:fabric|forge|neoforge|quilt|v)[-_+]?(\\d+.*)$"),
                                                   QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression rxLoaderSuffix(QStringLiteral("^(.+?)[-+_](?:fabric|forge|neoforge|quilt)(?:[-+_].*)?$"),
                                                   QRegularExpression::CaseInsensitiveOption);

    auto tryWithSuffixStrip = [&](const QString& cand) -> bool {
        if (evalOne(cand)) return true;
        const auto mSuf = rxLoaderSuffix.match(cand);
        if (mSuf.hasMatch() && evalOne(mSuf.captured(1).trimmed())) return true;
        return false;
    };

    if (tryWithSuffixStrip(actual)) return true;

    const auto mMc = rxMcPrefix.match(actual);
    if (mMc.hasMatch()) {
        const QString stripped = mMc.captured(1).trimmed();
        if (tryWithSuffixStrip(stripped)) return true;
        const auto mInner = rxLoaderPrefix.match(stripped);
        if (mInner.hasMatch() && tryWithSuffixStrip(mInner.captured(1).trimmed())) return true;
    }
    const auto mLd = rxLoaderPrefix.match(actual);
    if (mLd.hasMatch()) {
        const QString stripped = mLd.captured(1).trimmed();
        if (tryWithSuffixStrip(stripped)) return true;
        const auto mInner = rxMcPrefix.match(stripped);
        if (mInner.hasMatch() && tryWithSuffixStrip(mInner.captured(1).trimmed())) return true;
    }
    return false;
}

bool DependencyResolver::isVersionCompatibleWithProfile(const DependencyCatalogEntry* entry,
                                                        const RemoteVersionInfo& version,
                                                        const GameProfile& profile,
                                                        ContentType contentType,
                                                        ReleaseChannelMask allowedChannels,
                                                        bool* compatibilityUnknownOut,
                                                        DependencyConflictKind* rejectKindOut,
                                                        QString* rejectReasonOut) {
    if (compatibilityUnknownOut) *compatibilityUnknownOut = false;

    const QString projName = entry ? entry->project.name : version.projectId;
    if (contentType == ContentType::Modpack) {
        if (rejectKindOut) *rejectKindOut = DependencyConflictKind::ModpackDeferred;
        if (rejectReasonOut) *rejectReasonOut = "Ready-made modpack installation is deferred to Milestone 3.2.";
        return false;
    }

    if (!version.allowsDirectDownload || version.primaryFile() == nullptr
        || version.primaryFile()->downloadUrl.trimmed().isEmpty()) {
        if (rejectKindOut) *rejectKindOut = DependencyConflictKind::DistributionRestricted;
        if (rejectReasonOut) {
            *rejectReasonOut = QString("'%1' (%2) restricts direct third-party downloads. Download manually from the official page.")
                                   .arg(projName, version.versionNumber);
        }
        return false;
    }

    if (!isReleaseChannelAllowed(version.channel, allowedChannels)) {
        if (rejectKindOut) *rejectKindOut = DependencyConflictKind::NoCompatibleRelease;
        if (rejectReasonOut) {
            *rejectReasonOut = QString("Release '%1' (%2) is in %3 channel, excluded by current release channel preference (%4).")
                                   .arg(projName, version.versionNumber,
                                        remoteReleaseChannelName(version.channel),
                                        releaseChannelMaskText(allowedChannels));
        }
        return false;
    }

    if (version.mcVersions.isEmpty() && version.loaders.isEmpty()) {
        if (compatibilityUnknownOut) *compatibilityUnknownOut = true;
        return true;
    }

    if (!version.mcVersions.isEmpty() && !version.mcVersions.contains(profile.mcVersion, Qt::CaseInsensitive)) {
        if (rejectKindOut) *rejectKindOut = DependencyConflictKind::IncompatibleMcVersion;
        if (rejectReasonOut) {
            *rejectReasonOut = QString("'%1' (%2) targets Minecraft %3, incompatible with profile MC %4.")
                                   .arg(projName, version.versionNumber, version.mcVersions.join(", "), profile.mcVersion);
        }
        return false;
    }

    if (contentType == ContentType::Mod) {
        if (profile.loader == LoaderType::Vanilla) {
            if (rejectKindOut) *rejectKindOut = DependencyConflictKind::UnsupportedLoader;
            if (rejectReasonOut) {
                *rejectReasonOut = QString("Profile '%1' uses Vanilla %2 and does not support mods.")
                                       .arg(profile.name, profile.mcVersion);
            }
            return false;
        }
        const QString profLoader = loaderName(profile.loader);
        if (!version.loaders.isEmpty() && !version.loaders.contains(profLoader, Qt::CaseInsensitive)) {
            if (rejectKindOut) *rejectKindOut = DependencyConflictKind::UnsupportedLoader;
            if (rejectReasonOut) {
                *rejectReasonOut = QString("'%1' (%2) supports %3, incompatible with profile loader %4.")
                                       .arg(projName, version.versionNumber, version.loaders.join("/"), profLoader);
            }
            return false;
        }
        // Check explicit loader version requirement if known
        if (entry && !profile.loaderVersion.trimmed().isEmpty()) {
            const QString loaderReq = entry->loaderVersionRequirementByVersionId.value(version.versionId).trimmed();
            if (!loaderReq.isEmpty() && !satisfiesVersionConstraint(profile.loaderVersion, loaderReq, profile.loader)) {
                if (rejectKindOut) *rejectKindOut = DependencyConflictKind::IncompatibleLoaderVersion;
                if (rejectReasonOut) {
                    *rejectReasonOut = QString("'%1' (%2) requires %3 %4, whereas profile uses %3 %5.")
                                           .arg(projName, version.versionNumber, profLoader, loaderReq, profile.loaderVersion);
                }
                return false;
            }
        }
    }

    return true;
}

QVector<NormalizedDependencyEdge> DependencyResolver::normalizedEdgesForVersion(const DependencyCatalogEntry* entry,
                                                                                const RemoteVersionInfo& version) {
    QVector<NormalizedDependencyEdge> out;
    const QString srcName = entry ? entry->project.name : version.projectId;
    const QString origin = providerIdKey(version.providerId);

    for (const auto& d : version.dependencies) {
        NormalizedDependencyEdge e;
        e.sourceProvider = version.providerId;
        e.sourceProjectId = version.projectId;
        e.sourceVersionId = version.versionId;
        e.sourceDisplayName = srcName;
        e.targetProvider = d.providerId;
        e.targetProjectId = d.projectId;
        e.targetVersionId = d.versionId;
        e.targetFileName = d.fileName;
        e.targetDisplayName = d.displayName;
        e.relation = fromRemoteDependencyType(d.type);
        e.origin = origin;
        out.push_back(std::move(e));
    }

    if (entry && entry->extraEdgesByVersionId.contains(version.versionId)) {
        for (const auto& ex : entry->extraEdgesByVersionId.value(version.versionId)) {
            out.push_back(ex);
        }
    }
    return out;
}

DependencyResolutionResult DependencyResolver::solve(const DependencyResolutionRequest& request,
                                                     const DependencyCandidateCatalog& catalog) {
    DependencyResolutionResult result;
    if (request.targets.isEmpty()) {
        result.solved = true;
        return result;
    }

    SolverState st;
    st.req = &request;
    st.catalog = &catalog;
    st.installed = buildInstalledLookup(request.installedSnapshot);

    for (const auto& pin : request.pins) {
        if (!pin.providerId.trimmed().isEmpty() && !pin.projectId.trimmed().isEmpty()) {
            st.pinsByProjectKey.insert(makeProviderProjectKey(pin.providerId, pin.projectId), pin);
        }
    }

    QStringList initialQueue;
    for (const auto& t : request.targets) {
        const QString key = makeProviderProjectKey(t.providerId, t.projectId);
        st.targetsByKey.insert(key, t);
        st.contentTypeByKey.insert(key, t.contentType);
        st.nodeDepth.insert(key, 0);
        // Seed any explicit version range constraints & requiring mod names (missing-dependency resolution)
        const QStringList extraReqBy = request.extraRequiredByKey.value(key);
        for (const QString& rng : request.extraRequiredRangesByKey.value(key)) {
            if (!rng.trimmed().isEmpty() && rng.trimmed() != "*") {
                ActiveConstraint con;
                con.fromProjectKey = QStringLiteral("installed_profile");
                con.fromDisplayName = extraReqBy.isEmpty()
                                          ? QStringLiteral("Installed mod")
                                          : extraReqBy.join(", ");
                con.versionRange = rng.trimmed();
                st.constraints[key].push_back(con);
            }
        }
        for (const QString& reqBy : extraReqBy) {
            if (!reqBy.trimmed().isEmpty() && !st.requiredBy[key].contains(reqBy.trimmed())) {
                st.requiredBy[key].push_back(reqBy.trimmed());
            }
        }
        // If updating an unattributed local item by relativePath, honor any pin attached to that relativePath
        if (!t.existingRelativePath.isEmpty() && !st.pinsByProjectKey.contains(key)) {
            for (const auto& pin : request.pins) {
                if (pin.relativePath == t.existingRelativePath && pin.isPinned()) {
                    st.pinsByProjectKey.insert(key, pin);
                    break;
                }
            }
        }
        if (!initialQueue.contains(key)) initialQueue.push_back(key);
    }

    const bool ok = solveRecursive(st, initialQueue);
    result.visitedNodes = st.visitedNodes;
    result.backtrackSteps = st.backtrackSteps;

    if (!ok) {
        result.solved = false;
        result.hasBlockingConflicts = true;
        if (st.hasBestConflict) {
            result.conflicts.push_back(st.bestConflict);
        } else if (st.budgetExceeded) {
            DependencyConflict c;
            c.kind = DependencyConflictKind::SearchBudgetExceeded;
            c.blocking = true;
            c.explanation = "Dependency resolution exceeded bounded search budget; simplify selection or inspect version constraints manually.";
            result.conflicts.push_back(c);
        } else {
            DependencyConflict c;
            c.kind = DependencyConflictKind::NoCompatibleRelease;
            c.blocking = true;
            c.explanation = "No consistent set of compatible versions could be found for the selected profile.";
            result.conflicts.push_back(c);
        }
        return result;
    }

    // Build topological order: dependencies first, main requested targets after
    QStringList topoOrder;
    QSet<QString> visited;
    QSet<QString> inStack;
    std::function<void(const QString&)> dfsTopo = [&](const QString& key) {
        if (visited.contains(key) || inStack.contains(key)) return;
        inStack.insert(key);
        const auto* entry = catalog.findByKey(key);
        if (st.chosen.contains(key)) {
            const auto edges = normalizedEdgesForVersion(entry, st.chosen.value(key).version);
            for (const auto& e : edges) {
                if (e.relation == DependencyRelationType::Required
                    || (e.relation == DependencyRelationType::Optional && request.selectedOptionalKeys.contains(e.targetKey()))) {
                    const QString tk = e.targetKey();
                    if (!tk.isEmpty() && st.chosen.contains(tk)) {
                        dfsTopo(tk);
                    }
                }
            }
        }
        inStack.remove(key);
        visited.insert(key);
        topoOrder.push_back(key);
    };
    for (const QString& k : initialQueue) dfsTopo(k);
    for (auto it = st.chosen.constBegin(); it != st.chosen.constEnd(); ++it) dfsTopo(it.key());

    // Partition chosen nodes into actions, satisfiedDependencies, and disabled-dep confirmation checks
    QHash<QString, OptionalDependencyChoice> optionalMap;
    for (const QString& key : topoOrder) {
        if (!st.chosen.contains(key)) continue;
        const auto& cand = st.chosen.value(key);
        const auto* entry = catalog.findByKey(key);
        const bool isMain = st.targetsByKey.contains(key);
        const RequestedInstallTarget mainTarget = st.targetsByKey.value(key);

        RemoteProjectSummary proj;
        if (entry) {
            proj = entry->project;
        } else {
            proj.providerId = cand.version.providerId;
            proj.projectId = cand.version.projectId;
            proj.name = cand.version.name.isEmpty() ? cand.version.projectId : cand.version.name;
            proj.contentType = st.contentTypeByKey.value(key, ContentType::Mod);
        }

        // Collect optional & embedded edges for UI reporting
        const auto edges = normalizedEdgesForVersion(entry, cand.version);
        for (const auto& e : edges) {
            if (e.relation == DependencyRelationType::Embedded) {
                result.warnings << QString("'%1' embeds dependency '%2' (no separate download required).")
                                       .arg(proj.name, e.targetDisplayName.isEmpty() ? e.targetProjectId : e.targetDisplayName);
                continue;
            }
            if (e.relation == DependencyRelationType::Optional && !e.targetProjectId.isEmpty()) {
                const QString optKey = e.targetKey();
                if (!optionalMap.contains(optKey)) {
                    OptionalDependencyChoice opt;
                    opt.providerId = e.targetProvider;
                    opt.projectId = e.targetProjectId;
                    const auto* oe = catalog.findByKey(optKey);
                    opt.displayName = oe ? oe->project.name
                                         : (e.targetDisplayName.isEmpty() ? e.targetProjectId : e.targetDisplayName);
                    opt.iconUrl = oe ? oe->project.iconUrl : QString();
                    opt.alreadyInstalled = st.installed.byProviderProjectKey.contains(optKey)
                                           && st.installed.byProviderProjectKey.value(optKey).enabled;
                    opt.selected = request.selectedOptionalKeys.contains(optKey);
                    if (oe) {
                        for (const auto& ov : oe->versions) {
                            if (isVersionCompatibleWithProfile(oe, ov, request.profile, oe->project.contentType,
                                                               request.defaultAllowedChannels)) {
                                opt.compatibleAvailable = true;
                                opt.proposedVersion = ov.versionNumber;
                                if (const auto* pf = ov.primaryFile()) opt.downloadSizeBytes = pf->sizeBytes;
                                break;
                            }
                        }
                    }
                    opt.note = opt.alreadyInstalled
                                   ? "Already installed"
                                   : (opt.compatibleAvailable ? "Compatible optional release available"
                                                              : "Metadata or compatible release unavailable");
                    optionalMap.insert(optKey, opt);
                }
                if (!optionalMap[optKey].requestedBy.contains(proj.name)) {
                    optionalMap[optKey].requestedBy << proj.name;
                }
            }
            if (e.relation == DependencyRelationType::Unknown && !e.targetDisplayName.isEmpty()) {
                result.unresolvedRelationships << QString("'%1' declares an unsupported relationship with '%2'.")
                                                      .arg(proj.name, e.targetDisplayName);
            }
        }

        PlannedContentAction act;
        act.project = proj;
        act.selectedVersion = cand.version;
        act.selectedFile = cand.primaryFile;
        act.existingRelativePath = cand.existingRelativePath;
        act.existingVersion = cand.existingVersion;
        act.existingWasDisabled = cand.installedWasDisabled;
        act.worldFolder = mainTarget.worldFolder;
        act.preserveDisabledState = mainTarget.preserveDisabledState;
        act.requiredBy = st.requiredBy.value(key);
        act.compatibilityUnknown = cand.compatibilityUnknown;

        if (cand.compatibilityUnknown) {
            const QString w = QString("'%1' does not declare structured MC/loader metadata (Unknown Compatibility — local inspection enforced before publish).").arg(proj.name);
            act.warnings << w;
            result.warnings << w;
        }

        if (cand.keepInstalled) {
            if (cand.installedWasDisabled) {
                if (request.allowEnableDisabledKeys.contains(key)) {
                    act.kind = PlannedActionKind::EnableDisabledDependency;
                    act.reason = QString("Re-enable installed disabled dependency required by %1.")
                                     .arg(act.requiredBy.isEmpty() ? QString("selection") : act.requiredBy.join(", "));
                    result.actions.push_back(std::move(act));
                } else {
                    DependencyConflict c;
                    c.kind = DependencyConflictKind::DisabledDependencyNeedsConfirmation;
                    c.blocking = true;
                    c.projectKey = key;
                    c.displayName = proj.name;
                    c.explanation = QString("Required dependency '%1' is already installed but currently disabled. Confirm enabling it before installing.")
                                        .arg(proj.name);
                    c.involvedItems = act.requiredBy;
                    result.conflicts.push_back(std::move(c));
                    result.hasBlockingConflicts = true;
                }
            } else {
                act.kind = PlannedActionKind::AlreadySatisfied;
                act.reason = QString("Already installed (v%1) and compatible — reused without re-downloading.").arg(cand.existingVersion);
                result.satisfiedDependencies.push_back(std::move(act));
            }
            continue;
        }

        // Needs download / install / update
        const bool isDepOnlyTarget = request.dependencyOnlyTargetKeys.contains(key);
        if (isMain && mainTarget.isUpdate) {
            act.kind = PlannedActionKind::UpdateExisting;
            act.reason = isDepOnlyTarget && !act.requiredBy.isEmpty()
                             ? QString("Upgrade incompatible dependency (%1 -> %2) required by %3.")
                                   .arg(cand.existingVersion, cand.version.versionNumber, act.requiredBy.join(", "))
                             : QString("Update from %1 to %2.").arg(cand.existingVersion, cand.version.versionNumber);
        } else if (!cand.existingRelativePath.isEmpty() && !isMain) {
            act.kind = PlannedActionKind::UpdateExisting;
            act.reason = QString("Upgrade existing dependency (%1 -> %2) required by %3.")
                             .arg(cand.existingVersion, cand.version.versionNumber, act.requiredBy.join(", "));
        } else if (isMain && isDepOnlyTarget) {
            act.kind = PlannedActionKind::InstallRequiredDependency;
            const QStringList extraRanges = request.extraRequiredRangesByKey.value(key);
            const QString rngNote = extraRanges.isEmpty()
                                        ? QString()
                                        : QString(" [%1]").arg(extraRanges.join(", "));
            act.reason = QString("Required by %1%2.")
                             .arg(act.requiredBy.isEmpty() ? QStringLiteral("installed mod") : act.requiredBy.join(", "),
                                  rngNote);
        } else if (isMain) {
            act.kind = PlannedActionKind::InstallMain;
            act.reason = "Selected by user.";
        } else if (request.selectedOptionalKeys.contains(key) && act.requiredBy.isEmpty()) {
            act.kind = PlannedActionKind::InstallOptionalDependency;
            act.reason = "Optional dependency selected by user.";
        } else if (request.selectedOptionalKeys.contains(key)) {
            // Check whether any required edge actually needs this key
            bool hasReqParent = false;
            for (const auto& ac : st.constraints.value(key)) {
                if (st.chosen.contains(ac.fromProjectKey)) {
                    const auto* pe = catalog.findByKey(ac.fromProjectKey);
                    const auto pedges = normalizedEdgesForVersion(pe, st.chosen.value(ac.fromProjectKey).version);
                    for (const auto& peEdge : pedges) {
                        if (peEdge.relation == DependencyRelationType::Required && peEdge.targetKey() == key) {
                            hasReqParent = true;
                            break;
                        }
                    }
                }
            }
            act.kind = hasReqParent ? PlannedActionKind::InstallRequiredDependency
                                    : PlannedActionKind::InstallOptionalDependency;
            act.reason = hasReqParent
                             ? QString("Required by %1.").arg(act.requiredBy.join(", "))
                             : QString("Optional dependency for %1.").arg(act.requiredBy.join(", "));
        } else {
            act.kind = PlannedActionKind::InstallRequiredDependency;
            act.reason = QString("Required by %1.").arg(act.requiredBy.join(", "));
        }

        if (act.selectedFile.sizeBytes > 0) {
            result.estimatedDownloadBytes += act.selectedFile.sizeBytes;
        }
        result.actions.push_back(std::move(act));
    }

    for (auto it = optionalMap.constBegin(); it != optionalMap.constEnd(); ++it) {
        result.optionalChoices.push_back(it.value());
    }
    std::sort(result.optionalChoices.begin(), result.optionalChoices.end(),
              [](const OptionalDependencyChoice& a, const OptionalDependencyChoice& b) {
                  return a.displayName.compare(b.displayName, Qt::CaseInsensitive) < 0;
              });

    result.solved = !result.hasBlockingConflicts;
    return result;
}

QVector<DependentModWarning> DependencyResolver::findDependentInstalledMods(const ProfileContentSnapshot& snapshot,
                                                                            const QString& targetRelativePath) {
    QVector<DependentModWarning> out;
    const InstalledContentItem* target = nullptr;
    for (const auto& m : snapshot.mods) {
        if (m.relativePath == targetRelativePath) {
            target = &m;
            break;
        }
    }
    if (!target) return out;

    const QString targetModId = target->modId.trimmed().toLower();
    if (targetModId.isEmpty()) return out;

    for (const auto& other : snapshot.mods) {
        if (other.relativePath == targetRelativePath || !other.enabled) continue;
        for (const auto& dep : other.dependencies) {
            if (!dep.required || dep.isPlatformConstraint) continue;
            if (dep.modId.trimmed().toLower() == targetModId) {
                DependentModWarning w;
                w.dependentRelativePath = other.relativePath;
                w.dependentDisplayName = other.displayName.isEmpty() ? other.fileName : other.displayName;
                w.dependentModId = other.modId;
                w.declaredRequirement = dep.versionRange.isEmpty() ? "*" : dep.versionRange;
                out.push_back(std::move(w));
                break;
            }
        }
    }
    return out;
}

// ================= DependencyResolutionCoordinator =================

DependencyResolutionCoordinator::DependencyResolutionCoordinator(ContentBrowserManager* browserManager,
                                                                 QObject* parent)
    : QObject(parent), m_browser(browserManager) {
    if (m_browser) {
        connect(m_browser, &ContentBrowserManager::projectDetailsFinished,
                this, &DependencyResolutionCoordinator::onProjectDetailsFinished);
        connect(m_browser, &ContentBrowserManager::versionsFinished,
                this, &DependencyResolutionCoordinator::onVersionsFinished);
    }
}

void DependencyResolutionCoordinator::startResolution(const DependencyResolutionRequest& request) {
    cancel();

    m_running = true;
    ++m_runId;
    m_request = request;
    m_catalog = DependencyCandidateCatalog{};
    m_queue.clear();
    m_discoveredKeys.clear();
    m_nodeDepth.clear();
    m_pendingDetails.clear();
    m_pendingVersions.clear();
    m_fetchedVersions.clear();
    m_summaries.clear();
    m_versionsByKey.clear();

    if (!m_browser || request.targets.isEmpty()) {
        m_running = false;
        const quint64 runId = m_runId;
        DependencyResolutionResult emptyRes;
        emptyRes.solved = request.targets.isEmpty();
        QMetaObject::invokeMethod(this, [this, runId, emptyRes]() {
            if (runId == m_runId) emit resolutionFinished(emptyRes);
        }, Qt::QueuedConnection);
        return;
    }

    emit progressMessage("Collecting project and dependency metadata...");
    for (const auto& t : request.targets) {
        enqueueNode(t.providerId, t.projectId, 0);
    }
    pumpFetches();
    checkDoneAndSolve();
}

void DependencyResolutionCoordinator::cancel() {
    if (!m_running) return;
    m_running = false;
    ++m_runId;
    m_queue.clear();
    m_pendingDetails.clear();
    m_pendingVersions.clear();
}

void DependencyResolutionCoordinator::enqueueNode(ProviderId providerId, const QString& projectId, int depth) {
    if (projectId.trimmed().isEmpty()) return;
    if (depth > m_request.maxDepth) return;
    if (m_discoveredKeys.size() >= m_request.maxNodes) return;

    const QString key = makeProviderProjectKey(providerId, projectId);
    if (m_discoveredKeys.contains(key)) return;
    m_discoveredKeys.insert(key);
    m_nodeDepth.insert(key, depth);
    m_queue.push_back({providerId, projectId, depth});
}

void DependencyResolutionCoordinator::pumpFetches() {
    if (!m_running || !m_browser) return;
    const QString mcVer = m_request.profile.mcVersion;
    const QString loaderStr = (m_request.profile.loader != LoaderType::Vanilla)
                                  ? loaderName(m_request.profile.loader)
                                  : QString();

    while (!m_queue.isEmpty() && (m_pendingDetails.size() + m_pendingVersions.size()) < 8) {
        const PendingNode node = m_queue.takeFirst();
        const QString key = makeProviderProjectKey(node.providerId, node.projectId);

        m_pendingDetails.insert(key);
        m_pendingVersions.insert(key);

        // Determine whether to filter versions by loader (only for mods; packs/shaders omit loader filter)
        ContentType ct = ContentType::Mod;
        for (const auto& t : m_request.targets) {
            if (makeProviderProjectKey(t.providerId, t.projectId) == key) {
                ct = t.contentType;
                break;
            }
        }
        const QString effLoader = (ct == ContentType::Mod) ? loaderStr : QString();

        m_browser->fetchProjectDetails(node.providerId, node.projectId, false);
        m_browser->fetchVersions(node.providerId, node.projectId, mcVer, effLoader, false);
    }
}

void DependencyResolutionCoordinator::onProjectDetailsFinished(ProviderId providerId,
                                                               const QString& projectId,
                                                               const RemoteProjectDetails& details,
                                                               const QString& /*errorMessage*/) {
    if (!m_running) return;
    const QString key = makeProviderProjectKey(providerId, projectId);
    if (!m_pendingDetails.contains(key)) return;
    m_pendingDetails.remove(key);

    if (details.loaded) {
        m_summaries.insert(key, details.summary);
    }
    pumpFetches();
    checkDoneAndSolve();
}

void DependencyResolutionCoordinator::onVersionsFinished(ProviderId providerId,
                                                         const QString& projectId,
                                                         const QVector<RemoteVersionInfo>& versions,
                                                         bool /*fromCache*/,
                                                         bool /*cacheExpired*/,
                                                         const QString& /*errorMessage*/) {
    if (!m_running) return;
    const QString key = makeProviderProjectKey(providerId, projectId);
    if (!m_pendingVersions.contains(key)) return;
    m_pendingVersions.remove(key);
    m_fetchedVersions.insert(key);
    m_versionsByKey.insert(key, versions);

    const int curDepth = m_nodeDepth.value(key, 0);

    // Inspect dependencies of the top compatible candidate versions (and preferredVersionId if specified)
    // to expand the BFS dependency graph without downloading unrelated historical versions! (§20)
    QString prefVerId;
    for (const auto& t : m_request.targets) {
        if (makeProviderProjectKey(t.providerId, t.projectId) == key) {
            prefVerId = t.preferredVersionId;
            break;
        }
    }

    int inspectedCount = 0;
    for (const auto& v : versions) {
        const bool isPref = !prefVerId.isEmpty() && v.versionId == prefVerId;
        if (!isPref && inspectedCount >= 4) continue;
        if (!isPref) ++inspectedCount;

        for (const auto& dep : v.dependencies) {
            if (dep.projectId.trimmed().isEmpty()) continue;
            if (dep.type == RemoteDependencyType::Required
                || dep.type == RemoteDependencyType::Optional) {
                enqueueNode(dep.providerId, dep.projectId, curDepth + 1);
            }
        }
    }

    emit progressMessage(QString("Resolved metadata for %1 project(s)...").arg(m_fetchedVersions.size()));
    pumpFetches();
    checkDoneAndSolve();
}

void DependencyResolutionCoordinator::checkDoneAndSolve() {
    if (!m_running) return;
    if (!m_queue.isEmpty() || !m_pendingDetails.isEmpty() || !m_pendingVersions.isEmpty()) return;

    m_running = false;

    for (const QString& key : m_discoveredKeys) {
        RemoteProjectSummary sum = m_summaries.value(key);
        if (sum.projectId.isEmpty()) {
            const int sep = key.indexOf(':');
            ProviderId parsedPid = ProviderId::Modrinth;
            providerIdFromKey(key.left(sep), &parsedPid);
            sum.providerId = parsedPid;
            sum.projectId = key.mid(sep + 1);
            sum.name = sum.projectId;
        }
        // Preserve requested ContentType for direct targets
        for (const auto& t : m_request.targets) {
            if (makeProviderProjectKey(t.providerId, t.projectId) == key) {
                sum.contentType = t.contentType;
                break;
            }
        }
        m_catalog.insert(sum, m_versionsByKey.value(key));
    }

    emit progressMessage("Solving deterministic dependency constraints...");
    const quint64 runId = m_runId;
    const auto res = DependencyResolver::solve(m_request, m_catalog);
    QMetaObject::invokeMethod(this, [this, runId, res]() {
        if (runId == m_runId) emit resolutionFinished(res);
    }, Qt::QueuedConnection);
}

} // namespace hiko
