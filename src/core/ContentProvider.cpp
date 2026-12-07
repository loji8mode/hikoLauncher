#include "ContentProvider.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <algorithm>

namespace hiko {

// ================= CanonicalIdentityMatcher =================

QString CanonicalIdentityMatcher::normalizeRepositoryUrl(const QString& rawUrl) {
    const QString trimmed = rawUrl.trimmed();
    if (trimmed.isEmpty()) return {};
    const QUrl u(trimmed);
    if (!u.isValid()) return {};
    const QString host = u.host().toLower();
    if (host != "github.com" && host != "www.github.com" &&
        host != "gitlab.com" && host != "www.gitlab.com") {
        return {};
    }
    const QString cleanHost = host.startsWith("www.") ? host.mid(4) : host;
    QString path = u.path();
    while (path.startsWith('/')) path.remove(0, 1);
    while (path.endsWith('/')) path.chop(1);
    if (path.endsWith(".git", Qt::CaseInsensitive)) path.chop(4);

    const QStringList parts = path.split('/', Qt::SkipEmptyParts);
    if (parts.size() < 2) return {};
    // Only owner/repo (ignore /issues, /tree/main, /releases suffixes)
    return cleanHost + "/" + parts[0].toLower() + "/" + parts[1].toLower();
}

QVector<RemoteProjectSummary> CanonicalIdentityMatcher::mergeVerifiedMultiSource(
    const QVector<RemoteProjectSummary>& items,
    ProviderCache* cache) {
    QVector<RemoteProjectSummary> merged;
    QHash<QString, int> repoKeyToIndex;
    QHash<QString, int> canonicalKeyToIndex;

    for (const auto& raw : items) {
        RemoteProjectSummary cur = raw;
        const QString normRepo = normalizeRepositoryUrl(cur.sourceRepoUrl);

        // 1. Check verified SQLite identity links first
        QString dbCanonicalKey;
        if (cache && !cur.projectId.isEmpty()) {
            const auto links = cache->findLinkedProjects(cur.providerId, cur.projectId);
            if (!links.isEmpty()) {
                dbCanonicalKey = links.first().canonicalKey;
            }
        }

        int existingIdx = -1;
        QString matchedEvidence;
        if (!dbCanonicalKey.isEmpty() && canonicalKeyToIndex.contains(dbCanonicalKey)) {
            existingIdx = canonicalKeyToIndex.value(dbCanonicalKey);
            matchedEvidence = "verified_link";
        } else if (!normRepo.isEmpty() && repoKeyToIndex.contains(normRepo)) {
            const int candIdx = repoKeyToIndex.value(normRepo);
            // Only merge across DIFFERENT providers and SAME content type!
            if (merged[candIdx].providerId != cur.providerId &&
                merged[candIdx].contentType == cur.contentType) {
                existingIdx = candIdx;
                matchedEvidence = "source_repo_url";
            }
        }

        if (existingIdx >= 0) {
            auto& target = merged[existingIdx];
            bool alreadyListed = (target.providerId == cur.providerId && target.projectId == cur.projectId);
            for (const auto& alt : target.alternateSources) {
                if (alt.providerId == cur.providerId && alt.projectId == cur.projectId) {
                    alreadyListed = true;
                    break;
                }
            }
            if (!alreadyListed) {
                RemoteAlternateSource alt;
                alt.providerId = cur.providerId;
                alt.projectId = cur.projectId;
                alt.websiteUrl = cur.websiteUrl;
                alt.evidenceType = matchedEvidence;
                target.alternateSources.push_back(alt);
            }
            if (cache && matchedEvidence == "source_repo_url" && !normRepo.isEmpty()) {
                const QString ckey = "repo:" + normRepo;
                cache->upsertIdentityLink({ckey, target.providerId, target.projectId, "source_repo_url", normRepo});
                cache->upsertIdentityLink({ckey, cur.providerId, cur.projectId, "source_repo_url", normRepo});
            }
            continue;
        }

        if (!dbCanonicalKey.isEmpty()) cur.canonicalKey = dbCanonicalKey;
        else if (!normRepo.isEmpty()) cur.canonicalKey = "repo:" + normRepo;
        else cur.canonicalKey = providerIdKey(cur.providerId) + ":" + cur.projectId;

        const int newIdx = merged.size();
        merged.push_back(cur);
        if (!normRepo.isEmpty() && !repoKeyToIndex.contains(normRepo)) {
            repoKeyToIndex.insert(normRepo, newIdx);
        }
        if (!dbCanonicalKey.isEmpty() && !canonicalKeyToIndex.contains(dbCanonicalKey)) {
            canonicalKeyToIndex.insert(dbCanonicalKey, newIdx);
        }
    }

    return merged;
}

QVector<ProviderId> CanonicalIdentityMatcher::uniqueProvidersForSummary(const RemoteProjectSummary& item) {
    QVector<ProviderId> result;
    result.push_back(item.providerId);
    for (const auto& alt : item.alternateSources) {
        if (!result.contains(alt.providerId)) {
            result.push_back(alt.providerId);
        }
    }
    return result;
}

QStringList CanonicalIdentityMatcher::formatProviderNames(const RemoteProjectSummary& item) {
    QStringList names;
    for (ProviderId pid : uniqueProvidersForSummary(item)) {
        names.push_back(providerDisplayName(pid));
    }
    return names;
}

// ================= ContentProviderRegistry =================

ContentProviderRegistry::ContentProviderRegistry(const DataPaths* paths,
                                                 ProviderCache* cache,
                                                 QObject* parent)
    : QObject(parent), m_paths(paths), m_cache(cache) {
    initializeRoadmapDefaults();
    loadPersistedConfigs();
    loadSecrets();
}

void ContentProviderRegistry::initializeRoadmapDefaults() {
    auto addDef = [&](ProviderId id, int prio, ProviderRuntimeState st, bool enabled,
                      const QString& types, const QString& status, const QString& notes,
                      ProviderCapabilities caps = ProviderCapability::None) {
        ProviderDescriptor d;
        d.id = id;
        d.key = providerIdKey(id);
        d.displayName = providerDisplayName(id);
        d.priority = prio;
        d.state = st;
        d.userEnabled = enabled;
        d.supportedTypesText = types;
        d.statusMessage = status;
        d.notes = notes;
        d.capabilities = caps;
        m_descriptors.insert(static_cast<int>(id), d);
    };

    addDef(ProviderId::Modrinth, 1, ProviderRuntimeState::Enabled, true,
           "Mods, Shaders, Resource Packs, Data Packs, Modpacks",
           "Ready (Official Modrinth API v2)",
           "Primary open Minecraft content API with SHA-512/SHA-1 verification and file identification.");
    addDef(ProviderId::CurseForge, 2, ProviderRuntimeState::RequiresConfiguration, true,
           "Mods, Shaders, Resource Packs, Data Packs, Worlds, Modpacks",
           "Requires personal CurseForge API key",
           "Legitimate CurseForge Core API v1 integration. Configure your own API key in Settings -> Content Sources.",
           ProviderCapability::RequiresApiKey);
    addDef(ProviderId::GitHub, 3, ProviderRuntimeState::Enabled, true,
           "Repository Releases (.jar / .zip)",
           "Ready (Repository Release Lookup)",
           "Inspects releases from an explicit GitHub repository URL. Local metadata is verified after download.");
    addDef(ProviderId::GitLab, 4, ProviderRuntimeState::Enabled, true,
           "Repository Releases (.jar / .zip)",
           "Ready (Repository Release Lookup)",
           "Inspects releases from an explicit GitLab repository URL. Local metadata is verified after download.");
    addDef(ProviderId::DirectUrl, 5, ProviderRuntimeState::Enabled, true,
           "Direct HTTPS Archive / JAR Import",
           "Ready (Direct HTTPS Import)",
           "Downloads an explicit HTTPS file URL and inspects it locally before installation.");
    addDef(ProviderId::LocalFiles, 6, ProviderRuntimeState::Enabled, true,
           "Local Mods, Packs, Worlds, Data Packs",
           "Active (InstalledContentService)",
           "Local filesystem management in each profile's isolated game directory.");

    // Honest roadmap providers (no unauthorized scraping; clearly marked Not Implemented)
    addDef(ProviderId::FTB, 7, ProviderRuntimeState::NotImplemented, false,
           "Modpacks (Planned)", "Not Implemented (Planned)",
           "Planned for future modpack milestone.");
    addDef(ProviderId::ATLauncher, 8, ProviderRuntimeState::NotImplemented, false,
           "Modpacks (Planned)", "Not Implemented (Planned)",
           "Planned for future modpack milestone.");
    addDef(ProviderId::Technic, 9, ProviderRuntimeState::NotImplemented, false,
           "Modpacks (Planned)", "Not Implemented (Planned)",
           "Planned for future modpack milestone.");
    addDef(ProviderId::Packwiz, 10, ProviderRuntimeState::NotImplemented, false,
           "packwiz Manifests (Planned)", "Not Implemented (Planned)",
           "Planned for future modpack milestone.");
    addDef(ProviderId::Hangar, 11, ProviderRuntimeState::NotImplemented, false,
           "Server Plugins (Planned)", "Not Implemented (Planned)",
           "Planned alongside real Local Dedicated Server hosting.");
    addDef(ProviderId::PlanetMinecraft, 12, ProviderRuntimeState::NotImplemented, false,
           "No official public download API", "Not Implemented (No Official API)",
           "hikoLauncher does not perform unauthorized website scraping.");
}

void ContentProviderRegistry::loadPersistedConfigs() {
    if (!m_cache) return;
    for (auto it = m_descriptors.begin(); it != m_descriptors.end(); ++it) {
        const auto stored = m_cache->loadProviderConfig(it.value().id);
        if (stored.found) {
            if (it.value().state != ProviderRuntimeState::NotImplemented) {
                it.value().userEnabled = stored.enabled;
            }
            if (stored.priority > 0) {
                it.value().priority = stored.priority;
            }
        }
    }
}

void ContentProviderRegistry::loadSecrets() {
    m_curseForgeApiKey.clear();

    // 1. Check owner-only local secrets file
    if (m_paths) {
        const QString path = m_paths->providerSecretsFilePath();
        if (QFileInfo::exists(path)) {
            QSettings s(path, QSettings::IniFormat);
            m_curseForgeApiKey = s.value("curseforge/api_key").toString().trimmed();
        }
    }
    // 2. Optional environment variable override (explicit user config only; never borrowed from other launchers)
    if (m_curseForgeApiKey.isEmpty()) {
        const QString envKey = qEnvironmentVariable("HIKO_CURSEFORGE_API_KEY").trimmed();
        if (!envKey.isEmpty()) m_curseForgeApiKey = envKey;
    }

    if (auto* cf = provider(ProviderId::CurseForge)) {
        cf->setApiKey(m_curseForgeApiKey);
    }
}

void ContentProviderRegistry::registerProvider(IContentProvider* prov) {
    if (!prov) return;
    prov->setParent(this);
    const int k = static_cast<int>(prov->id());
    m_providers.insert(k, prov);

    // Sync persisted userEnabled & priority onto registered descriptor
    ProviderDescriptor desc = prov->descriptor();
    if (m_descriptors.contains(k)) {
        desc.userEnabled = m_descriptors[k].userEnabled;
        desc.priority = m_descriptors[k].priority;
    }
    m_descriptors.insert(k, desc);

    prov->setOfflineMode(m_offlineMode);
    if (prov->id() == ProviderId::CurseForge && !m_curseForgeApiKey.isEmpty()) {
        prov->setApiKey(m_curseForgeApiKey);
    }

    connect(prov, &IContentProvider::logMessage, this, &ContentProviderRegistry::logMessage);
    connect(prov, &IContentProvider::stateChanged, this, [this](ProviderId id) {
        const int key = static_cast<int>(id);
        if (auto* p = m_providers.value(key, nullptr)) {
            ProviderDescriptor fresh = p->descriptor();
            if (m_descriptors.contains(key)) {
                fresh.userEnabled = m_descriptors[key].userEnabled;
                fresh.priority = m_descriptors[key].priority;
            }
            m_descriptors.insert(key, fresh);
        }
        emit providersChanged();
    });

    emit providersChanged();
}

IContentProvider* ContentProviderRegistry::provider(ProviderId id) const {
    return m_providers.value(static_cast<int>(id), nullptr);
}

ProviderDescriptor ContentProviderRegistry::descriptorFor(ProviderId id) const {
    const int k = static_cast<int>(id);
    ProviderDescriptor d = m_descriptors.value(k);
    if (auto* p = m_providers.value(k, nullptr)) {
        ProviderDescriptor live = p->descriptor();
        live.userEnabled = d.userEnabled;
        live.priority = d.priority;
        if (!live.userEnabled && live.state != ProviderRuntimeState::NotImplemented) {
            live.state = ProviderRuntimeState::Disabled;
        }
        return live;
    }
    if (!d.userEnabled && d.state != ProviderRuntimeState::NotImplemented) {
        d.state = ProviderRuntimeState::Disabled;
    }
    return d;
}

QVector<ProviderDescriptor> ContentProviderRegistry::allProviderDescriptors() const {
    QVector<ProviderDescriptor> list;
    list.reserve(m_descriptors.size());
    for (auto it = m_descriptors.constBegin(); it != m_descriptors.constEnd(); ++it) {
        list.push_back(descriptorFor(it.value().id));
    }
    std::sort(list.begin(), list.end(), [](const ProviderDescriptor& a, const ProviderDescriptor& b) {
        if (a.priority != b.priority) return a.priority < b.priority;
        return static_cast<int>(a.id) < static_cast<int>(b.id);
    });
    return list;
}

QVector<IContentProvider*> ContentProviderRegistry::searchCapableEnabledProviders() const {
    QVector<IContentProvider*> out;
    const auto descs = allProviderDescriptors();
    for (const auto& d : descs) {
        if (!d.userEnabled) continue;
        if (!d.capabilities.testFlag(ProviderCapability::Search)) continue;
        if (d.state == ProviderRuntimeState::RequiresConfiguration ||
            d.state == ProviderRuntimeState::Disabled ||
            d.state == ProviderRuntimeState::NotImplemented) {
            continue;
        }
        if (auto* p = provider(d.id)) out.push_back(p);
    }
    return out;
}

bool ContentProviderRegistry::setProviderEnabled(ProviderId id, bool enabled) {
    const int k = static_cast<int>(id);
    if (!m_descriptors.contains(k)) return false;
    if (m_descriptors[k].state == ProviderRuntimeState::NotImplemented) return false;
    m_descriptors[k].userEnabled = enabled;
    if (m_cache) m_cache->saveProviderConfig(id, enabled, m_descriptors[k].priority);
    emit providersChanged();
    return true;
}

bool ContentProviderRegistry::setProviderPriority(ProviderId id, int priority) {
    const int k = static_cast<int>(id);
    if (!m_descriptors.contains(k)) return false;
    m_descriptors[k].priority = qMax(1, priority);
    if (m_cache) m_cache->saveProviderConfig(id, m_descriptors[k].userEnabled, m_descriptors[k].priority);
    emit providersChanged();
    return true;
}

bool ContentProviderRegistry::swapProviderPriorities(ProviderId a, ProviderId b) {
    const int ka = static_cast<int>(a);
    const int kb = static_cast<int>(b);
    if (!m_descriptors.contains(ka) || !m_descriptors.contains(kb)) return false;
    std::swap(m_descriptors[ka].priority, m_descriptors[kb].priority);
    if (m_cache) {
        m_cache->saveProviderConfig(a, m_descriptors[ka].userEnabled, m_descriptors[ka].priority);
        m_cache->saveProviderConfig(b, m_descriptors[kb].userEnabled, m_descriptors[kb].priority);
    }
    emit providersChanged();
    return true;
}

void ContentProviderRegistry::resetToDefaults() {
    if (m_cache) m_cache->clearProviderConfigs();
    initializeRoadmapDefaults();
    // Re-sync registered live providers
    for (auto it = m_providers.constBegin(); it != m_providers.constEnd(); ++it) {
        ProviderDescriptor live = it.value()->descriptor();
        if (m_descriptors.contains(it.key())) {
            live.userEnabled = m_descriptors[it.key()].userEnabled;
            live.priority = m_descriptors[it.key()].priority;
        }
        m_descriptors.insert(it.key(), live);
    }
    emit providersChanged();
}

void ContentProviderRegistry::setOfflineMode(bool offline) {
    m_offlineMode = offline;
    for (auto* p : m_providers) {
        if (p) p->setOfflineMode(offline);
    }
}

bool ContentProviderRegistry::setCurseForgeApiKey(const QString& apiKey, QString* errorOut) {
    const QString trimmed = apiKey.trimmed();
    m_curseForgeApiKey = trimmed;

    if (m_paths) {
        const QString path = m_paths->providerSecretsFilePath();
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
            if (errorOut) *errorOut = "Unable to create secrets directory.";
            return false;
        }
        QSettings s(path, QSettings::IniFormat);
        if (trimmed.isEmpty()) {
            s.remove("curseforge/api_key");
        } else {
            s.setValue("curseforge/api_key", trimmed);
        }
        s.sync();
        // Restrict file permissions strictly to owner read/write (0600)
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }

    if (auto* cf = provider(ProviderId::CurseForge)) {
        cf->setApiKey(m_curseForgeApiKey);
    }
    emit logMessage(LogSeverity::Info, "Providers",
                    trimmed.isEmpty() ? "Cleared CurseForge API key."
                                      : "Updated CurseForge API key (stored with 0600 permissions; redacted from logs).");
    emit providersChanged();
    return true;
}

bool ContentProviderRegistry::hasCurseForgeApiKey() const {
    return !m_curseForgeApiKey.isEmpty();
}

QString ContentProviderRegistry::maskedCurseForgeApiKey() const {
    if (m_curseForgeApiKey.isEmpty()) return {};
    if (m_curseForgeApiKey.size() <= 8) return "••••••••";
    return m_curseForgeApiKey.left(4) + "••••••••" + m_curseForgeApiKey.right(4);
}

QString ContentProviderRegistry::redactSecrets(const QString& text) const {
    QString out = text;
    if (!m_curseForgeApiKey.isEmpty()) {
        out.replace(m_curseForgeApiKey, "[REDACTED_API_KEY]");
    }
    return out;
}

} // namespace hiko
