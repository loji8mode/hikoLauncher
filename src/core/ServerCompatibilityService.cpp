#include "ServerCompatibilityService.h"

#include "ContentArchiveReader.h"
#include "ContentMetadataParser.h"
#include "DownloadManager.h"
#include "ServerConfigService.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <QTimer>
#include <QUuid>

namespace hiko {

namespace {

constexpr qint64 kServerTxnDiskHeadroomBytes = 128LL * 1024 * 1024;

QString canonicalModId(const QString& raw) {
    return raw.trimmed().toLower();
}

bool writeJournalAtomic(const QString& journalPath, const QJsonObject& obj) {
    QDir().mkpath(QFileInfo(journalPath).absolutePath());
    QSaveFile sf(journalPath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    sf.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    return sf.commit();
}

bool rollbackServerJournalFile(const QString& journalPath, QStringList* messagesOut = nullptr) {
    QFile jf(journalPath);
    if (!jf.open(QIODevice::ReadOnly)) return false;
    const auto doc = QJsonDocument::fromJson(jf.readAll());
    jf.close();
    if (!doc.isObject()) {
        QFile::remove(journalPath);
        return false;
    }
    const auto root = doc.object();
    const QString runtimeDir = root.value("runtimeDir").toString();
    const QString stagingDir = root.value("stagingDir").toString();

    // 1. Remove any newly created files recorded in journal
    for (const auto& v : root.value("createdFiles").toArray()) {
        const QString f = v.toString();
        if (!f.isEmpty() && !runtimeDir.isEmpty() && DataPaths::isPathStrictlyInside(runtimeDir, f)) {
            QFile::remove(f);
        }
    }
    // 2. Restore any backed-up or renamed files
    for (const auto& v : root.value("backups").toArray()) {
        const auto bo = v.toObject();
        const QString orig = bo.value("originalPath").toString();
        const QString bak = bo.value("backupPath").toString();
        if (!orig.isEmpty() && !bak.isEmpty() && QFileInfo::exists(bak)
            && !runtimeDir.isEmpty() && DataPaths::isPathStrictlyInside(runtimeDir, orig)) {
            QDir().mkpath(QFileInfo(orig).absolutePath());
            QFile::remove(orig);
            QFile::rename(bak, orig);
        }
    }
    // 3. Clean staging dir & journal
    if (!stagingDir.isEmpty() && QDir(stagingDir).exists()) {
        QDir(stagingDir).removeRecursively();
    }
    QFile::remove(journalPath);
    if (messagesOut) {
        messagesOut->push_back(QString("Rolled back interrupted server content transaction (%1).")
                                   .arg(QFileInfo(journalPath).fileName()));
    }
    return true;
}

bool verifyArchiveIntegrity(const QString& jarPath, QString* errOut = nullptr) {
    const QFileInfo fi(jarPath);
    if (!fi.exists() || !fi.isFile() || fi.size() < 22) {
        if (errOut) *errOut = "Downloaded or copied mod file is missing or truncated: " + fi.fileName();
        return false;
    }
    QVector<ZipEntryInfo> entries;
    return ContentArchiveReader::inspectZipEntries(jarPath, &entries, 50000, 512LL * 1024 * 1024, errOut);
}

} // namespace

ServerCompatibilityService::ServerCompatibilityService(const DataPaths* paths,
                                                       ContentBrowserManager* browserManager,
                                                       InstalledContentService* contentService,
                                                       ServerProcessManager* processManager,
                                                       QObject* parent)
    : QObject(parent),
      m_paths(paths),
      m_browser(browserManager),
      m_contentService(contentService),
      m_processManager(processManager) {}

// ================= 1. Environment-Aware Server Install Plan (§§9-13) =================

ServerInstallPlan ServerCompatibilityService::buildServerInstallPlan(
    const ProfileClassificationReport& classification,
    const QString& sourceProfileId,
    const QString& sourceProfileName,
    const QString& sourceProfileGameDir,
    const QHash<QString, bool>& manualIncludeOverrides,
    const QStringList& selectedConfigRelPaths,
    const QVector<ContentPinRecord>& pins,
    const MissingDependencyPlan* resolvedDeps) {
    ServerInstallPlan plan;
    plan.target = classification.target;
    plan.sourceProfileId = sourceProfileId;
    plan.sourceProfileName = sourceProfileName;
    plan.sourceProfileGameDir = sourceProfileGameDir;

    // Index confirmed client-only mod IDs from the source profile so we can detect
    // when an included mod requires a confirmed client-only dependency (§11)!
    QSet<QString> confirmedClientOnlyIds;
    QHash<QString, QString> disabledSourceByModId; // lower modId -> relativePath (when server-compatible)
    for (const auto& r : classification.results) {
        const QString lowId = canonicalModId(r.item.modId);
        if (r.classification == ServerModClassification::ConfirmedClientOnly && !lowId.isEmpty()) {
            confirmedClientOnlyIds.insert(lowId);
            for (const QString& a : r.item.envMeta.providedAliasIds) confirmedClientOnlyIds.insert(a);
        }
        if (!r.item.enabled && isServerCompatibleClassification(r.classification) && !lowId.isEmpty()) {
            disabledSourceByModId.insert(lowId, r.item.relativePath);
        }
    }

    // Pass 1: Determine inclusion & action per source mod (default policy + explicit manual overrides)
    QVector<InstalledContentItem> plannedServerMods;
    QSet<QString> includedFileNamesLower;
    QHash<QString, QString> includedPrimaryByModId;

    for (const auto& r : classification.results) {
        ServerModPlanEntry e;
        e.classified = r;
        const bool hasOverride = manualIncludeOverrides.contains(r.item.relativePath);
        const bool overrideVal = manualIncludeOverrides.value(r.item.relativePath, false);

        if (hasOverride) {
            e.manualOverride = true;
            e.included = overrideVal;
            e.action = overrideVal ? ServerModPlannedAction::ManualInclude : ServerModPlannedAction::ManualExclude;
            if (overrideVal) {
                if (r.classification == ServerModClassification::ConfirmedClientOnly) {
                    e.overrideWarning = QString("WARNING: '%1' is confirmed client-only and will likely crash a dedicated server.")
                                            .arg(r.item.displayName);
                    plan.manualOverrideWarnings << e.overrideWarning;
                } else if (r.classification == ServerModClassification::Incompatible) {
                    e.overrideWarning = QString("WARNING: '%1' is incompatible with %2 %3: %4")
                                            .arg(r.item.displayName, loaderName(classification.target.loader),
                                                 classification.target.mcVersion, r.summaryReason);
                    plan.manualOverrideWarnings << e.overrideWarning;
                } else if (r.classification == ServerModClassification::Conflicting) {
                    e.overrideWarning = QString("WARNING: '%1' has unresolved conflict(s): %2")
                                            .arg(r.item.displayName, r.summaryReason);
                    plan.manualOverrideWarnings << e.overrideWarning;
                    plan.blockingConflicts << e.overrideWarning;
                } else if (r.classification == ServerModClassification::UnknownEnvironment) {
                    e.overrideWarning = QString("Manual review override: '%1' has unknown server compatibility.")
                                            .arg(r.item.displayName);
                    plan.manualOverrideWarnings << e.overrideWarning;
                }
            }
        } else {
            // Default policy (§9)
            if (!r.item.enabled) {
                e.included = false;
                e.action = ServerModPlannedAction::ExcludeDisabled;
            } else if (r.classification == ServerModClassification::ConfirmedClientOnly) {
                e.included = false;
                e.action = ServerModPlannedAction::ExcludeClientOnly;
                plan.excludedClientOnlyNames << (r.item.displayName.isEmpty() ? r.item.fileName : r.item.displayName);
            } else if (r.classification == ServerModClassification::Incompatible) {
                e.included = false;
                e.action = ServerModPlannedAction::ExcludeIncompatible;
            } else if (r.classification == ServerModClassification::Conflicting) {
                e.included = false;
                e.action = ServerModPlannedAction::ExcludeConflict;
            } else if (r.classification == ServerModClassification::UnknownEnvironment) {
                e.included = false;
                e.action = ServerModPlannedAction::ReviewUnknown;
            } else {
                e.included = true;
                e.action = ServerModPlannedAction::CopyFromClient;
            }
        }

        if (e.included) {
            // Prevent duplicate mod JARs or duplicate primary mod IDs in planned server (§10)
            const QString lowId = canonicalModId(r.item.modId);
            if (!lowId.isEmpty() && includedPrimaryByModId.contains(lowId)) {
                const QString msg = QString("Duplicate mod ID '%1' selected for server (%2 and %3).")
                                        .arg(lowId, includedPrimaryByModId.value(lowId), r.item.fileName);
                plan.blockingConflicts << msg;
                e.depStatus = ServerModDepStatus::ConflictBlocked;
                e.depDetail = msg;
            } else if (!lowId.isEmpty()) {
                includedPrimaryByModId.insert(lowId, r.item.fileName);
            }

            // Copy item as enabled in destination server snapshot for dependency re-evaluation
            InstalledContentItem srvMod = r.item;
            srvMod.enabled = true;
            plannedServerMods.push_back(srvMod);
            includedFileNamesLower.insert(r.item.fileName.toLower());

            ServerPlannedFileCopy fc;
            fc.relativePath = r.item.relativePath;
            fc.sourceAbsolute = r.item.absolutePath;
            fc.displayName = r.item.displayName.isEmpty() ? r.item.fileName : r.item.displayName;
            fc.sizeBytes = r.item.fileSizeBytes;
            fc.isConfig = false;
            fc.enableDisabledJar = !r.item.enabled;
            plan.filesToCopy.push_back(fc);
            plan.estimatedCopyBytes += qMax<qint64>(0, fc.sizeBytes);
        }

        plan.entries.push_back(std::move(e));
    }

    // Pass 2: Re-evaluate dependency satisfaction strictly against plannedServerMods (§10)!
    // Build synthetic server GameProfile for MissingDependencyService reuse.
    GameProfile synthSrv;
    synthSrv.id = "planned-server";
    synthSrv.name = "Planned Dedicated Server";
    synthSrv.mcVersion = classification.target.mcVersion;
    synthSrv.loader = classification.target.loader;
    synthSrv.loaderVersion = classification.target.loaderVersion;
    synthSrv.gameDir = sourceProfileGameDir;

    // Also strip client-only-side declared dependencies before evaluating server requirements!
    ProfileContentSnapshot plannedSnap;
    plannedSnap.loaded = true;
    for (auto m : plannedServerMods) {
        QVector<DeclaredDependency> srvDeps;
        for (const auto& d : m.dependencies) {
            if (!d.required) continue; // Optional dependencies never required on server (§10)
            if (d.side == ModSide::Client) continue; // Dependency only declared for physical client side
            srvDeps.push_back(d);
        }
        m.dependencies = srvDeps;
        plannedSnap.mods.push_back(std::move(m));
    }

    // Include disabled compatible source mods in snapshot (as disabled) so MissingDependencyService can
    // offer EnableDisabledDependency instead of re-downloading!
    for (const auto& r : classification.results) {
        if (!r.item.enabled && isServerCompatibleClassification(r.classification)
            && !includedFileNamesLower.contains(r.item.fileName.toLower())) {
            plannedSnap.mods.push_back(r.item);
        }
    }

    const auto missAnalysis = MissingDependencyService::analyzeProfileMissingDependencies(
        synthSrv, plannedSnap, pins);

    // Map missing dep requirements back to individual plan entries & detect client-only dep blocks (§11)
    QHash<QString, QStringList> missingIdsByRelPath;
    QHash<QString, QStringList> disabledIdsByRelPath;
    QHash<QString, QStringList> blockedClientDepByRelPath;

    for (const auto& req : missAnalysis.requirements) {
        if (confirmedClientOnlyIds.contains(req.depModId)) {
            const QString msg = QString("Blocking dependency conflict: %1 requires '%2', which is confirmed client-only and cannot run on a dedicated server.")
                                    .arg(req.requiredByDisplayNames.join(", "), req.originalDepModId);
            plan.blockingConflicts << msg;
            for (const QString& rel : req.requiredByRelPaths) {
                blockedClientDepByRelPath[rel] << req.originalDepModId;
            }
            continue;
        }
        if (req.status == MissingDepStatus::DisabledInstalled) {
            DisabledLocalEnableAction act;
            act.depModId = req.depModId;
            act.relativePath = req.existingRelativePath;
            act.displayName = req.existingDisplayName;
            act.version = req.existingVersion;
            act.requiredByMods = req.requiredByDisplayNames;
            act.requiredRanges = req.requiredRanges;
            act.selected = true;
            plan.disabledToEnable.push_back(act);
            for (const QString& rel : req.requiredByRelPaths) {
                disabledIdsByRelPath[rel] << req.originalDepModId;
            }
        } else {
            for (const QString& rel : req.requiredByRelPaths) {
                missingIdsByRelPath[rel] << req.originalDepModId;
            }
        }
    }

    // Incorporate resolved provider downloads & conflicts if caller ran MissingDependencyCoordinator
    QSet<QString> resolvedDepIds;
    if (resolvedDeps && resolvedDeps->completed) {
        for (const auto& act : resolvedDeps->solverResult.actions) {
            if (act.kind == PlannedActionKind::InstallRequiredDependency
                || act.kind == PlannedActionKind::InstallMain
                || act.kind == PlannedActionKind::UpdateExisting) {
                // Skip if a file with the exact same name is already being copied
                if (!includedFileNamesLower.contains(act.selectedFile.fileName.toLower())) {
                    plan.modsToDownload.push_back(act);
                    if (act.selectedFile.sizeBytes > 0) {
                        plan.estimatedDownloadBytes += act.selectedFile.sizeBytes;
                    }
                    resolvedDepIds.insert(act.project.slug.toLower());
                    resolvedDepIds.insert(act.project.name.toLower());
                }
            }
        }
        for (const auto& c : resolvedDeps->solverResult.conflicts) {
            plan.blockingConflicts << QString("Dependency conflict (%1 — %2): %3")
                                          .arg(dependencyConflictKindName(c.kind), c.displayName, c.explanation);
        }
        plan.unresolvedDependencies = resolvedDeps->unresolved;
        plan.warnings << resolvedDeps->warnings;
    } else {
        // Record unresolved placeholders for UI awareness before online resolution runs
        for (const auto& req : missAnalysis.requirements) {
            if (req.status != MissingDepStatus::DisabledInstalled && !confirmedClientOnlyIds.contains(req.depModId)) {
                UnresolvedMissingDependency u;
                u.depModId = req.originalDepModId;
                u.requiredRanges = req.requiredRanges;
                u.requiredByMods = req.requiredByDisplayNames;
                u.reason = "Pending online dependency resolution (click 'Resolve Missing Dependencies').";
                plan.unresolvedDependencies.push_back(u);
            }
        }
    }

    // Annotate each entry's final dependency status
    for (auto& e : plan.entries) {
        if (!e.included) {
            e.depStatus = ServerModDepStatus::NotApplicableExcluded;
            e.depDetail.clear();
            continue;
        }
        const QString rel = e.classified.item.relativePath;
        if (e.depStatus == ServerModDepStatus::ConflictBlocked) continue;
        if (blockedClientDepByRelPath.contains(rel)) {
            e.depStatus = ServerModDepStatus::BlockedByClientOnlyDep;
            e.missingDepModIds = blockedClientDepByRelPath.value(rel);
            e.depDetail = "Requires client-only mod(s): " + e.missingDepModIds.join(", ");
        } else if (missingIdsByRelPath.contains(rel)) {
            e.depStatus = ServerModDepStatus::MissingRequiredDeps;
            e.missingDepModIds = missingIdsByRelPath.value(rel);
            e.depDetail = "Missing required server dep(s): " + e.missingDepModIds.join(", ");
        } else if (disabledIdsByRelPath.contains(rel)) {
            e.depStatus = ServerModDepStatus::DisabledDepAvailable;
            e.missingDepModIds = disabledIdsByRelPath.value(rel);
            e.depDetail = "Required dep(s) disabled in source profile: " + e.missingDepModIds.join(", ");
        } else {
            e.depStatus = ServerModDepStatus::Satisfied;
            e.depDetail = "All required server dependencies satisfied";
        }
    }

    // Pass 3: Selected config files (strict allowlist under config/, never client credentials/options.txt, §17)
    for (const QString& rel : selectedConfigRelPaths) {
        if (!DataPaths::isSafeRelativePath(rel) || !rel.startsWith("config/")) continue;
        const QString abs = QDir::cleanPath(sourceProfileGameDir + "/" + rel);
        const QFileInfo fi(abs);
        if (!fi.exists() || !fi.isFile() || fi.isSymLink()) continue;
        ServerPlannedFileCopy fc;
        fc.relativePath = rel;
        fc.sourceAbsolute = abs;
        fc.displayName = rel;
        fc.sizeBytes = fi.size();
        fc.isConfig = true;
        plan.filesToCopy.push_back(fc);
        plan.estimatedCopyBytes += fi.size();
    }

    plan.estimatedTotalStorageBytes = plan.estimatedCopyBytes + plan.estimatedDownloadBytes;
    return plan;
}

QStringList ServerCompatibilityService::recommendConfigFilesForIncludedMods(
    const QString& sourceProfileGameDir,
    const QVector<ServerModPlanEntry>& entries) {
    const QStringList allSafe = ServerConfigService::listCopyableProfileConfigs(sourceProfileGameDir);
    if (allSafe.isEmpty()) return {};

    QSet<QString> includedTokens;
    QSet<QString> excludedClientOnlyTokens;
    for (const auto& e : entries) {
        const QString id = canonicalModId(e.classified.item.modId);
        if (id.isEmpty()) continue;
        if (e.included) {
            includedTokens.insert(id);
            for (const QString& a : e.classified.item.envMeta.providedAliasIds) includedTokens.insert(a);
        } else if (e.classified.classification == ServerModClassification::ConfirmedClientOnly) {
            excludedClientOnlyTokens.insert(id);
        }
    }

    QStringList recommended;
    for (const QString& rel : allSafe) {
        const QString lowRel = rel.toLower();
        // Never select configs explicitly marked client-only or matching an excluded client-only mod ID
        if (lowRel.contains("-client.") || lowRel.contains("_client.") || lowRel.contains("/client/")) continue;
        bool matchesExcluded = false;
        for (const QString& ex : excludedClientOnlyTokens) {
            if (ex.size() >= 3 && lowRel.contains(ex)) { matchesExcluded = true; break; }
        }
        if (matchesExcluded) continue;

        // Prefer configs confidently matching an included mod ID
        for (const QString& inc : includedTokens) {
            if (inc.size() >= 3 && lowRel.contains(inc)) {
                recommended << rel;
                break;
            }
        }
    }
    recommended.sort(Qt::CaseInsensitive);
    return recommended;
}

// ================= 2. Existing Dedicated Server Audit & Repair Plan (§14) =================

ExistingServerAuditReport ServerCompatibilityService::analyzeExistingServer(
    const DedicatedServerRecord& server,
    const ProfileClassificationReport& serverClassification,
    bool isServerLockedRunning,
    const MissingDependencyPlan* resolvedDeps) {
    ExistingServerAuditReport rep;
    rep.serverId = server.id;
    rep.serverName = server.name;
    rep.classificationReport = serverClassification;
    rep.serverLockedRunning = isServerLockedRunning;

    ProfileContentSnapshot snap;
    snap.loaded = true;
    for (const auto& r : serverClassification.results) {
        InstalledContentItem m = r.item;
        // Strip client-only declared dependencies when auditing a dedicated server
        QVector<DeclaredDependency> srvDeps;
        for (const auto& d : m.dependencies) {
            if (d.side != ModSide::Client) srvDeps.push_back(d);
        }
        m.dependencies = srvDeps;
        snap.mods.push_back(std::move(m));
    }

    rep.missingDepAnalysis = MissingDependencyService::analyzeProfileMissingDependencies(
        ServerConfigService::makeSyntheticServerProfile(server), snap);

    // Propose disabling confirmed client-only mods accidentally installed on the server (never auto-applied!)
    QSet<QString> seenDupIds;
    for (const auto& r : serverClassification.results) {
        if (!r.item.enabled) continue;
        if (r.classification == ServerModClassification::ConfirmedClientOnly) {
            ServerRepairAction act;
            act.kind = ServerRepairActionKind::DisableClientOnlyMod;
            act.relativePath = r.item.relativePath;
            act.displayName = r.item.displayName;
            act.reason = r.summaryReason;
            act.selectedByDefault = true;
            rep.proposedRepairs.push_back(act);
            rep.issuesSummary << QString("Client-only mod enabled on server: %1 (%2)").arg(r.item.displayName, r.summaryReason);
        } else if (r.classification == ServerModClassification::Incompatible) {
            rep.issuesSummary << QString("Incompatible mod on server: %1 — %2").arg(r.item.displayName, r.summaryReason);
        } else if (r.classification == ServerModClassification::Conflicting) {
            rep.issuesSummary << QString("Conflicting mod on server: %1 — %2").arg(r.item.displayName, r.summaryReason);
            const QString lowId = canonicalModId(r.item.modId);
            if (!lowId.isEmpty() && r.conflictingWithModIds.contains(lowId)) {
                if (seenDupIds.contains(lowId)) {
                    ServerRepairAction act;
                    act.kind = ServerRepairActionKind::RemoveDuplicateMod;
                    act.relativePath = r.item.relativePath;
                    act.displayName = r.item.displayName + " (" + r.item.fileName + ")";
                    act.reason = QString("Duplicate mod ID '%1' — disable duplicate copy.").arg(lowId);
                    act.selectedByDefault = false; // Require explicit user review on which copy to disable
                    rep.proposedRepairs.push_back(act);
                } else {
                    seenDupIds.insert(lowId);
                }
            }
        }
    }

    // Propose enabling disabled required dependencies
    for (const auto& req : rep.missingDepAnalysis.requirements) {
        if (req.status == MissingDepStatus::DisabledInstalled) {
            ServerRepairAction act;
            act.kind = ServerRepairActionKind::EnableDisabledDependency;
            act.relativePath = req.existingRelativePath;
            act.displayName = req.existingDisplayName;
            act.reason = QString("Required by %1 (%2). Currently disabled on server.")
                             .arg(req.requiredByDisplayNames.join(", "), req.requiredRanges.join(", "));
            act.selectedByDefault = true;
            rep.proposedRepairs.push_back(act);
            rep.issuesSummary << QString("Disabled required dependency: %1 (needed by %2)")
                                     .arg(req.existingDisplayName, req.requiredByDisplayNames.join(", "));
        } else {
            rep.issuesSummary << QString("Missing required server dependency: %1 (needed by %2)")
                                     .arg(req.originalDepModId, req.requiredByDisplayNames.join(", "));
        }
    }

    if (resolvedDeps && resolvedDeps->completed) {
        for (const auto& dl : resolvedDeps->solverResult.actions) {
            if (dl.kind == PlannedActionKind::InstallRequiredDependency
                || dl.kind == PlannedActionKind::UpdateExisting) {
                ServerRepairAction act;
                act.kind = ServerRepairActionKind::DownloadMissingDependency;
                act.displayName = dl.project.name + " (" + dl.selectedVersion.versionNumber + ")";
                act.reason = dl.reason.isEmpty() ? "Resolved required server dependency" : dl.reason;
                act.selectedByDefault = true;
                act.downloadAction = dl;
                rep.proposedRepairs.push_back(act);
            }
        }
        rep.unresolvedDeps = resolvedDeps->unresolved;
    }

    return rep;
}

// ================= 3. Advisory Client-to-Server Connection Compatibility (§15) =================

ClientServerCompatReport ServerCompatibilityService::analyzeClientServerCompatibility(
    const GameProfile& clientProfile,
    const ProfileClassificationReport& clientClassification,
    const DedicatedServerRecord& server,
    const ProfileClassificationReport& serverClassification) {
    ClientServerCompatReport rep;
    rep.clientProfileId = clientProfile.id;
    rep.clientProfileName = clientProfile.name;
    rep.serverId = server.id;
    rep.serverName = server.name;
    rep.mcVersionMatches = (clientProfile.mcVersion.trimmed() == server.mcVersion.trimmed());
    rep.loaderMatches = (clientProfile.loader == server.loader)
                        || (server.loader == LoaderType::Vanilla && clientProfile.loader == LoaderType::Vanilla);
    rep.advisoryDisclaimer = "Diagnostic & advisory only: static metadata analysis cannot guarantee network protocol "
                             "compatibility or modpack server handshake rules.";

    if (!rep.mcVersionMatches) {
        rep.warnings << QString("Minecraft version mismatch: client is %1, server is %2.")
                            .arg(clientProfile.mcVersion, server.mcVersion);
    }
    if (!rep.loaderMatches) {
        rep.warnings << QString("Mod loader mismatch: client uses %1, server uses %2.")
                            .arg(loaderName(clientProfile.loader), loaderName(server.loader));
    }

    QHash<QString, ClassifiedModResult> clientById;
    QHash<QString, ClassifiedModResult> serverById;
    QSet<QString> allIds;

    for (const auto& r : clientClassification.results) {
        if (!r.item.enabled) continue;
        const QString id = canonicalModId(r.item.modId.isEmpty() ? r.item.fileName : r.item.modId);
        clientById.insert(id, r);
        allIds.insert(id);
    }
    for (const auto& r : serverClassification.results) {
        if (!r.item.enabled) continue;
        const QString id = canonicalModId(r.item.modId.isEmpty() ? r.item.fileName : r.item.modId);
        serverById.insert(id, r);
        allIds.insert(id);
    }

    int missingOnClient = 0;
    int versionDiffs = 0;
    int unknownNet = 0;

    QStringList sortedIds = allIds.values();
    sortedIds.sort(Qt::CaseInsensitive);
    for (const QString& id : sortedIds) {
        const bool onClient = clientById.contains(id);
        const bool onServer = serverById.contains(id);
        ClientServerModComparison cmp;
        cmp.modId = id;

        if (onClient && onServer) {
            const auto& cr = clientById.value(id);
            const auto& sr = serverById.value(id);
            cmp.displayName = sr.item.displayName;
            cmp.clientVersion = cr.item.version;
            cmp.serverVersion = sr.item.version;
            if (cr.item.version.trimmed() == sr.item.version.trimmed()) {
                cmp.relation = ClientServerModRelation::CommonMatching;
                cmp.detail = "Installed on both client and server with matching version.";
            } else {
                cmp.relation = ClientServerModRelation::CommonVersionDifference;
                cmp.detail = QString("Version difference: client=%1 vs server=%2 (may still connect if network-compatible).")
                                 .arg(cr.item.version, sr.item.version);
                ++versionDiffs;
            }
        } else if (onClient && !onServer) {
            const auto& cr = clientById.value(id);
            cmp.displayName = cr.item.displayName;
            cmp.clientVersion = cr.item.version;
            if (cr.classification == ServerModClassification::ConfirmedClientOnly) {
                cmp.relation = ClientServerModRelation::ClientOnlyOnClientOk;
                cmp.detail = "Confirmed client-only mod; does not need to be installed on the server.";
            } else if (cr.classification == ServerModClassification::ServerCompatibleClientOptional) {
                cmp.relation = ClientServerModRelation::ClientOnlyOnClientOk;
                cmp.detail = "Optional on both sides; typically does not prevent connecting when absent from server.";
            } else if (cr.classification == ServerModClassification::ClientAndServerCompatible) {
                cmp.relation = ClientServerModRelation::MissingOnServer;
                cmp.detail = "Client & server mod installed on client but not on server (may disable mod features or block join if required by client).";
            } else {
                cmp.relation = ClientServerModRelation::UnknownNetworkCompatibility;
                cmp.detail = "Present on client only with unknown network/environment compatibility.";
                ++unknownNet;
            }
        } else if (!onClient && onServer) {
            const auto& sr = serverById.value(id);
            cmp.displayName = sr.item.displayName;
            cmp.serverVersion = sr.item.version;
            if (sr.classification == ServerModClassification::ConfirmedServerOnly
                || sr.classification == ServerModClassification::ServerCompatibleClientOptional) {
                cmp.relation = ClientServerModRelation::ServerOnlyOnServerOk;
                cmp.detail = "Server-side or client-optional mod; does not need installation on the client.";
            } else if (sr.classification == ServerModClassification::ClientAndServerCompatible) {
                cmp.relation = ClientServerModRelation::MissingOnClient;
                cmp.detail = "Server requires/uses this common mod, which is missing from the selected client profile.";
                ++missingOnClient;
            } else {
                cmp.relation = ClientServerModRelation::UnknownNetworkCompatibility;
                cmp.detail = "Present on server only with unknown client requirement.";
                ++unknownNet;
            }
        }
        rep.comparisons.push_back(std::move(cmp));
    }

    if (!rep.mcVersionMatches || !rep.loaderMatches) {
        rep.overallSummary = "Version or loader mismatch detected — client will likely fail to connect.";
    } else if (missingOnClient > 0) {
        rep.overallSummary = QString("%1 required common server mod(s) are missing from the client profile.").arg(missingOnClient);
    } else if (versionDiffs > 0 || unknownNet > 0) {
        rep.overallSummary = QString("No mandatory client mismatches found (%1 version difference(s), %2 unknown network compatibility).")
                                 .arg(versionDiffs).arg(unknownNet);
    } else {
        rep.overallSummary = "Client and server mod sets appear compatible based on available metadata.";
    }
    return rep;
}

// ================= 4. Dedicated Server Startup Failure Diagnostics (§16) =================

ServerStartupDiagnostic ServerCompatibilityService::analyzeStartupFailure(
    const DedicatedServerRecord& server,
    const QVector<ServerConsoleLine>& consoleLines,
    const QVector<InstalledContentItem>& installedServerMods) {
    ServerStartupDiagnostic diag;
    if (consoleLines.isEmpty()) return diag;

    QString fullText;
    for (const auto& l : consoleLines) fullText += l.text + "\n";

    auto collectMatching = [&](const QRegularExpression& rx) {
        for (const auto& l : consoleLines) {
            if (rx.match(l.text).hasMatch() && diag.matchingLogLines.size() < 8) {
                diag.matchingLogLines << l.text;
            }
        }
    };

    auto matchInstalledModIdsInText = [&](const QString& snippet) {
        for (const auto& m : installedServerMods) {
            const QString id = canonicalModId(m.modId);
            if (id.size() >= 3 && snippet.contains(id, Qt::CaseInsensitive)
                && !diag.implicatedModIds.contains(id)) {
                diag.implicatedModIds << id;
            }
        }
    };

    // 1. Port conflict
    static const QRegularExpression rxPort(R"(FAILED TO BIND TO PORT|Address already in use|Perhaps a server is already running on that port)", QRegularExpression::CaseInsensitiveOption);
    if (rxPort.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::PortConflict;
        diag.title = QString("Port %1 is already in use").arg(server.port);
        diag.explanation = QString("Another process is already bound to %1:%2. Stop the other server or choose a different port in Configuration.")
                               .arg(server.bindAddress).arg(server.port);
        collectMatching(rxPort);
        diag.suggestedActionLabel = "Open Configuration";
        diag.suggestedTabIndex = 1;
        return diag;
    }

    // 2. Java version mismatch
    static const QRegularExpression rxJava(R"(UnsupportedClassVersionError|compiled by a more recent version of the Java Runtime|class file version \d+)", QRegularExpression::CaseInsensitiveOption);
    if (rxJava.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::JavaVersionMismatch;
        diag.title = "Incompatible Java Runtime Version";
        diag.explanation = QString("The selected Java runtime cannot load Minecraft %1 (%2) server bytecode. Select a compatible Java runtime in Java & Memory.")
                               .arg(server.mcVersion, loaderName(server.loader));
        collectMatching(rxJava);
        diag.suggestedActionLabel = "Open Java & Memory";
        diag.suggestedTabIndex = 2;
        return diag;
    }

    // 3. OutOfMemoryError
    static const QRegularExpression rxOom(R"(java\.lang\.OutOfMemoryError|GC overhead limit exceeded|Could not reserve enough space for)", QRegularExpression::CaseInsensitiveOption);
    if (rxOom.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::InsufficientMemory;
        diag.title = "Dedicated Server Ran Out of Memory";
        diag.explanation = QString("The server exceeded its %1 MiB maximum heap allocation. Increase Max RAM in Java & Memory (keeping headroom for the OS and client).")
                               .arg(server.maxRamMb);
        collectMatching(rxOom);
        diag.suggestedActionLabel = "Open Java & Memory";
        diag.suggestedTabIndex = 2;
        return diag;
    }

    // 4. Client-only class / Dist.CLIENT loaded on dedicated server
    static const QRegularExpression rxClientOnly(
        R"(Cannot load class [^\s]+ in environment type SERVER|ClassNotFoundException:\s*net\.minecraft\.client\.|NoClassDefFoundError:\s*net/minecraft/client/|Invalid distribution:\s*DEDICATED_SERVER|Attempted to load class [^\s]+ for invalid dist DEDICATED_SERVER)",
        QRegularExpression::CaseInsensitiveOption);
    if (rxClientOnly.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::ClientOnlyClassOnServer;
        diag.title = "Client-Only Mod Crashed Dedicated Server";
        collectMatching(rxClientOnly);
        matchInstalledModIdsInText(diag.matchingLogLines.join("\n") + "\n" + fullText.right(4000));
        diag.explanation = "A mod attempted to load Minecraft client-only rendering/GUI classes on a dedicated server. "
                           "Run 'Analyze Server Compatibility' in the Mods tab to identify and disable client-only mods.";
        if (!diag.implicatedModIds.isEmpty()) {
            diag.explanation += " Possibly related mod(s): " + diag.implicatedModIds.join(", ") + ".";
        }
        diag.suggestedActionLabel = "Analyze Server Compatibility";
        diag.suggestedTabIndex = 4;
        return diag;
    }

    // 5. Duplicate mod IDs
    static const QRegularExpression rxDup(R"(Duplicate mods found|Found duplicate mods|Mod ID ['"]?([a-z0-9_\-]+)['"]? is already loaded)", QRegularExpression::CaseInsensitiveOption);
    if (rxDup.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::DuplicateModId;
        diag.title = "Duplicate Mod IDs Detected on Server";
        collectMatching(rxDup);
        matchInstalledModIdsInText(fullText.right(4000));
        diag.explanation = "Multiple JARs in the server's mods/ folder provide the same mod ID. Run 'Analyze Server Compatibility' to review duplicates.";
        diag.suggestedActionLabel = "Analyze Server Compatibility";
        diag.suggestedTabIndex = 4;
        return diag;
    }

    // 6. Missing dependencies (Fabric / Forge / NeoForge)
    static const QRegularExpression rxMissDep(
        R"(Could not find required mod|Install ([a-z0-9_\-]+)|Mod ([a-z0-9_\-]+) requires ([a-z0-9_\-]+)|Missing or unsupported mandatory dependencies)",
        QRegularExpression::CaseInsensitiveOption);
    if (rxMissDep.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::MissingDependency;
        diag.title = "Missing Required Server Dependency";
        collectMatching(rxMissDep);
        static const QRegularExpression rxModQuotes(R"((?:Install|requires)\s+['"]?([a-z0-9_\-]+)['"]?)", QRegularExpression::CaseInsensitiveOption);
        auto it = rxModQuotes.globalMatch(fullText);
        while (it.hasNext()) {
            const QString id = it.next().captured(1).toLower();
            if (!id.isEmpty() && id != "minecraft" && id != "java" && !diag.implicatedModIds.contains(id)) {
                diag.implicatedModIds << id;
            }
        }
        diag.explanation = "One or more server mods require dependencies that are missing or disabled in the server's mods/ folder.";
        if (!diag.implicatedModIds.isEmpty()) {
            diag.explanation += " Mentioned mod ID(s): " + diag.implicatedModIds.join(", ") + ".";
        }
        diag.suggestedActionLabel = "Install Missing Dependencies";
        diag.suggestedTabIndex = 4;
        return diag;
    }

    // 7. Unsupported Minecraft or Loader version
    static const QRegularExpression rxVerMis(
        R"(Incompatible mod set|requires version .+ of ['"]?(?:minecraft|fabricloader|forge|neoforge)['"]?|Mod .+ requires (?:minecraft|forge|neoforge))",
        QRegularExpression::CaseInsensitiveOption);
    if (rxVerMis.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::UnsupportedMcOrLoaderVersion;
        diag.title = "Unsupported Minecraft or Mod Loader Version";
        collectMatching(rxVerMis);
        matchInstalledModIdsInText(fullText.right(4000));
        diag.explanation = QString("One or more mods are incompatible with Minecraft %1 (%2 %3). Review compatibility in the Mods tab.")
                               .arg(server.mcVersion, loaderName(server.loader), server.loaderVersion);
        diag.suggestedActionLabel = "Analyze Server Compatibility";
        diag.suggestedTabIndex = 4;
        return diag;
    }

    // 8. Mixin failure
    static const QRegularExpression rxMixin(R"(MixinApplyError|InvalidMixinException|MixinTransformerError|Critical injection failure)", QRegularExpression::CaseInsensitiveOption);
    if (rxMixin.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::MixinFailure;
        diag.title = "Mod Mixin Application Failed";
        collectMatching(rxMixin);
        matchInstalledModIdsInText(fullText.right(5000));
        diag.explanation = "A mod mixin failed to apply during dedicated server startup (often caused by a version mismatch, conflicting mod, or client-only mixin).";
        if (!diag.implicatedModIds.isEmpty()) {
            diag.explanation += " Implicated mod(s): " + diag.implicatedModIds.join(", ") + ".";
        }
        diag.suggestedActionLabel = "Analyze Server Compatibility";
        diag.suggestedTabIndex = 4;
        return diag;
    }

    // 9. Invalid configuration
    static const QRegularExpression rxCfg(R"(Failed to load properties from file|UnknownHostException|Cannot assign requested address)", QRegularExpression::CaseInsensitiveOption);
    if (rxCfg.match(fullText).hasMatch()) {
        diag.detected = true;
        diag.category = ServerFailureCategory::InvalidConfiguration;
        diag.title = "Invalid server.properties Configuration";
        collectMatching(rxCfg);
        diag.explanation = "Check server-ip, server-port, and level settings in Configuration.";
        diag.suggestedActionLabel = "Open Configuration";
        diag.suggestedTabIndex = 1;
        return diag;
    }

    return diag;
}

// ================= 5. Journaled Transactional Server Content Execution (§18) =================

ServerTransactionResult ServerCompatibilityService::executeServerInstallPlanSync(
    const DedicatedServerRecord& targetServer,
    const ServerInstallPlan& plan,
    bool offlineMode,
    const std::function<bool()>& isCancelled) {
    ServerTransactionResult res;

    if (m_processManager && m_processManager->isServerLocked(targetServer.id)) {
        res.errorMessage = QString("Cannot modify server '%1' while it is running or installing. Stop the server first.")
                               .arg(targetServer.name);
        return res;
    }
    if (plan.hasBlockingIssues()) {
        res.errorMessage = "Plan contains unresolved blocking conflicts: " + plan.blockingConflicts.join("; ");
        return res;
    }

    const QString runtimeDir = QDir::cleanPath(targetServer.runtimeDir);
    QDir().mkpath(runtimeDir + "/mods");
    QDir().mkpath(runtimeDir + "/config");

    // Disk space verification (§18)
    const QStorageInfo storage(runtimeDir);
    const qint64 needed = plan.estimatedTotalStorageBytes + kServerTxnDiskHeadroomBytes;
    if (storage.isValid() && storage.isReady() && storage.bytesAvailable() < needed) {
        res.errorMessage = QString("Insufficient disk space in %1 (%2 MiB available, %3 MiB required).")
                               .arg(runtimeDir)
                               .arg(storage.bytesAvailable() / (1024 * 1024))
                               .arg(needed / (1024 * 1024));
        return res;
    }

    const QString txnId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString stagingRoot = m_paths ? m_paths->serverStagingDir() : (runtimeDir + "/.hiko-staging");
    const QString stagingDir = stagingRoot + "/txn-" + txnId;
    const QString backupDir = stagingDir + "/backups";
    const QString journalPath = stagingRoot + "/journal-" + txnId + ".json";
    QDir().mkpath(stagingDir + "/mods");
    QDir().mkpath(stagingDir + "/config");
    QDir().mkpath(backupDir);

    QJsonArray createdFilesArr;
    QJsonArray backupsArr;
    auto saveJournal = [&]() {
        QJsonObject j;
        j["txnId"] = txnId;
        j["serverId"] = targetServer.id;
        j["runtimeDir"] = runtimeDir;
        j["stagingDir"] = stagingDir;
        j["createdFiles"] = createdFilesArr;
        j["backups"] = backupsArr;
        j["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        writeJournalAtomic(journalPath, j);
    };
    auto failAndRollback = [&](const QString& errMsg, bool wasCancelled = false) {
        res.ok = false;
        res.cancelled = wasCancelled;
        res.errorMessage = errMsg;
        saveJournal();
        res.rolledBack = rollbackServerJournalFile(journalPath);
        return res;
    };

    saveJournal();

    // Stage 1: Download all required provider dependencies into stagingDir/mods/ with SHA-512/SHA-1 + ZIP verification
    QVector<QPair<QString, QString>> stagedToFinal; // stagedPath -> finalDestPath
    if (!plan.modsToDownload.isEmpty()) {
        if (offlineMode) {
            return failAndRollback("Offline Mode is enabled; cannot download required server dependencies.");
        }
        QVector<DownloadRequest> reqs;
        for (const auto& act : plan.modsToDownload) {
            if (!DataPaths::isSafeSingleFileName(act.selectedFile.fileName) || act.selectedFile.downloadUrl.isEmpty()) {
                return failAndRollback("Unsafe filename or missing download URL for " + act.project.name);
            }
            DownloadRequest dr;
            dr.label = act.project.name;
            dr.url = act.selectedFile.downloadUrl;
            dr.destPath = stagingDir + "/mods/" + act.selectedFile.fileName;
            dr.expectedSha1 = act.selectedFile.sha1;
            dr.expectedSha512 = act.selectedFile.sha512;
            dr.expectedSize = act.selectedFile.sizeBytes;
            reqs.push_back(dr);
            stagedToFinal.push_back({dr.destPath, runtimeDir + "/mods/" + act.selectedFile.fileName});
        }

        DownloadManager dm;
        DownloadBatchResult bres;
        QEventLoop dlLoop;
        QObject::connect(&dm, &DownloadManager::batchFinished, &dlLoop, [&](const DownloadBatchResult& r) {
            bres = r;
            dlLoop.quit();
        });
        QTimer cancelPoll;
        cancelPoll.setInterval(200);
        QObject::connect(&cancelPoll, &QTimer::timeout, &dlLoop, [&]() {
            if (isCancelled && isCancelled()) {
                dm.cancel();
                dlLoop.quit();
            }
        });
        QTimer::singleShot(180000, &dlLoop, [&]() { dm.cancel(); dlLoop.quit(); });
        cancelPoll.start();
        dm.startBatch(reqs, false);
        dlLoop.exec();

        if (isCancelled && isCancelled()) {
            return failAndRollback("Server installation transaction cancelled by user.", true);
        }
        if (!bres.ok) {
            return failAndRollback("Failed downloading server dependency: " + bres.errors.join("; "));
        }
        for (const auto& pair : stagedToFinal) {
            QString zErr;
            if (!verifyArchiveIntegrity(pair.first, &zErr)) {
                return failAndRollback("Corrupt or invalid downloaded mod archive: " + zErr);
            }
        }
    }

    // Stage 2: Deep-copy client files into staging first (ZERO symlinks/hardlinks, strict path allowlist!)
    for (const auto& fc : plan.filesToCopy) {
        if (isCancelled && isCancelled()) {
            return failAndRollback("Server installation transaction cancelled by user.", true);
        }
        const QString allowedTop = fc.isConfig ? QStringLiteral("config") : QStringLiteral("mods");
        if (!DataPaths::isSafeRelativePath(fc.relativePath) || !fc.relativePath.startsWith(allowedTop + "/")) {
            return failAndRollback("Unsafe or disallowed relative path: " + fc.relativePath);
        }
        const QFileInfo sfi(fc.sourceAbsolute);
        if (!sfi.exists() || !sfi.isFile() || sfi.isSymLink()) {
            return failAndRollback("Source file missing or symlink rejected: " + fc.relativePath);
        }
        QString targetRel = fc.relativePath;
        if (!fc.isConfig && fc.enableDisabledJar && targetRel.endsWith(".disabled", Qt::CaseInsensitive)) {
            targetRel.chop(9);
        }
        const QString stagedPath = QDir::cleanPath(stagingDir + "/" + targetRel);
        const QString finalPath = QDir::cleanPath(runtimeDir + "/" + targetRel);
        if (!DataPaths::isPathStrictlyInside(stagingDir, stagedPath)
            || !DataPaths::isPathStrictlyInside(runtimeDir, finalPath)) {
            return failAndRollback("Path traversal rejected: " + targetRel);
        }
        QDir().mkpath(QFileInfo(stagedPath).absolutePath());
        QFile::remove(stagedPath);
        if (!QFile::copy(fc.sourceAbsolute, stagedPath)) {
            return failAndRollback("Failed staging file: " + fc.relativePath);
        }
        if (!fc.isConfig) {
            QString zErr;
            if (!verifyArchiveIntegrity(stagedPath, &zErr)) {
                return failAndRollback("Corrupt mod archive: " + zErr);
            }
        }
        stagedToFinal.push_back({stagedPath, finalPath});
    }

    // Stage 3: Commit staged files atomically into runtimeDir with backup-before-replace journal
    int idx = 0;
    for (const auto& pair : stagedToFinal) {
        if (isCancelled && isCancelled()) {
            return failAndRollback("Cancelled during commit; rolled back cleanly.", true);
        }
        const QString& stagedPath = pair.first;
        const QString& finalPath = pair.second;
        QDir().mkpath(QFileInfo(finalPath).absolutePath());
        if (QFileInfo::exists(finalPath)) {
            const QString bakPath = backupDir + "/" + QString::number(++idx) + "_" + QFileInfo(finalPath).fileName();
            if (!QFile::rename(finalPath, bakPath)) {
                return failAndRollback("Failed backing up existing server file: " + QFileInfo(finalPath).fileName());
            }
            QJsonObject bo;
            bo["originalPath"] = finalPath;
            bo["backupPath"] = bakPath;
            backupsArr.push_back(bo);
        } else {
            createdFilesArr.push_back(finalPath);
        }
        saveJournal();

        if (!QFile::rename(stagedPath, finalPath)) {
            if (!QFile::copy(stagedPath, finalPath)) {
                return failAndRollback("Failed committing staged file into server: " + QFileInfo(finalPath).fileName());
            }
        }
    }

    // Commit succeeded — remove staging & journal cleanly!
    QDir(stagingDir).removeRecursively();
    QFile::remove(journalPath);

    res.ok = true;
    res.copiedFiles = plan.filesToCopy.size();
    res.downloadedFiles = plan.modsToDownload.size();
    res.summary = QString("Committed %1 copied file(s) and %2 downloaded server dependency mod(s).")
                      .arg(res.copiedFiles).arg(res.downloadedFiles);
    return res;
}

// ================= 6. Journaled Transactional Server Repair Execution (§14, §18) =================

ServerTransactionResult ServerCompatibilityService::executeServerRepairPlanSync(
    const DedicatedServerRecord& targetServer,
    const QVector<ServerRepairAction>& confirmedActions,
    bool offlineMode,
    const std::function<bool()>& isCancelled) {
    ServerTransactionResult res;
    if (m_processManager && m_processManager->isServerLocked(targetServer.id)) {
        res.errorMessage = QString("Cannot repair server '%1' while it is running or installing. Stop the server first.")
                               .arg(targetServer.name);
        return res;
    }

    const QString runtimeDir = QDir::cleanPath(targetServer.runtimeDir);
    const QString txnId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString stagingRoot = m_paths ? m_paths->serverStagingDir() : (runtimeDir + "/.hiko-staging");
    const QString stagingDir = stagingRoot + "/repair-" + txnId;
    const QString backupDir = stagingDir + "/backups";
    const QString journalPath = stagingRoot + "/journal-" + txnId + ".json";
    QDir().mkpath(stagingDir + "/mods");
    QDir().mkpath(backupDir);

    QJsonArray createdFilesArr;
    QJsonArray backupsArr;
    auto saveJournal = [&]() {
        QJsonObject j;
        j["txnId"] = txnId;
        j["serverId"] = targetServer.id;
        j["runtimeDir"] = runtimeDir;
        j["stagingDir"] = stagingDir;
        j["createdFiles"] = createdFilesArr;
        j["backups"] = backupsArr;
        j["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        writeJournalAtomic(journalPath, j);
    };
    auto failAndRollback = [&](const QString& errMsg, bool wasCancelled = false) {
        res.ok = false;
        res.cancelled = wasCancelled;
        res.errorMessage = errMsg;
        saveJournal();
        res.rolledBack = rollbackServerJournalFile(journalPath);
        return res;
    };
    saveJournal();

    // 1. Stage downloads first (before mutating any existing server mods!)
    QVector<QPair<QString, QString>> dlCommits;
    QVector<DownloadRequest> reqs;
    for (const auto& act : confirmedActions) {
        if (act.kind != ServerRepairActionKind::DownloadMissingDependency) continue;
        if (offlineMode) return failAndRollback("Offline Mode enabled; cannot download missing dependencies.");
        const auto& f = act.downloadAction.selectedFile;
        if (!DataPaths::isSafeSingleFileName(f.fileName) || f.downloadUrl.isEmpty()) {
            return failAndRollback("Invalid download target for " + act.displayName);
        }
        DownloadRequest dr;
        dr.label = act.displayName;
        dr.url = f.downloadUrl;
        dr.destPath = stagingDir + "/mods/" + f.fileName;
        dr.expectedSha1 = f.sha1;
        dr.expectedSha512 = f.sha512;
        dr.expectedSize = f.sizeBytes;
        reqs.push_back(dr);
        dlCommits.push_back({dr.destPath, runtimeDir + "/mods/" + f.fileName});
    }

    if (!reqs.isEmpty()) {
        DownloadManager dm;
        DownloadBatchResult bres;
        QEventLoop el;
        QObject::connect(&dm, &DownloadManager::batchFinished, &el, [&](const DownloadBatchResult& r) { bres = r; el.quit(); });
        QTimer::singleShot(180000, &el, [&]() { dm.cancel(); el.quit(); });
        dm.startBatch(reqs, false);
        el.exec();
        if (isCancelled && isCancelled()) return failAndRollback("Repair cancelled.", true);
        if (!bres.ok) return failAndRollback("Repair download failed: " + bres.errors.join("; "));
        for (const auto& pair : dlCommits) {
            QString zErr;
            if (!verifyArchiveIntegrity(pair.first, &zErr)) return failAndRollback("Invalid downloaded JAR: " + zErr);
        }
    }

    // 2. Apply reversible disable/enable actions with backup journal
    for (const auto& act : confirmedActions) {
        if (act.kind == ServerRepairActionKind::DisableClientOnlyMod
            || act.kind == ServerRepairActionKind::RemoveDuplicateMod) {
            const QString src = QDir::cleanPath(runtimeDir + "/" + act.relativePath);
            if (!DataPaths::isPathStrictlyInside(runtimeDir, src) || !QFileInfo::exists(src)) continue;
            if (!src.endsWith(".disabled", Qt::CaseInsensitive)) {
                const QString dst = src + ".disabled";
                if (!QFile::rename(src, dst)) {
                    return failAndRollback("Failed disabling mod: " + act.displayName);
                }
                QJsonObject bo;
                bo["originalPath"] = src;
                bo["backupPath"] = dst;
                backupsArr.push_back(bo);
                saveJournal();
                ++res.disabledMods;
            }
        } else if (act.kind == ServerRepairActionKind::EnableDisabledDependency) {
            const QString src = QDir::cleanPath(runtimeDir + "/" + act.relativePath);
            if (!DataPaths::isPathStrictlyInside(runtimeDir, src) || !QFileInfo::exists(src)) continue;
            if (src.endsWith(".disabled", Qt::CaseInsensitive)) {
                const QString dst = src.left(src.size() - 9);
                if (!QFile::rename(src, dst)) {
                    return failAndRollback("Failed enabling dependency: " + act.displayName);
                }
                QJsonObject bo;
                bo["originalPath"] = src;
                bo["backupPath"] = dst;
                backupsArr.push_back(bo);
                saveJournal();
                ++res.enabledMods;
            }
        }
    }

    // 3. Commit staged downloaded dependencies
    for (const auto& pair : dlCommits) {
        QDir().mkpath(QFileInfo(pair.second).absolutePath());
        if (!QFileInfo::exists(pair.second)) createdFilesArr.push_back(pair.second);
        saveJournal();
        if (!QFile::rename(pair.first, pair.second) && !QFile::copy(pair.first, pair.second)) {
            return failAndRollback("Failed committing repaired mod: " + QFileInfo(pair.second).fileName());
        }
        ++res.downloadedFiles;
    }

    QDir(stagingDir).removeRecursively();
    QFile::remove(journalPath);

    res.ok = true;
    res.summary = QString("Server repair complete: %1 disabled, %2 enabled, %3 downloaded.")
                      .arg(res.disabledMods).arg(res.enabledMods).arg(res.downloadedFiles);
    return res;
}

// ================= 7. Startup Crash Recovery (§18) =================

int ServerCompatibilityService::recoverInterruptedServerTransactions(const DataPaths& paths, QStringList* messagesOut) {
    const QDir dir(paths.serverStagingDir());
    if (!dir.exists()) return 0;
    int recovered = 0;
    const auto journals = dir.entryInfoList({"journal-*.json"}, QDir::Files);
    for (const auto& fi : journals) {
        if (rollbackServerJournalFile(fi.absoluteFilePath(), messagesOut)) {
            ++recovered;
        }
    }
    return recovered;
}

} // namespace hiko
