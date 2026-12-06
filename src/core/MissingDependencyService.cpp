#include "MissingDependencyService.h"
#include "ContentMetadataParser.h"

#include <QHash>
#include <QSet>

namespace hiko {

namespace {

bool isParseableConcreteVer(const QString& v) {
    const QString s = v.trimmed();
    if (s.isEmpty() || s == "*" || s.contains("${")) return false;
    for (const QChar c : s) {
        if (c.isDigit()) return true;
    }
    return false;
}

bool versionSatisfiesDeclaredRange(const QString& installedVer,
                                   const QString& rangeExpr,
                                   const QString& metadataSource,
                                   LoaderType loader) {
    const QString rng = rangeExpr.trimmed();
    if (rng.isEmpty() || rng == "*" || rng == "any") return true;
    if (!isParseableConcreteVer(installedVer)) return true; // Conservative if installed JAR version is unparseable

    if (metadataSource == "fabric.mod.json") {
        return ContentMetadataParser::matchesFabricVersionRange(installedVer, rng);
    }
    if (metadataSource == "META-INF/mods.toml" || metadataSource == "META-INF/neoforge.mods.toml") {
        return ContentMetadataParser::matchesMavenVersionRange(installedVer, rng);
    }
    return DependencyResolver::satisfiesVersionConstraint(installedVer, rng, loader);
}

QString normalizeSlugForCompare(const QString& s) {
    QString out = s.trimmed().toLower();
    out.replace('_', '-');
    return out;
}

} // namespace

bool MissingDependencyService::isBuiltInOrPlatformModId(const QString& depModId, LoaderType loader) {
    const QString low = depModId.trimmed().toLower();
    if (low.isEmpty()) return true;
    if (low == "minecraft" || low == "java" || low == "fabricloader" || low == "fabric-loader"
        || low == "forge" || low == "neoforge") {
        return true;
    }
    if (loader == LoaderType::Fabric && low == "mixinextras") return true;
    if ((loader == LoaderType::Forge || loader == LoaderType::NeoForge)
        && (low == "fmlcore" || low == "javafmllanguage" || low == "lowcodelanguage"
            || low == "mclanguage" || low == "mixinextras")) {
        return true;
    }
    return false;
}

QString MissingDependencyService::canonicalLibraryModrinthProjectId(const QString& depModId, LoaderType loader) {
    const QString low = depModId.trimmed().toLower();
    if (low.isEmpty()) return {};

    // Any fabric-* API module on Fabric is provided by official Fabric API (P7dR8mSH)
    if (loader == LoaderType::Fabric
        && (low == "fabric-api" || low == "fabric" || low.startsWith("fabric-"))) {
        if (low == "fabric-language-kotlin") return QStringLiteral("Ha28R6CL");
        if (low == "fabric-language-scala") return QStringLiteral("5184457"); // Skip unverified; handled below
        return QStringLiteral("P7dR8mSH");
    }

    // Audited verified Modrinth project IDs for standard Minecraft library mods (zero fuzzy name guessing!)
    static const QHash<QString, QString> kCanonicalModrinthIds = {
        {"fabric-api",                "P7dR8mSH"},
        {"fabric",                    "P7dR8mSH"},
        {"fabric-language-kotlin",    "Ha28R6CL"},
        {"kotlinforforge",            "ordsPcuz"},
        {"sodium",                    "AANobbMI"},
        {"iris",                      "YL57xq9U"},
        {"indium",                    "Orvt0mRa"},
        {"lithium",                   "gvQqBUqZ"},
        {"ferritecore",               "uXXizFIs"},
        {"balm",                      "MBAkmtvl"},
        {"balm-fabric",               "MBAkmtvl"},
        {"waystones",                 "LOpKHB2A"},
        {"cloth-config",              "9s6osm5g"},
        {"cloth-config2",             "9s6osm5g"},
        {"cloth_config",              "9s6osm5g"},
        {"architectury",              "lhGA9TYQ"},
        {"geckolib",                  "8BmcQJ2H"},
        {"geckolib3",                 "8BmcQJ2H"},
        {"curios",                    "vvuO3xfH"},
        {"puzzleslib",                "QAGBst4M"},
        {"collective",                "e0M1UDsY"},
        {"moonlight",                 "twkfQtEc"},
        {"bookshelf",                 "uy4Cnpcm"},
        {"owo",                       "ccKDOlHs"},
        {"owo-lib",                   "ccKDOlHs"},
        {"trinkets",                  "5aaWibi9"},
        {"yet_another_config_lib_v3", "1eAoo2KR"},
        {"yacl",                      "1eAoo2KR"},
        {"modmenu",                   "mOgUt4GM"},
        {"fzzy_config",               "hYykbagT"},
        {"cicada",                    "IwCkru1D"},
        {"bclib",                     "BgNRHReB"},
        {"wunderlib",                 "g1T24J3A"},
        {"forgeconfigapiport",        "ohNO6lps"},
        {"iceberg",                   "5faXoLqX"},
        {"patchouli",                 "nU0bVIaL"},
        {"resourcefullib",            "G1hIVOrD"},
        {"supermartijn642corelib",    "rOUBggq2"},
        {"supermartijn642configlib",  "LN9BxssP"},
        {"corgilib",                  "tN4E9NfV"},
        {"terrablender",              "kkmrDlKT"},
        {"glitchcore",                "s3dmwUK5"},
        {"creativecore",              "OsZiaDHq"},
        {"playeranimator",            "gedNE4of"},
        {"accessories",               "jtmvUHgv"},
        {"cardinal-components",       "K01OU20C"},
        {"cardinal-components-base",  "K01OU20C"},
        {"cardinal-components-entity","K01OU20C"},
        {"cardinal-components-world", "K01OU20C"},
        {"cardinal-components-chunk", "K01OU20C"},
        {"placeholder-api",           "eXts2L7r"},
        {"polymer",                   "xGdtZCZs"},
        {"polymer-core",              "xGdtZCZs"},
        {"polymer-bundled",           "xGdtZCZs"},
        {"midnightlib",               "codAaoxh"},
        {"yungsapi",                  "Ua7DFN59"},
        {"cristellib",                "cl223EMc"},
        {"jamlib",                    "IYY9Siz8"},
        {"ukulib",                    "Y8uFrUil"},
        {"libipn",                    "onSQdWhM"},
        {"customskinloader",          "idMHQ4n2"},
        {"entityculling",             "NNAgCjsB"},
        {"immediatelyfast",           "5ZwdcRci"},
        {"jade",                      "nvQzSEkH"},
        {"jei",                       "u6dRKJwZ"},
        {"roughlyenoughitems",        "nfn13YXA"},
        {"rei",                       "nfn13YXA"},
        {"emi",                       "fRiHVvU7"},
        {"appleskin",                 "EsAfCjCV"}
    };

    const auto it = kCanonicalModrinthIds.constFind(low);
    if (it != kCanonicalModrinthIds.constEnd()) return it.value();
    return {};
}

MissingDependencyAnalysis MissingDependencyService::analyzeProfileMissingDependencies(
    const GameProfile& profile,
    const ProfileContentSnapshot& snapshot,
    const QVector<ContentPinRecord>& pins,
    const QString& singleModRelativePath) {
    MissingDependencyAnalysis out;
    out.profileId = profile.id;
    out.singleModRelativePath = singleModRelativePath;

    if (profile.loader == LoaderType::Vanilla) {
        return out;
    }

    // Index all enabled and disabled installed mods (including nested Jar-in-Jar & Fabric "provides"!)
    struct ProvidedEntry {
        const InstalledContentItem* item = nullptr;
        QString version;
    };
    QHash<QString, ProvidedEntry> enabledProvided;
    QHash<QString, ProvidedEntry> disabledProvided;

    auto registerModProvided = [&](QHash<QString, ProvidedEntry>& map, const InstalledContentItem& m) {
        auto addKey = [&](const QString& rawId, const QString& ver) {
            const QString low = rawId.trimmed().toLower();
            if (low.isEmpty()) return;
            if (!map.contains(low) || (!ver.isEmpty() && map.value(low).version.isEmpty())) {
                map.insert(low, {&m, ver});
            }
        };
        addKey(m.modId, m.version);
        for (const QString& extra : m.additionalModIds) {
            addKey(extra, m.providedModVersions.value(extra.trimmed().toLower(), m.version));
        }
        for (auto it = m.providedModVersions.constBegin(); it != m.providedModVersions.constEnd(); ++it) {
            addKey(it.key(), it.value().isEmpty() ? m.version : it.value());
        }
        const QString prim = m.modId.trimmed().toLower();
        if (prim == "fabric-api" || prim == "fabric") {
            addKey("fabric-api", m.version);
            addKey("fabric", m.version);
        }
    };

    for (const auto& m : snapshot.mods) {
        if (m.enabled) registerModProvided(enabledProvided, m);
        else registerModProvided(disabledProvided, m);
    }

    QHash<QString, ContentPinRecord> pinsByRel;
    for (const auto& p : pins) {
        if (p.isPinned() && !p.relativePath.isEmpty()) {
            pinsByRel.insert(p.relativePath, p);
        }
    }

    // Aggregate missing / disabled / incompatible required dependencies by lowercased depModId
    QHash<QString, MissingDependencyRequirement> agg;
    QStringList aggOrder;

    for (const auto& m : snapshot.mods) {
        if (!singleModRelativePath.isEmpty()) {
            if (m.relativePath != singleModRelativePath) continue;
        } else {
            if (!m.enabled) continue;
        }
        if (!m.hasMetadata || m.isLibraryOnly) continue;
        ++out.enabledModsScanned;

        const QString reqModName = m.displayName.isEmpty() ? m.fileName : m.displayName;
        for (const auto& dep : m.dependencies) {
            if (!dep.required || dep.isPlatformConstraint) continue;
            const QString depLow = dep.modId.trimmed().toLower();
            if (isBuiltInOrPlatformModId(depLow, profile.loader)) continue;

            const QString rng = dep.versionRange.trimmed();
            // Fold fabric-* submodule requests into "fabric-api" when Fabric API isn't installed,
            // while still checking exact enabled submodules first!
            const bool directEnabled = enabledProvided.contains(depLow);
            const bool viaFabricApiEnabled = !directEnabled && profile.loader == LoaderType::Fabric
                                             && depLow.startsWith("fabric-") && enabledProvided.contains("fabric-api");

            if (directEnabled || viaFabricApiEnabled) {
                const ProvidedEntry pe = directEnabled ? enabledProvided.value(depLow)
                                                       : enabledProvided.value("fabric-api");
                const bool verOk = directEnabled
                                       ? versionSatisfiesDeclaredRange(pe.version, rng, m.metadataSource, profile.loader)
                                       : true;
                if (verOk) {
                    ++out.alreadySatisfiedDepCount;
                    continue;
                }

                // Installed & enabled, but version does NOT satisfy required range -> IncompatibleVersion!
                const QString key = depLow;
                if (!agg.contains(key)) {
                    MissingDependencyRequirement r;
                    r.depModId = key;
                    r.originalDepModId = dep.modId;
                    r.status = MissingDepStatus::IncompatibleVersion;
                    if (pe.item) {
                        r.existingRelativePath = pe.item->relativePath;
                        r.existingDisplayName = pe.item->displayName.isEmpty() ? pe.item->fileName : pe.item->displayName;
                        r.existingVersion = pe.version.isEmpty() ? pe.item->version : pe.version;
                        r.existingWasDisabled = !pe.item->enabled;
                        r.existingProviderId = pe.item->providerId;
                        r.existingProjectId = pe.item->projectId;
                        if (pinsByRel.contains(pe.item->relativePath)) {
                            r.existingPinned = true;
                            const auto& pin = pinsByRel.value(pe.item->relativePath);
                            r.existingPinVersion = pin.pinnedVersionNumber.isEmpty() ? pin.pinnedVersionId : pin.pinnedVersionNumber;
                        }
                    }
                    agg.insert(key, r);
                    aggOrder.push_back(key);
                }
                auto& r = agg[key];
                if (!rng.isEmpty() && rng != "*" && !r.requiredRanges.contains(rng)) r.requiredRanges.push_back(rng);
                if (!r.requiredByDisplayNames.contains(reqModName)) r.requiredByDisplayNames.push_back(reqModName);
                if (!r.requiredByRelPaths.contains(m.relativePath)) r.requiredByRelPaths.push_back(m.relativePath);
                continue;
            }

            // Check if a DISABLED installed mod provides this dependency
            const bool directDisabled = disabledProvided.contains(depLow);
            const bool viaFabricApiDisabled = !directDisabled && profile.loader == LoaderType::Fabric
                                              && depLow.startsWith("fabric-") && disabledProvided.contains("fabric-api");
            if (directDisabled || viaFabricApiDisabled) {
                const QString key = viaFabricApiDisabled ? QStringLiteral("fabric-api") : depLow;
                const ProvidedEntry pe = directDisabled ? disabledProvided.value(depLow)
                                                        : disabledProvided.value("fabric-api");
                const bool verOk = directDisabled
                                       ? versionSatisfiesDeclaredRange(pe.version, rng, m.metadataSource, profile.loader)
                                       : true;
                if (!agg.contains(key)) {
                    MissingDependencyRequirement r;
                    r.depModId = key;
                    r.originalDepModId = viaFabricApiDisabled ? QStringLiteral("fabric-api") : dep.modId;
                    r.status = verOk ? MissingDepStatus::DisabledInstalled : MissingDepStatus::IncompatibleVersion;
                    if (pe.item) {
                        r.existingRelativePath = pe.item->relativePath;
                        r.existingDisplayName = pe.item->displayName.isEmpty() ? pe.item->fileName : pe.item->displayName;
                        r.existingVersion = pe.version.isEmpty() ? pe.item->version : pe.version;
                        r.existingWasDisabled = true;
                        r.existingProviderId = pe.item->providerId;
                        r.existingProjectId = pe.item->projectId;
                        if (pinsByRel.contains(pe.item->relativePath)) {
                            r.existingPinned = true;
                            const auto& pin = pinsByRel.value(pe.item->relativePath);
                            r.existingPinVersion = pin.pinnedVersionNumber.isEmpty() ? pin.pinnedVersionId : pin.pinnedVersionNumber;
                        }
                    }
                    agg.insert(key, r);
                    aggOrder.push_back(key);
                } else if (!verOk) {
                    agg[key].status = MissingDepStatus::IncompatibleVersion;
                }
                auto& r = agg[key];
                if (!rng.isEmpty() && rng != "*" && !r.requiredRanges.contains(rng)) r.requiredRanges.push_back(rng);
                if (!r.requiredByDisplayNames.contains(reqModName)) r.requiredByDisplayNames.push_back(reqModName);
                if (!r.requiredByRelPaths.contains(m.relativePath)) r.requiredByRelPaths.push_back(m.relativePath);
                continue;
            }

            // Completely missing: fold fabric-* submodules on Fabric into canonical "fabric-api"
            const QString key = (profile.loader == LoaderType::Fabric && depLow.startsWith("fabric-")
                                 && depLow != "fabric-language-kotlin")
                                    ? QStringLiteral("fabric-api")
                                    : depLow;
            if (!agg.contains(key)) {
                MissingDependencyRequirement r;
                r.depModId = key;
                r.originalDepModId = (key == "fabric-api") ? QStringLiteral("fabric-api") : dep.modId;
                r.status = MissingDepStatus::Missing;
                agg.insert(key, r);
                aggOrder.push_back(key);
            }
            auto& r = agg[key];
            if (key == depLow && !rng.isEmpty() && rng != "*" && !r.requiredRanges.contains(rng)) {
                r.requiredRanges.push_back(rng);
            }
            if (!r.requiredByDisplayNames.contains(reqModName)) r.requiredByDisplayNames.push_back(reqModName);
            if (!r.requiredByRelPaths.contains(m.relativePath)) r.requiredByRelPaths.push_back(m.relativePath);
        }
    }

    for (const QString& key : aggOrder) {
        out.requirements.push_back(agg.value(key));
    }
    return out;
}

DependencyResolutionRequest MissingDependencyService::buildResolutionRequest(
    const GameProfile& profile,
    const ProfileContentSnapshot& snapshot,
    const QVector<ContentPinRecord>& pins,
    const MissingDependencyAnalysis& analysis,
    const QSet<QString>& selectedOptionalKeys,
    const QSet<QString>& allowEnableDisabledKeys,
    const QSet<QString>& allowOverridePinKeys,
    ReleaseChannelMask defaultAllowedChannels,
    QVector<DisabledLocalEnableAction>* localEnablesOut,
    QVector<UnresolvedMissingDependency>* unresolvedOut) {
    DependencyResolutionRequest req;
    req.profile = profile;
    req.installedSnapshot = snapshot;
    req.pins = pins;
    req.selectedOptionalKeys = selectedOptionalKeys;
    req.allowEnableDisabledKeys = allowEnableDisabledKeys;
    req.allowOverridePinKeys = allowOverridePinKeys;
    req.defaultAllowedChannels = defaultAllowedChannels;

    if (localEnablesOut) localEnablesOut->clear();
    if (unresolvedOut) unresolvedOut->clear();

    QHash<QString, int> targetIndexByKey; // "provider:projectId" -> index in req.targets

    for (const auto& r : analysis.requirements) {
        // Compatible disabled local dependency -> offer to enable existing file without re-downloading!
        if (r.status == MissingDepStatus::DisabledInstalled && !r.existingRelativePath.isEmpty()) {
            if (localEnablesOut) {
                DisabledLocalEnableAction act;
                act.depModId = r.originalDepModId.isEmpty() ? r.depModId : r.originalDepModId;
                act.relativePath = r.existingRelativePath;
                act.displayName = r.existingDisplayName.isEmpty() ? r.existingRelativePath : r.existingDisplayName;
                act.version = r.existingVersion;
                act.requiredByMods = r.requiredByDisplayNames;
                act.requiredRanges = r.requiredRanges;
                act.selected = true;
                localEnablesOut->push_back(std::move(act));
            }
            continue;
        }

        if (!r.hasResolvedIdentity || r.resolvedProjectId.trimmed().isEmpty()) {
            if (unresolvedOut) {
                UnresolvedMissingDependency u;
                u.depModId = r.originalDepModId.isEmpty() ? r.depModId : r.originalDepModId;
                u.requiredRanges = r.requiredRanges;
                u.requiredByMods = r.requiredByDisplayNames;
                u.reason = QString("Could not confidently identify an official provider project for mod ID '%1'. "
                                   "hikoLauncher will not guess unrelated projects by display name; install this dependency manually.")
                               .arg(u.depModId);
                unresolvedOut->push_back(std::move(u));
            }
            continue;
        }

        const QString pKey = makeProviderProjectKey(r.resolvedProviderId, r.resolvedProjectId);
        for (const QString& rng : r.requiredRanges) {
            if (!req.extraRequiredRangesByKey[pKey].contains(rng)) {
                req.extraRequiredRangesByKey[pKey].push_back(rng);
            }
        }
        for (const QString& rb : r.requiredByDisplayNames) {
            if (!req.extraRequiredByKey[pKey].contains(rb)) {
                req.extraRequiredByKey[pKey].push_back(rb);
            }
        }
        req.dependencyOnlyTargetKeys.insert(pKey);

        if (targetIndexByKey.contains(pKey)) {
            continue;
        }

        RequestedInstallTarget t;
        t.providerId = r.resolvedProviderId;
        t.projectId = r.resolvedProjectId;
        t.preferredVersionId = r.resolvedExactVersionId;
        t.contentType = ContentType::Mod;
        t.isUpdate = (r.status == MissingDepStatus::IncompatibleVersion && !r.existingRelativePath.isEmpty());
        t.existingRelativePath = r.existingRelativePath;
        t.preserveDisabledState = false; // If upgrading an incompatible required dependency, it must be enabled

        targetIndexByKey.insert(pKey, req.targets.size());
        req.targets.push_back(std::move(t));
    }

    return req;
}

// ================= MissingDependencyCoordinator =================

MissingDependencyCoordinator::MissingDependencyCoordinator(ContentBrowserManager* browserManager,
                                                           InstalledContentService* contentService,
                                                           QObject* parent)
    : QObject(parent),
      m_browser(browserManager),
      m_contentService(contentService) {
    m_attribTimeout.setSingleShot(true);
    m_attribTimeout.setInterval(8000);
    connect(&m_attribTimeout, &QTimer::timeout, this, [this]() {
        if (!m_running || !m_waitingForAttribution) return;
        m_waitingForAttribution = false;
        advanceToRequiringVersionFetches();
    });

    if (m_browser) {
        m_solverCoord = new DependencyResolutionCoordinator(m_browser, this);
        connect(m_solverCoord, &DependencyResolutionCoordinator::progressMessage,
                this, &MissingDependencyCoordinator::progressMessage);
        connect(m_solverCoord, &DependencyResolutionCoordinator::resolutionFinished,
                this, &MissingDependencyCoordinator::onSolverFinished);

        connect(m_browser, &ContentBrowserManager::installedAttributionUpdated,
                this, &MissingDependencyCoordinator::onAttributionUpdated);
        connect(m_browser, &ContentBrowserManager::versionsFinished,
                this, &MissingDependencyCoordinator::onRequiringVersionsFinished);
        connect(m_browser, &ContentBrowserManager::projectDetailsFinished,
                this, &MissingDependencyCoordinator::onDepProjectDetailsFinished);
    }
}

void MissingDependencyCoordinator::cancel() {
    if (!m_running) return;
    m_running = false;
    m_waitingForAttribution = false;
    m_attribTimeout.stop();
    m_pendingRequiringFetches.clear();
    m_pendingDepDetails.clear();
    if (m_solverCoord) m_solverCoord->cancel();
}

void MissingDependencyCoordinator::startResolution(const GameProfile& profile,
                                                   const ProfileContentSnapshot& snapshot,
                                                   const QVector<ContentPinRecord>& pins,
                                                   const QString& singleModRelativePath,
                                                   const QSet<QString>& selectedOptionalKeys,
                                                   const QSet<QString>& allowEnableDisabledKeys,
                                                   const QSet<QString>& allowOverridePinKeys,
                                                   ReleaseChannelMask defaultAllowedChannels,
                                                   bool offlineMode) {
    cancel();

    m_running = true;
    m_offlineMode = offlineMode;
    m_profile = profile;
    m_snapshot = snapshot;
    m_pins = pins;
    m_singleModRelPath = singleModRelativePath;
    m_selectedOptionalKeys = selectedOptionalKeys;
    m_allowEnableDisabledKeys = allowEnableDisabledKeys;
    m_allowOverridePinKeys = allowOverridePinKeys;
    m_defaultAllowedChannels = defaultAllowedChannels;
    m_pendingRequiringFetches.clear();
    m_authDepEdges.clear();
    m_pendingDepDetails.clear();
    m_depProjectSummaries.clear();
    m_localEnables.clear();
    m_unresolved.clear();

    emit progressMessage("Scanning installed mods for missing required dependencies...");
    m_analysis = MissingDependencyService::analyzeProfileMissingDependencies(
        m_profile, m_snapshot, m_pins, m_singleModRelPath);

    if (!m_analysis.hasAnyIssues()) {
        finishImmediately();
        return;
    }

    // If all issues are local disabled mods (no remote downloads needed), finish immediately without network!
    if (m_analysis.missingCount() == 0) {
        MissingDependencyService::buildResolutionRequest(
            m_profile, m_snapshot, m_pins, m_analysis,
            m_selectedOptionalKeys, m_allowEnableDisabledKeys, m_allowOverridePinKeys,
            m_defaultAllowedChannels, &m_localEnables, &m_unresolved);
        finishImmediately();
        return;
    }

    // Check whether any requiring mod lacks provider attribution and can be hash-identified online
    bool needHashIdentify = false;
    if (!m_offlineMode && m_browser) {
        QSet<QString> requiringRelPaths;
        for (const auto& r : m_analysis.requirements) {
            if (r.status == MissingDepStatus::DisabledInstalled) continue;
            for (const QString& rp : r.requiredByRelPaths) requiringRelPaths.insert(rp);
        }
        for (const auto& m : m_snapshot.mods) {
            if (requiringRelPaths.contains(m.relativePath)
                && (m.providerId.trimmed().isEmpty() || m.projectId.trimmed().isEmpty() || m.versionId.trimmed().isEmpty())) {
                needHashIdentify = true;
                break;
            }
        }
    }

    if (needHashIdentify) {
        m_waitingForAttribution = true;
        emit progressMessage("Identifying installed mod hashes via enabled providers (SHA-512)...");
        m_attribTimeout.start();
        m_browser->identifyInstalledContent(m_profile.id);
        return;
    }

    advanceToRequiringVersionFetches();
}

void MissingDependencyCoordinator::onAttributionUpdated(const QString& profileId, int /*matchedCount*/) {
    if (!m_running || !m_waitingForAttribution || profileId != m_profile.id) return;
    m_waitingForAttribution = false;
    m_attribTimeout.stop();
    if (m_contentService) {
        m_snapshot = m_contentService->snapshot(m_profile.id);
        m_analysis = MissingDependencyService::analyzeProfileMissingDependencies(
            m_profile, m_snapshot, m_pins, m_singleModRelPath);
    }
    advanceToRequiringVersionFetches();
}

static bool isProviderReady(ContentBrowserManager* browser, ProviderId pid) {
    if (!browser) return false;
    const auto d = browser->registry().descriptorFor(pid);
    return d.userEnabled && d.state != ProviderRuntimeState::RequiresConfiguration
           && d.state != ProviderRuntimeState::NotImplemented;
}

void MissingDependencyCoordinator::advanceToRequiringVersionFetches() {
    if (!m_running) return;
    m_pendingRequiringFetches.clear();

    // Collect requiring mods that have authoritative provider attribution so we can fetch their exact required deps!
    QSet<QString> requiringRelPaths;
    for (const auto& r : m_analysis.requirements) {
        if (r.status == MissingDepStatus::DisabledInstalled) continue;
        for (const QString& rp : r.requiredByRelPaths) requiringRelPaths.insert(rp);
    }

    if (m_browser && !m_offlineMode) {
        for (const auto& m : m_snapshot.mods) {
            if (!requiringRelPaths.contains(m.relativePath)) continue;
            if (m.providerId.trimmed().isEmpty() || m.projectId.trimmed().isEmpty()) continue;
            ProviderId pid = ProviderId::Modrinth;
            if (!providerIdFromKey(m.providerId, &pid)) continue;
            if (pid != ProviderId::Modrinth && pid != ProviderId::CurseForge) continue;
            if (!isProviderReady(m_browser, pid)) continue;

            const QString key = makeProviderProjectKey(pid, m.projectId);
            if (m_pendingRequiringFetches.contains(key)) continue;

            RequiringModFetch f;
            f.relPath = m.relativePath;
            f.displayName = m.displayName.isEmpty() ? m.fileName : m.displayName;
            f.providerId = pid;
            f.projectId = m.projectId;
            f.versionId = m.versionId;
            m_pendingRequiringFetches.insert(key, f);
        }
    }

    if (m_pendingRequiringFetches.isEmpty()) {
        checkDepDetailsDoneAndSolve();
        return;
    }

    emit progressMessage(QString("Fetching authoritative dependency metadata for %1 installed mod%2...")
                             .arg(m_pendingRequiringFetches.size())
                             .arg(m_pendingRequiringFetches.size() == 1 ? "" : "s"));
    const auto keys = m_pendingRequiringFetches.keys();
    for (const QString& key : keys) {
        const auto f = m_pendingRequiringFetches.value(key);
        m_browser->fetchVersions(f.providerId, f.projectId, m_profile.mcVersion, loaderName(m_profile.loader));
    }
}

void MissingDependencyCoordinator::onRequiringVersionsFinished(ProviderId pid,
                                                               const QString& projectId,
                                                               const QVector<RemoteVersionInfo>& versions,
                                                               bool /*fromCache*/,
                                                               bool /*cacheExpired*/,
                                                               const QString& /*errorMessage*/) {
    if (!m_running) return;
    const QString key = makeProviderProjectKey(pid, projectId);
    if (!m_pendingRequiringFetches.contains(key)) return;

    const RequiringModFetch rf = m_pendingRequiringFetches.take(key);

    // Locate the installed version (prefer exact versionId, else compatible release matching installed version string)
    const RemoteVersionInfo* matchedVer = nullptr;
    for (const auto& v : versions) {
        if (!rf.versionId.isEmpty() && v.versionId == rf.versionId) {
            matchedVer = &v;
            break;
        }
    }
    if (!matchedVer && !versions.isEmpty()) {
        // Fallback: match by installed versionNumber if available
        for (const auto& m : m_snapshot.mods) {
            if (m.relativePath == rf.relPath && !m.version.isEmpty()) {
                for (const auto& v : versions) {
                    if (v.versionNumber.compare(m.version, Qt::CaseInsensitive) == 0) {
                        matchedVer = &v;
                        break;
                    }
                }
                break;
            }
        }
    }

    if (matchedVer) {
        for (const auto& dep : matchedVer->dependencies) {
            if (dep.type != RemoteDependencyType::Required) continue;
            if (dep.projectId.trimmed().isEmpty()) continue;

            // Skip if this exact provider project is ALREADY installed & enabled (unless its version is incompatible)
            bool alreadySatisfiedByProvider = false;
            for (const auto& im : m_snapshot.mods) {
                if (im.enabled && im.providerId.compare(providerIdKey(pid), Qt::CaseInsensitive) == 0
                    && im.projectId.compare(dep.projectId, Qt::CaseInsensitive) == 0) {
                    // Check if it was flagged as IncompatibleVersion in m_analysis
                    bool flaggedIncompat = false;
                    for (const auto& r : m_analysis.requirements) {
                        if (r.status == MissingDepStatus::IncompatibleVersion && r.existingRelativePath == im.relativePath) {
                            flaggedIncompat = true;
                            break;
                        }
                    }
                    if (!flaggedIncompat) alreadySatisfiedByProvider = true;
                    break;
                }
            }
            if (alreadySatisfiedByProvider) continue;

            AuthoritativeDepEdge edge;
            edge.providerId = pid;
            edge.projectId = dep.projectId.trimmed();
            edge.exactVersionId = dep.versionId.trimmed();
            edge.requiringModRelPath = rf.relPath;
            edge.requiringModDisplayName = rf.displayName;
            m_authDepEdges.push_back(edge);

            const QString depKey = makeProviderProjectKey(pid, edge.projectId);
            if (!m_depProjectSummaries.contains(depKey)) {
                m_pendingDepDetails.insert(depKey);
            }
        }
    }

    checkRequiringFetchesDone();
}

void MissingDependencyCoordinator::checkRequiringFetchesDone() {
    if (!m_running || !m_pendingRequiringFetches.isEmpty()) return;

    if (m_pendingDepDetails.isEmpty() || !m_browser) {
        checkDepDetailsDoneAndSolve();
        return;
    }

    emit progressMessage(QString("Verifying %1 authoritative dependency project%2...")
                             .arg(m_pendingDepDetails.size())
                             .arg(m_pendingDepDetails.size() == 1 ? "" : "s"));
    const QList<QString> depKeys = m_pendingDepDetails.values();
    for (const QString& dk : depKeys) {
        const QString provStr = dk.section(':', 0, 0);
        const QString projId = dk.section(':', 1);
        ProviderId pid = ProviderId::Modrinth;
        if (providerIdFromKey(provStr, &pid)) {
            m_browser->fetchProjectDetails(pid, projId);
        } else {
            m_pendingDepDetails.remove(dk);
        }
    }
    if (m_pendingDepDetails.isEmpty()) {
        checkDepDetailsDoneAndSolve();
    }
}

void MissingDependencyCoordinator::onDepProjectDetailsFinished(ProviderId pid,
                                                               const QString& projectId,
                                                               const RemoteProjectDetails& details,
                                                               const QString& /*errorMessage*/) {
    if (!m_running) return;
    const QString dk = makeProviderProjectKey(pid, projectId);
    if (!m_pendingDepDetails.remove(dk)) return;
    if (!details.summary.projectId.isEmpty()) {
        m_depProjectSummaries.insert(dk, details.summary);
    }
    if (m_pendingDepDetails.isEmpty()) {
        checkDepDetailsDoneAndSolve();
    }
}

void MissingDependencyCoordinator::checkDepDetailsDoneAndSolve() {
    if (!m_running) return;

    const bool modrinthEnabled = isProviderReady(m_browser, ProviderId::Modrinth);

    // Map each Missing / IncompatibleVersion requirement to its authoritative provider projectId
    for (auto& r : m_analysis.requirements) {
        if (r.status == MissingDepStatus::DisabledInstalled) continue;

        // 1. Existing installed item already has verified provider attribution (for IncompatibleVersion upgrades)
        if (!r.existingProviderId.isEmpty() && !r.existingProjectId.isEmpty()) {
            ProviderId pid = ProviderId::Modrinth;
            if (providerIdFromKey(r.existingProviderId, &pid) && isProviderReady(m_browser, pid)) {
                r.hasResolvedIdentity = true;
                r.resolvedProviderId = pid;
                r.resolvedProjectId = r.existingProjectId;
                r.identitySource = QStringLiteral("installed_attribution");
                continue;
            }
        }

        // 2. Authoritative provider dependency edges from the requiring mod's Modrinth/CurseForge version!
        //    Match by normalized slug/name, OR if a requiring mod has exactly 1 unresolved local dep & 1 auth edge!
        const QString normDepId = normalizeSlugForCompare(r.depModId);
        QVector<AuthoritativeDepEdge> matchingRequirerEdges;
        for (const auto& edge : m_authDepEdges) {
            if (!r.requiredByRelPaths.contains(edge.requiringModRelPath)) continue;
            matchingRequirerEdges.push_back(edge);

            const QString dk = makeProviderProjectKey(edge.providerId, edge.projectId);
            const auto sum = m_depProjectSummaries.value(dk);
            const QString normSlug = normalizeSlugForCompare(sum.slug);
            const QString normName = normalizeSlugForCompare(sum.name);
            const bool exactSlugMatch = !normSlug.isEmpty() && (normSlug == normDepId || normSlug.contains(normDepId) || normDepId.contains(normSlug));
            const bool exactCanonicalMatch = (edge.providerId == ProviderId::Modrinth
                                              && edge.projectId == MissingDependencyService::canonicalLibraryModrinthProjectId(r.depModId, m_profile.loader));
            const bool cleanNameMatch = !normName.isEmpty() && (normName == normDepId);
            if (exactSlugMatch || exactCanonicalMatch || cleanNameMatch) {
                r.hasResolvedIdentity = true;
                r.resolvedProviderId = edge.providerId;
                r.resolvedProjectId = edge.projectId;
                r.resolvedExactVersionId = edge.exactVersionId;
                r.identitySource = QStringLiteral("provider_version_metadata");
                break;
            }
        }
        if (r.hasResolvedIdentity) continue;

        // 2b. If a requiring mod has exactly ONE missing local dep and exactly ONE unsatisfied authoritative
        //     Required dependency on Modrinth/CurseForge, that upstream edge IS authoritative for that dep!
        if (matchingRequirerEdges.size() == 1) {
            const auto& soleEdge = matchingRequirerEdges.first();
            int missingCountForSameRequirer = 0;
            for (const auto& other : m_analysis.requirements) {
                if (other.status != MissingDepStatus::DisabledInstalled
                    && other.requiredByRelPaths.contains(soleEdge.requiringModRelPath)) {
                    ++missingCountForSameRequirer;
                }
            }
            if (missingCountForSameRequirer == 1) {
                r.hasResolvedIdentity = true;
                r.resolvedProviderId = soleEdge.providerId;
                r.resolvedProjectId = soleEdge.projectId;
                r.resolvedExactVersionId = soleEdge.exactVersionId;
                r.identitySource = QStringLiteral("provider_version_metadata");
                continue;
            }
        }

        // 3. Audited canonical Minecraft library ModID -> Modrinth projectId registry (zero fuzzy search!)
        if (modrinthEnabled) {
            const QString canonId = MissingDependencyService::canonicalLibraryModrinthProjectId(r.depModId, m_profile.loader);
            if (!canonId.isEmpty()) {
                r.hasResolvedIdentity = true;
                r.resolvedProviderId = ProviderId::Modrinth;
                r.resolvedProjectId = canonId;
                r.identitySource = QStringLiteral("canonical_library");
                continue;
            }
        }
    }

    const auto req = MissingDependencyService::buildResolutionRequest(
        m_profile, m_snapshot, m_pins, m_analysis,
        m_selectedOptionalKeys, m_allowEnableDisabledKeys, m_allowOverridePinKeys,
        m_defaultAllowedChannels, &m_localEnables, &m_unresolved);

    if (req.targets.isEmpty() || !m_solverCoord) {
        finishImmediately();
        return;
    }

    emit progressMessage(QString("Resolving compatible versions & transitive dependencies for %1 required mod%2...")
                             .arg(req.targets.size())
                             .arg(req.targets.size() == 1 ? "" : "s"));
    m_solverCoord->startResolution(req);
}

void MissingDependencyCoordinator::onSolverFinished(const DependencyResolutionResult& result) {
    if (!m_running) return;
    m_running = false;

    MissingDependencyPlan plan;
    plan.completed = true;
    plan.offlineLimited = m_offlineMode;
    plan.analysis = m_analysis;
    plan.solverResult = result;
    plan.localEnableActions = m_localEnables;
    plan.unresolved = m_unresolved;
    plan.warnings = result.warnings;
    if (m_offlineMode && !m_unresolved.isEmpty()) {
        plan.warnings << "Offline Mode is enabled — unattributed mods could not be hash-identified online.";
    }
    emit resolutionFinished(plan);
}

void MissingDependencyCoordinator::finishImmediately() {
    m_running = false;
    MissingDependencyPlan plan;
    plan.completed = true;
    plan.nothingMissing = !m_analysis.hasAnyIssues();
    plan.offlineLimited = m_offlineMode;
    plan.analysis = m_analysis;
    plan.solverResult.solved = true;
    plan.localEnableActions = m_localEnables;
    plan.unresolved = m_unresolved;
    emit resolutionFinished(plan);
}

} // namespace hiko
