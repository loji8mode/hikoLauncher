#include "ServerModClassifier.h"

#include "ContentMetadataParser.h"
#include "ModrinthProvider.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTimer>

namespace hiko {

namespace {

bool isLoaderCompatibleWithTarget(const QString& detectedLoader, LoaderType targetLoader) {
    const QString det = detectedLoader.trimmed();
    if (det.isEmpty() || det.compare("Library", Qt::CaseInsensitive) == 0) return true;
    const QString targetName = loaderName(targetLoader);
    if (targetLoader == LoaderType::Vanilla) return false;
    // detectedLoader can be dual-loader e.g. "Fabric / Forge" or "Forge / NeoForge"
    const QStringList parts = det.split('/', Qt::SkipEmptyParts);
    for (const QString& p : parts) {
        const QString c = p.trimmed();
        if (c.compare(targetName, Qt::CaseInsensitive) == 0) return true;
        if (targetLoader == LoaderType::Forge && c.compare("Legacy Forge", Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

bool matchesLoaderRange(LoaderType loader, const QString& actualVersion, const QString& rangeExpr) {
    const QString r = rangeExpr.trimmed();
    if (r.isEmpty() || r == "*" || actualVersion.trimmed().isEmpty() || r.contains("${")) return true;
    if (loader == LoaderType::Fabric) {
        return ContentMetadataParser::matchesFabricVersionRange(actualVersion, r);
    }
    return ContentMetadataParser::matchesMavenVersionRange(actualVersion, r);
}

bool matchesMcRange(LoaderType loader, const QString& actualMc, const QString& rangeExpr) {
    const QString r = rangeExpr.trimmed();
    if (r.isEmpty() || r == "*" || actualMc.trimmed().isEmpty() || r.contains("${")) return true;
    if (loader == LoaderType::Fabric) {
        return ContentMetadataParser::matchesFabricVersionRange(actualMc, r);
    }
    return ContentMetadataParser::matchesMavenVersionRange(actualMc, r);
}

bool isConcreteConflictRangeMatch(const QString& actualVer, const QString& rangeExpr, bool isFabric) {
    const QString r = rangeExpr.trimmed();
    if (r.isEmpty() || r == "*") return true;
    if (actualVer.trimmed().isEmpty()) return true; // Conservative when version unknown
    return isFabric ? ContentMetadataParser::matchesFabricVersionRange(actualVer, r)
                    : ContentMetadataParser::matchesMavenVersionRange(actualVer, r);
}

QString computeSha512Hex(const QString& filePath) {
    QFile f(filePath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha512);
    char buf[65536];
    while (!f.atEnd()) {
        const qint64 n = f.read(buf, sizeof(buf));
        if (n < 0) return {};
        if (n > 0) h.addData(QByteArrayView(buf, n));
    }
    return QString::fromLatin1(h.result().toHex());
}

enum class SideClaim {
    None = 0,
    ClientOnly,
    ServerOnly,
    ClientAndServer,
    ServerClientOptional
};

} // namespace

ClassifiedModResult ServerModClassifier::classifyMod(const InstalledContentItem& item,
                                                     const ServerTargetSpec& target,
                                                     const ModProviderEnvInfo& providerInfo,
                                                     bool isEmbeddedEntry) {
    ClassifiedModResult res;
    res.item = item;
    res.providerInfo = providerInfo;

    // 1. Embedded nested dependency
    if (isEmbeddedEntry) {
        res.classification = ServerModClassification::EmbeddedDependency;
        res.confidence = ClassificationConfidence::High;
        res.recommendedInclude = true;
        res.evidence.push_back({"embedded_jar", "embedded_dependency", ModEvidenceStrength::Authoritative,
                                "Provided inside a parent mod JAR via Jar-in-Jar metadata."});
        res.summaryReason = "Embedded dependency bundled inside a parent mod JAR.";
        return res;
    }

    // 2. Structural compatibility checks against target server (loader & Minecraft version)
    if (target.loader == LoaderType::Vanilla) {
        res.classification = ServerModClassification::Incompatible;
        res.confidence = ClassificationConfidence::High;
        res.recommendedInclude = false;
        res.evidence.push_back({"target_server", "vanilla_no_mods", ModEvidenceStrength::Authoritative,
                                "Target server uses Vanilla Minecraft, which does not load mods."});
        res.summaryReason = "Vanilla dedicated servers cannot load mods.";
        return res;
    }

    if (item.hasMetadata && !isLoaderCompatibleWithTarget(item.detectedLoader, target.loader)) {
        res.classification = ServerModClassification::Incompatible;
        res.confidence = ClassificationConfidence::High;
        res.recommendedInclude = false;
        const QString det = QString("Mod targets %1, but destination server uses %2.")
                                .arg(item.detectedLoader, loaderName(target.loader));
        res.evidence.push_back({item.metadataSource, "loader_mismatch", ModEvidenceStrength::Authoritative, det});
        res.summaryReason = det;
        return res;
    }

    if (item.hasMetadata && !item.declaredMcVersionRange.isEmpty() && !target.mcVersion.isEmpty()
        && !matchesMcRange(target.loader, target.mcVersion, item.declaredMcVersionRange)) {
        res.classification = ServerModClassification::Incompatible;
        res.confidence = ClassificationConfidence::High;
        res.recommendedInclude = false;
        const QString det = QString("Declared Minecraft version range '%1' does not match target server %2.")
                                .arg(item.declaredMcVersionRange, target.mcVersion);
        res.evidence.push_back({item.metadataSource, "mc_version_mismatch", ModEvidenceStrength::Authoritative, det});
        res.summaryReason = det;
        return res;
    }

    if (item.hasMetadata && !item.declaredLoaderRange.isEmpty() && !target.loaderVersion.isEmpty()
        && !matchesLoaderRange(target.loader, target.loaderVersion, item.declaredLoaderRange)) {
        res.classification = ServerModClassification::Incompatible;
        res.confidence = ClassificationConfidence::High;
        res.recommendedInclude = false;
        const QString det = QString("Declared %1 range '%2' does not match server loader %3.")
                                .arg(loaderName(target.loader), item.declaredLoaderRange, target.loaderVersion);
        res.evidence.push_back({item.metadataSource, "loader_version_mismatch", ModEvidenceStrength::Authoritative, det});
        res.summaryReason = det;
        return res;
    }

    // Check release-specific provider loader/MC compatibility (§8: project supports server, specific release may not!)
    if (providerInfo.hasReleaseMetadata) {
        const QString targetLoaderName = loaderName(target.loader);
        if (!providerInfo.releaseLoaders.isEmpty()
            && !providerInfo.releaseLoaders.contains(targetLoaderName, Qt::CaseInsensitive)) {
            res.classification = ServerModClassification::Incompatible;
            res.confidence = ClassificationConfidence::High;
            res.recommendedInclude = false;
            const QString det = QString("Verified %1 release (%2) supports [%3], not %4.")
                                    .arg(providerDisplayName(providerInfo.providerId),
                                         providerInfo.versionNumber,
                                         providerInfo.releaseLoaders.join(", "),
                                         targetLoaderName);
            res.evidence.push_back({"provider_release", "release_loader_mismatch", ModEvidenceStrength::Authoritative, det});
            res.summaryReason = det;
            return res;
        }
        if (!providerInfo.releaseMcVersions.isEmpty() && !target.mcVersion.isEmpty()
            && !providerInfo.releaseMcVersions.contains(target.mcVersion, Qt::CaseInsensitive)) {
            res.classification = ServerModClassification::Incompatible;
            res.confidence = ClassificationConfidence::High;
            res.recommendedInclude = false;
            const QString det = QString("Verified %1 release (%2) lists Minecraft [%3], not %4.")
                                    .arg(providerDisplayName(providerInfo.providerId),
                                         providerInfo.versionNumber,
                                         providerInfo.releaseMcVersions.join(", "),
                                         target.mcVersion);
            res.evidence.push_back({"provider_release", "release_mc_mismatch", ModEvidenceStrength::Authoritative, det});
            res.summaryReason = det;
            return res;
        }
    }

    // 3. Collect local JAR environment metadata claims (§§5-6)
    const auto& em = item.envMeta;
    SideClaim localAuthoritative = SideClaim::None;
    bool localHasCommonOrServerProof = false;
    bool localHasServerEntrypointExplicit = false;
    bool localHasOnlyClientHints = false;

    const bool isFabricMeta = (item.metadataSource == "fabric.mod.json");
    const bool isTomlMeta = (item.metadataSource == "META-INF/mods.toml"
                             || item.metadataSource == "META-INF/neoforge.mods.toml");

    if (isFabricMeta) {
        if (em.hasExplicitFabricEnvironment) {
            if (em.fabricEnvironmentRaw == "client") {
                localAuthoritative = SideClaim::ClientOnly;
                res.evidence.push_back({"fabric.mod.json", "environment=client", ModEvidenceStrength::Authoritative,
                                        "fabric.mod.json explicitly restricts environment to 'client'."});
            } else if (em.fabricEnvironmentRaw == "server") {
                localAuthoritative = SideClaim::ServerOnly;
                res.evidence.push_back({"fabric.mod.json", "environment=server", ModEvidenceStrength::Authoritative,
                                        "fabric.mod.json explicitly restricts environment to 'server'."});
            } else if (em.fabricEnvironmentRaw == "*") {
                res.evidence.push_back({"fabric.mod.json", "environment=*", ModEvidenceStrength::Corroborating,
                                        "fabric.mod.json declares environment='*' (common/unrestricted default)."});
            }
        }
        if (em.hasServerEntrypoint) {
            localHasCommonOrServerProof = true;
            localHasServerEntrypointExplicit = true;
            res.evidence.push_back({"fabric.mod.json", "entrypoints.server", ModEvidenceStrength::Corroborating,
                                    "Declares a dedicated server entrypoint."});
        }
        if (em.hasMainEntrypoint) {
            localHasCommonOrServerProof = true;
            res.evidence.push_back({"fabric.mod.json", "entrypoints.main", ModEvidenceStrength::Corroborating,
                                    "Declares a common (main/preLaunch) entrypoint."});
        }
        if (em.hasClientEntrypoint) {
            res.evidence.push_back({"fabric.mod.json", "entrypoints.client", ModEvidenceStrength::Advisory,
                                    "Declares a client entrypoint (alone does not prove entire mod is client-only)."});
        }
        if (em.hasCommonOrServerMixinConfig) {
            localHasCommonOrServerProof = true;
            res.evidence.push_back({"fabric.mod.json", "mixins.common_or_server", ModEvidenceStrength::Corroborating,
                                    "Declares common or server-side mixin configuration."});
        }
        if (em.hasClientOnlyMixinConfig) {
            res.evidence.push_back({"fabric.mod.json", "mixins.client", ModEvidenceStrength::Advisory,
                                    "Declares client-side mixin configuration."});
        }
        if ((em.hasClientEntrypoint || em.hasClientOnlyMixinConfig) && !localHasCommonOrServerProof) {
            localHasOnlyClientHints = true;
        }
    } else if (isTomlMeta) {
        if (em.hasTomlClientSideOnlyFlag) {
            localAuthoritative = SideClaim::ClientOnly;
            res.evidence.push_back({item.metadataSource, "clientSideOnly=true", ModEvidenceStrength::Authoritative,
                                    QString("%1 explicitly sets clientSideOnly=true.").arg(item.metadataSource)});
        }
        if (!em.tomlDisplayTest.isEmpty()) {
            res.evidence.push_back({item.metadataSource, "displayTest=" + em.tomlDisplayTest, ModEvidenceStrength::Advisory,
                                    QString("Advisory displayTest='%1' (not definitive proof of physical-side compatibility).")
                                        .arg(em.tomlDisplayTest)});
        }
        if (em.hasClientSideRequiredDeps) {
            res.evidence.push_back({item.metadataSource, "dep_side=CLIENT", ModEvidenceStrength::Advisory,
                                    "Declares client-side dependency constraint(s) (advisory only)."});
        }
        if (em.hasServerSideRequiredDeps) {
            res.evidence.push_back({item.metadataSource, "dep_side=SERVER", ModEvidenceStrength::Advisory,
                                    "Declares server-side dependency constraint(s) (advisory only)."});
        }
    } else if (item.side == ModSide::Client) {
        localAuthoritative = SideClaim::ClientOnly;
        res.evidence.push_back({item.metadataSource, "side=client", ModEvidenceStrength::Authoritative,
                                "Local metadata explicitly restricts mod to client side."});
    } else if (item.side == ModSide::Server) {
        localAuthoritative = SideClaim::ServerOnly;
        res.evidence.push_back({item.metadataSource, "side=server", ModEvidenceStrength::Authoritative,
                                "Local metadata explicitly restricts mod to server side."});
    }

    // 4. Collect authoritative provider environment claims (§7)
    SideClaim providerAuthoritative = SideClaim::None;
    const QString pSrc = providerInfo.hasProjectMetadata
                             ? QString("%1_project").arg(providerIdKey(providerInfo.providerId))
                             : QString();
    if (providerInfo.hasProjectMetadata) {
        const QString cRaw = providerInfo.clientSideRaw.trimmed().toLower();
        const QString sRaw = providerInfo.serverSideRaw.trimmed().toLower();
        const QString cacheTag = providerInfo.fromCache ? " (cached)" : "";

        if (sRaw == "unsupported") {
            providerAuthoritative = SideClaim::ClientOnly;
            res.evidence.push_back({pSrc, "server_side=unsupported", ModEvidenceStrength::Authoritative,
                                    QString("%1%2 reports server_side='unsupported' (client_side='%3').")
                                        .arg(providerDisplayName(providerInfo.providerId), cacheTag,
                                             cRaw.isEmpty() ? "unknown" : cRaw)});
        } else if ((sRaw == "required" || sRaw == "optional") && cRaw == "unsupported") {
            providerAuthoritative = SideClaim::ServerOnly;
            res.evidence.push_back({pSrc, QString("server_side=%1,client_side=unsupported").arg(sRaw),
                                    ModEvidenceStrength::Authoritative,
                                    QString("%1%2 reports server-only (server_side='%3', client_side='unsupported').")
                                        .arg(providerDisplayName(providerInfo.providerId), cacheTag, sRaw)});
        } else if ((sRaw == "required" || sRaw == "optional") && cRaw == "optional") {
            providerAuthoritative = SideClaim::ServerClientOptional;
            res.evidence.push_back({pSrc, QString("server_side=%1,client_side=optional").arg(sRaw),
                                    ModEvidenceStrength::Authoritative,
                                    QString("%1%2 reports server-compatible with optional client (server_side='%3', client_side='optional').")
                                        .arg(providerDisplayName(providerInfo.providerId), cacheTag, sRaw)});
        } else if ((sRaw == "required" || sRaw == "optional") && cRaw == "required") {
            providerAuthoritative = SideClaim::ClientAndServer;
            res.evidence.push_back({pSrc, QString("server_side=%1,client_side=required").arg(sRaw),
                                    ModEvidenceStrength::Authoritative,
                                    QString("%1%2 reports client & server compatible (server_side='%3', client_side='required').")
                                        .arg(providerDisplayName(providerInfo.providerId), cacheTag, sRaw)});
        } else if (sRaw == "required" || sRaw == "optional") {
            providerAuthoritative = SideClaim::ClientAndServer;
            res.evidence.push_back({pSrc, QString("server_side=%1").arg(sRaw),
                                    ModEvidenceStrength::Authoritative,
                                    QString("%1%2 reports server_side='%3'.").arg(providerDisplayName(providerInfo.providerId), cacheTag, sRaw)});
        } else if (!sRaw.isEmpty() || !cRaw.isEmpty()) {
            res.evidence.push_back({pSrc, "side_unknown", ModEvidenceStrength::Advisory,
                                    QString("%1%2 reports unknown side compatibility (client='%3', server='%4').")
                                        .arg(providerDisplayName(providerInfo.providerId), cacheTag, cRaw, sRaw)});
        }
    }

    // 5. Detect contradictory evidence between authoritative local & provider sources (§8)
    const bool providerSaysServerCapable = (providerAuthoritative == SideClaim::ServerOnly
                                            || providerAuthoritative == SideClaim::ClientAndServer
                                            || providerAuthoritative == SideClaim::ServerClientOptional);

    if (localAuthoritative == SideClaim::ClientOnly && providerSaysServerCapable) {
        res.classification = ServerModClassification::Conflicting;
        res.confidence = ClassificationConfidence::Low;
        res.hasConflictingEvidence = true;
        res.recommendedInclude = false;
        res.summaryReason = QString("Conflicting metadata: local %1 restricts mod to client-only, while %2 reports server support (%3). Excluded conservatively.")
                                .arg(item.metadataSource, providerDisplayName(providerInfo.providerId), providerInfo.serverSideRaw);
        return res;
    }

    if ((localAuthoritative == SideClaim::ServerOnly || localHasServerEntrypointExplicit)
        && providerAuthoritative == SideClaim::ClientOnly) {
        res.classification = ServerModClassification::Conflicting;
        res.confidence = ClassificationConfidence::Low;
        res.hasConflictingEvidence = true;
        res.recommendedInclude = false;
        res.summaryReason = QString("Conflicting metadata: local %1 declares server support/entrypoint, while %2 reports server_side='unsupported'. Excluded conservatively.")
                                .arg(item.metadataSource, providerDisplayName(providerInfo.providerId));
        return res;
    }

    // 6. Non-contradictory authoritative classification synthesis (§§4-7)
    if (localAuthoritative == SideClaim::ClientOnly) {
        res.classification = ServerModClassification::ConfirmedClientOnly;
        res.confidence = ClassificationConfidence::High;
        res.recommendedInclude = false;
        res.summaryReason = (providerAuthoritative == SideClaim::ClientOnly)
                                ? QString("Confirmed client-only by both %1 and %2.")
                                      .arg(item.metadataSource, providerDisplayName(providerInfo.providerId))
                                : QString("Confirmed client-only by explicit declaration in %1.").arg(item.metadataSource);
        return res;
    }

    if (localAuthoritative == SideClaim::ServerOnly) {
        res.classification = ServerModClassification::ConfirmedServerOnly;
        res.confidence = ClassificationConfidence::High;
        res.recommendedInclude = item.enabled;
        res.summaryReason = (providerAuthoritative == SideClaim::ServerOnly)
                                ? QString("Confirmed server-only by both %1 and %2.")
                                      .arg(item.metadataSource, providerDisplayName(providerInfo.providerId))
                                : QString("Confirmed server-only by explicit declaration in %1.").arg(item.metadataSource);
        return res;
    }

    if (providerAuthoritative == SideClaim::ClientOnly) {
        res.classification = ServerModClassification::ConfirmedClientOnly;
        res.confidence = localHasOnlyClientHints ? ClassificationConfidence::High : ClassificationConfidence::Medium;
        res.recommendedInclude = false;
        res.summaryReason = QString("Confirmed client-only: %1 reports server_side='unsupported'%2.")
                                .arg(providerDisplayName(providerInfo.providerId),
                                     localHasOnlyClientHints ? " (corroborated by local client entrypoints/mixins)" : "");
        return res;
    }

    if (providerAuthoritative == SideClaim::ServerOnly) {
        res.classification = ServerModClassification::ConfirmedServerOnly;
        res.confidence = localHasCommonOrServerProof ? ClassificationConfidence::High : ClassificationConfidence::Medium;
        res.recommendedInclude = item.enabled;
        res.summaryReason = QString("Confirmed server-only via %1 metadata.").arg(providerDisplayName(providerInfo.providerId));
        return res;
    }

    if (providerAuthoritative == SideClaim::ServerClientOptional) {
        res.classification = ServerModClassification::ServerCompatibleClientOptional;
        res.confidence = localHasCommonOrServerProof ? ClassificationConfidence::High : ClassificationConfidence::Medium;
        res.recommendedInclude = item.enabled;
        res.summaryReason = QString("Server compatible (client optional) via %1%2.")
                                .arg(providerDisplayName(providerInfo.providerId),
                                     localHasCommonOrServerProof ? " + local common/server entrypoints" : "");
        return res;
    }

    if (providerAuthoritative == SideClaim::ClientAndServer) {
        res.classification = ServerModClassification::ClientAndServerCompatible;
        res.confidence = localHasCommonOrServerProof ? ClassificationConfidence::High : ClassificationConfidence::Medium;
        res.recommendedInclude = item.enabled;
        res.summaryReason = QString("Client & server compatible via %1%2.")
                                .arg(providerDisplayName(providerInfo.providerId),
                                     localHasCommonOrServerProof ? " + local common/server entrypoints" : "");
        return res;
    }

    // 7. No authoritative provider metadata available (offline or unattributed local JAR): conservative policy (§§4-6)
    if (isFabricMeta && em.hasExplicitFabricEnvironment && em.fabricEnvironmentRaw == "*" && localHasCommonOrServerProof) {
        res.classification = ServerModClassification::ClientAndServerCompatible;
        res.confidence = ClassificationConfidence::Medium;
        res.recommendedInclude = item.enabled;
        res.summaryReason = "Fabric environment='*' with common/server entrypoints or mixins (no online provider metadata verified).";
        return res;
    }

    // Ambiguous or insufficient evidence — MUST remain UnknownEnvironment!
    res.classification = ServerModClassification::UnknownEnvironment;
    res.confidence = ClassificationConfidence::Low;
    res.recommendedInclude = false; // Flagged for explicit user review (§9)

    if (isFabricMeta && localHasOnlyClientHints) {
        res.summaryReason = "Unknown environment: only client entrypoints/mixins detected locally without explicit environment='client' or provider metadata. Review required.";
    } else if (isTomlMeta) {
        res.summaryReason = QString("Unknown environment: %1 does not explicitly restrict physical side and no verified provider side metadata is available. Review required.")
                                .arg(item.metadataSource);
    } else if (!item.hasMetadata) {
        res.summaryReason = "Unknown environment: JAR contains no standard Fabric/Forge/NeoForge mod manifest and no verified provider match.";
    } else {
        res.summaryReason = "Unknown environment: insufficient local and provider evidence to confirm dedicated server compatibility. Review required.";
    }
    return res;
}

ProfileClassificationReport ServerModClassifier::classifyModSet(
    const QVector<InstalledContentItem>& mods,
    const ServerTargetSpec& target,
    const QHash<QString, ModProviderEnvInfo>& providerByRelPath) {
    ProfileClassificationReport report;
    report.target = target;
    report.results.reserve(mods.size());

    // First pass: individual classification + index primary/provided/embedded IDs
    QHash<QString, QVector<int>> enabledPrimaryIndex; // lower modId -> result indices
    QHash<QString, QStringList> embeddedProviders;    // lower embeddedId -> parent display names
    QHash<QString, QString> enabledVersionByModId;    // lower modId -> version

    for (int i = 0; i < mods.size(); ++i) {
        const auto& m = mods[i];
        if (m.type != LocalContentType::Mod) continue;
        const auto pInfo = providerByRelPath.value(m.relativePath);
        auto r = classifyMod(m, target, pInfo, false);

        const int idx = report.results.size();
        const QString lowId = m.modId.trimmed().toLower();
        if (m.enabled && !lowId.isEmpty()) {
            enabledPrimaryIndex[lowId].push_back(idx);
            if (!enabledVersionByModId.contains(lowId)) enabledVersionByModId.insert(lowId, m.version);
        }
        for (const QString& emb : m.envMeta.embeddedModIds) {
            if (!emb.isEmpty()) {
                embeddedProviders[emb].push_back(m.displayName.isEmpty() ? m.fileName : m.displayName);
            }
        }
        report.results.push_back(std::move(r));
    }

    // Second pass: duplicate primary mod IDs, breaks/conflicts, and embedded-elsewhere notes
    for (int i = 0; i < report.results.size(); ++i) {
        auto& r = report.results[i];
        const QString lowId = r.item.modId.trimmed().toLower();

        if (!lowId.isEmpty() && embeddedProviders.contains(lowId)) {
            r.embeddedInDisplayNames = embeddedProviders.value(lowId);
        }

        // Duplicate enabled primary mod ID
        if (r.item.enabled && !lowId.isEmpty() && enabledPrimaryIndex.value(lowId).size() > 1) {
            r.classification = ServerModClassification::Conflicting;
            r.confidence = ClassificationConfidence::High;
            r.hasConflictingEvidence = true;
            r.recommendedInclude = false;
            r.conflictingWithModIds << lowId;
            r.evidence.push_back({"local_compat", "duplicate_mod_id", ModEvidenceStrength::Authoritative,
                                  QString("Duplicate enabled mod ID '%1' detected across multiple JAR files.").arg(lowId)});
            r.summaryReason = QString("Conflict: duplicate enabled mod ID '%1' found in multiple JARs.").arg(lowId);
            continue;
        }

        // Declared breaks / conflicts against other enabled mods in the set
        const bool isFabric = (target.loader == LoaderType::Fabric);
        auto checkConflictMap = [&](const QHash<QString, QString>& cmap, const QString& kindLabel) {
            for (auto it = cmap.constBegin(); it != cmap.constEnd(); ++it) {
                const QString otherId = it.key();
                if (otherId == lowId || !enabledPrimaryIndex.contains(otherId)) continue;
                // Only flag conflict when the other mod isn't already excluded as confirmed client-only
                bool otherRelevant = false;
                for (int oIdx : enabledPrimaryIndex.value(otherId)) {
                    if (report.results[oIdx].classification != ServerModClassification::ConfirmedClientOnly) {
                        otherRelevant = true;
                        break;
                    }
                }
                if (!otherRelevant) continue;

                const QString otherVer = enabledVersionByModId.value(otherId);
                if (isConcreteConflictRangeMatch(otherVer, it.value(), isFabric)) {
                    r.classification = ServerModClassification::Conflicting;
                    r.confidence = ClassificationConfidence::High;
                    r.hasConflictingEvidence = true;
                    r.recommendedInclude = false;
                    if (!r.conflictingWithModIds.contains(otherId)) r.conflictingWithModIds << otherId;
                    const QString det = QString("Declares %1 '%2' (%3), which is installed (%4).")
                                            .arg(kindLabel, otherId, it.value(), otherVer.isEmpty() ? "unknown version" : otherVer);
                    r.evidence.push_back({r.item.metadataSource, kindLabel + ":" + otherId, ModEvidenceStrength::Authoritative, det});
                    r.summaryReason = "Conflict: " + det;
                }
            }
        };
        if (r.item.enabled) {
            checkConflictMap(r.item.envMeta.breaksConstraints, "breaks");
            checkConflictMap(r.item.envMeta.conflictsConstraints, "conflicts");
        }
    }

    return report;
}

// ================= Batched Async Classification Coordinator (§7, §21) =================

ServerModClassificationCoordinator::ServerModClassificationCoordinator(ContentBrowserManager* browserManager,
                                                                       QObject* parent)
    : QObject(parent), m_browser(browserManager) {}

void ServerModClassificationCoordinator::cancel() {
    m_cancelled = true;
    m_running = false;
}

void ServerModClassificationCoordinator::startClassification(const QVector<InstalledContentItem>& mods,
                                                             const ServerTargetSpec& target,
                                                             bool offlineMode,
                                                             bool bypassCache) {
    m_running = true;
    m_cancelled = false;
    m_offlineMode = offlineMode;
    m_bypassCache = bypassCache;
    m_startedMs = QDateTime::currentMSecsSinceEpoch();
    m_target = target;
    m_mods = mods;
    m_sha512ByRelPath.clear();
    m_versionsBySha512.clear();
    m_projectsById.clear();
    m_networkRequests = 0;
    m_usedCache = false;
    m_notices.clear();

    emit progressUpdated(10, QString("Inspecting local metadata & SHA-512 hashes for %1 mod(s)...").arg(mods.size()));

    // Gather existing SHA-512 hashes (compute lazily only when missing from cache)
    QStringList hashesToLookup;
    QStringList knownProjectIds;
    for (auto& m : m_mods) {
        if (m.type != LocalContentType::Mod) continue;
        if (m.sha512.isEmpty() && !m.absolutePath.isEmpty() && QFileInfo::exists(m.absolutePath)) {
            m.sha512 = computeSha512Hex(m.absolutePath);
        }
        if (!m.sha512.isEmpty()) {
            const QString h = m.sha512.trimmed().toLower();
            m_sha512ByRelPath.insert(m.relativePath, h);
            hashesToLookup.push_back(h);
        }
        if (m.providerId.compare("modrinth", Qt::CaseInsensitive) == 0 && !m.projectId.trimmed().isEmpty()) {
            knownProjectIds.push_back(m.projectId.trimmed());
        }
    }

    // Locate Modrinth provider from ContentBrowserManager registry
    ModrinthProvider* modrinth = nullptr;
    if (m_browser) {
        if (auto* p = m_browser->registry().provider(ProviderId::Modrinth)) {
            modrinth = qobject_cast<ModrinthProvider*>(p);
        }
    }

    if (!modrinth || (hashesToLookup.isEmpty() && knownProjectIds.isEmpty())) {
        QTimer::singleShot(0, this, [this]() {
            if (!m_cancelled) finishWithProviderData();
        });
        return;
    }

    // Step 1: Batched SHA-512 hash lookup (<=100 per HTTP request, ProviderCache-backed)
    emit progressUpdated(35, QString("Resolving authoritative Modrinth identities (%1 hashes in batches of 100)...")
                                 .arg(hashesToLookup.size()));

    auto step2Projects = [this, modrinth, knownProjectIds]() {
        if (m_cancelled) return;
        QStringList allProjIds = knownProjectIds;
        for (auto it = m_versionsBySha512.constBegin(); it != m_versionsBySha512.constEnd(); ++it) {
            if (!it.value().projectId.isEmpty() && !allProjIds.contains(it.value().projectId)) {
                allProjIds.push_back(it.value().projectId);
            }
        }
        if (allProjIds.isEmpty()) {
            finishWithProviderData();
            return;
        }
        emit progressUpdated(70, QString("Fetching authoritative project environment metadata (%1 project(s) in batches of 100)...")
                                     .arg(allProjIds.size()));
        auto conn2 = std::make_shared<QMetaObject::Connection>();
        *conn2 = connect(modrinth, &ModrinthProvider::projectsBatchFinished, this,
                         [this, conn2](const QHash<QString, RemoteProjectSummary>& byProjId,
                                       int reqs, bool cached, const QString& notice) {
            disconnect(*conn2);
            if (m_cancelled) return;
            m_projectsById = byProjId;
            m_networkRequests += reqs;
            m_usedCache = m_usedCache || cached;
            if (!notice.isEmpty()) m_notices << notice;
            finishWithProviderData();
        });
        modrinth->fetchProjectsBatch(allProjIds, m_bypassCache);
    };

    if (hashesToLookup.isEmpty()) {
        QTimer::singleShot(0, this, step2Projects);
        return;
    }

    auto conn1 = std::make_shared<QMetaObject::Connection>();
    *conn1 = connect(modrinth, &ModrinthProvider::versionFilesBatchFinished, this,
                     [this, conn1, step2Projects](const QHash<QString, RemoteVersionInfo>& byHash,
                                                  int reqs, bool cached, const QString& notice) {
        disconnect(*conn1);
        if (m_cancelled) return;
        m_versionsBySha512 = byHash;
        m_networkRequests += reqs;
        m_usedCache = m_usedCache || cached;
        if (!notice.isEmpty()) m_notices << notice;
        step2Projects();
    });
    modrinth->fetchVersionFilesBySha512Batch(hashesToLookup, m_bypassCache);
}

void ServerModClassificationCoordinator::finishWithProviderData() {
    if (m_cancelled) return;
    emit progressUpdated(90, "Running evidence-based server compatibility classification...");

    QHash<QString, ModProviderEnvInfo> providerByRelPath;
    for (auto& m : m_mods) {
        ModProviderEnvInfo info;
        const QString h = m_sha512ByRelPath.value(m.relativePath);
        QString projId = (m.providerId.compare("modrinth", Qt::CaseInsensitive) == 0) ? m.projectId.trimmed() : QString();

        if (!h.isEmpty() && m_versionsBySha512.contains(h)) {
            const auto& v = m_versionsBySha512.value(h);
            info.hasReleaseMetadata = true;
            info.providerId = ProviderId::Modrinth;
            info.versionId = v.versionId;
            info.versionNumber = v.versionNumber;
            info.releaseLoaders = v.loaders;
            info.releaseMcVersions = v.mcVersions;
            info.releaseDependencies = v.dependencies;
            if (!v.projectId.isEmpty()) projId = v.projectId;
            // Enrich item attribution in memory for downstream dependency planning
            if (m.providerId.isEmpty()) {
                m.providerId = "modrinth";
                m.projectId = v.projectId;
                m.versionId = v.versionId;
            }
        }

        if (!projId.isEmpty() && m_projectsById.contains(projId)) {
            const auto& p = m_projectsById.value(projId);
            info.hasProjectMetadata = true;
            info.providerId = ProviderId::Modrinth;
            info.projectId = p.projectId;
            info.projectName = p.name;
            info.clientSideRaw = p.clientSideRaw;
            info.serverSideRaw = p.serverSideRaw;
            info.supportedLoaders = p.loaders;
            info.supportedMcVersions = p.mcVersions;
            info.fromCache = m_usedCache;
        }

        if (info.hasProjectMetadata || info.hasReleaseMetadata) {
            providerByRelPath.insert(m.relativePath, info);
        }
    }

    auto report = ServerModClassifier::classifyModSet(m_mods, m_target, providerByRelPath);
    report.networkRequestsMade = m_networkRequests;
    report.usedProviderCache = m_usedCache;
    report.offlineMode = m_offlineMode;
    report.analysisDurationMs = QDateTime::currentMSecsSinceEpoch() - m_startedMs;
    report.notices = m_notices;

    m_running = false;
    emit progressUpdated(100, "Classification complete.");
    emit classificationFinished(report);
}

} // namespace hiko
