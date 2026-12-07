#pragma once

#include "ContentProviderModels.h"
#include "DataPaths.h"
#include "ProviderCache.h"

#include <QHash>
#include <QObject>
#include <QVector>
#include <memory>

namespace hiko {

// Abstract interface implemented by each online/repository content provider inside hiko_core.
// Providers only implement capabilities supported by their upstream service; unsupported
// capabilities return an honest UnsupportedCapability error without crashing.
class IContentProvider : public QObject {
    Q_OBJECT
public:
    explicit IContentProvider(QObject* parent = nullptr) : QObject(parent) {}
    ~IContentProvider() override = default;

    virtual ProviderId id() const = 0;
    virtual ProviderDescriptor descriptor() const = 0;
    virtual bool supports(ProviderCapability cap) const {
        return descriptor().capabilities.testFlag(cap);
    }

    virtual void setOfflineMode(bool offline) = 0;
    virtual void setApiKey(const QString& apiKey) { Q_UNUSED(apiKey); }
    virtual bool hasApiKey() const { return false; }

    // Asynchronous operations (emit corresponding signals; never block GUI thread).
    virtual void search(const ProviderSearchQuery& query) = 0;
    virtual void cancelSearch() = 0;

    virtual void fetchProjectDetails(const QString& projectId, bool bypassCache = false) = 0;
    virtual void fetchVersions(const QString& projectId,
                               const QString& mcVersionFilter = QString(),
                               const QString& loaderFilter = QString(),
                               bool bypassCache = false) = 0;

    // Hash/fingerprint identification of locally installed files where supported.
    virtual void identifyInstalledFiles(const QString& profileId,
                                        const QVector<InstalledContentItem>& items) {
        Q_UNUSED(profileId);
        Q_UNUSED(items);
    }

    virtual void testConnection() = 0;

signals:
    void searchFinished(const ProviderSearchPage& page);
    void projectDetailsFinished(ProviderId providerId,
                                const QString& projectId,
                                const RemoteProjectDetails& details,
                                const QString& errorMessage);
    void versionsFinished(ProviderId providerId,
                          const QString& projectId,
                          const QVector<RemoteVersionInfo>& versions,
                          bool fromCache,
                          bool cacheExpired,
                          const QString& errorMessage);
    void filesIdentified(ProviderId providerId,
                         const QString& profileId,
                         const QVector<IdentifiedFileMatch>& matches);
    void connectionTestFinished(const ProviderConnectionTestResult& result);
    void stateChanged(ProviderId providerId);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);
};

// Conservative cross-provider project identity matcher (§12).
// Never merges projects solely by display name or slug.
class CanonicalIdentityMatcher {
public:
    // Normalizes GitHub/GitLab repository URLs to "github.com/owner/repo" (lowercase, no .git/trailing slash).
    static QString normalizeRepositoryUrl(const QString& rawUrl);

    // Groups results across providers ONLY when verified evidence matches (verified link table or
    // identical normalized upstream repository URL). Preserves provider-specific releases & order.
    static QVector<RemoteProjectSummary> mergeVerifiedMultiSource(const QVector<RemoteProjectSummary>& items,
                                                                  ProviderCache* cache = nullptr);

    // Returns the unique ordered list of providers backing a unified project card (primary first,
    // followed by each distinct alternateSource provider — never collapses into "+N" count badges).
    static QVector<ProviderId> uniqueProvidersForSummary(const RemoteProjectSummary& item);
    static QStringList formatProviderNames(const RemoteProjectSummary& item);
};

// Centralized typed registry managing all live & roadmap content providers,
// SQLite v4 persisted enable/priority settings, and owner-only 0600 secret storage.
class ContentProviderRegistry : public QObject {
    Q_OBJECT
public:
    ContentProviderRegistry(const DataPaths* paths,
                            ProviderCache* cache,
                            QObject* parent = nullptr);

    // Register a concrete provider implementation (takes QObject ownership via parent).
    void registerProvider(IContentProvider* provider);

    IContentProvider* provider(ProviderId id) const;
    QVector<IContentProvider*> searchCapableEnabledProviders() const;
    QVector<ProviderDescriptor> allProviderDescriptors() const;
    ProviderDescriptor descriptorFor(ProviderId id) const;

    bool setProviderEnabled(ProviderId id, bool enabled);
    bool setProviderPriority(ProviderId id, int priority);
    bool swapProviderPriorities(ProviderId a, ProviderId b);
    void resetToDefaults();

    void setOfflineMode(bool offline);
    bool isOfflineMode() const { return m_offlineMode; }

    // Secure local API key storage (0600 file; never logged or written to SQLite cache).
    bool setCurseForgeApiKey(const QString& apiKey, QString* errorOut = nullptr);
    bool hasCurseForgeApiKey() const;
    QString curseForgeApiKeyForAuth() const { return m_curseForgeApiKey; }
    QString maskedCurseForgeApiKey() const;
    QString redactSecrets(const QString& text) const;

signals:
    void providersChanged();
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    void initializeRoadmapDefaults();
    void loadPersistedConfigs();
    void loadSecrets();

    const DataPaths* m_paths = nullptr;
    ProviderCache* m_cache = nullptr;
    bool m_offlineMode = false;

    QHash<int, IContentProvider*> m_providers;
    QHash<int, ProviderDescriptor> m_descriptors;
    QString m_curseForgeApiKey;
};

} // namespace hiko
