#pragma once

#include "ContentProvider.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>

namespace hiko {

// ================= GitHub Releases Provider =================
// Supports repository URLs ("https://github.com/owner/repo" or "owner/repo")
// for inspecting repository details and downloading release assets via GitHub REST API v3.
// Does NOT pretend to offer general structured Minecraft catalog search.
class GitHubProvider : public IContentProvider {
    Q_OBJECT
public:
    static constexpr const char* kBaseUrl = "https://api.github.com";

    explicit GitHubProvider(ProviderCache* cache, QObject* parent = nullptr);
    ~GitHubProvider() override;

    ProviderId id() const override { return ProviderId::GitHub; }
    ProviderDescriptor descriptor() const override;

    void setOfflineMode(bool offline) override { m_offlineMode = offline; }
    void setApiKey(const QString& token) override { m_token = token.trimmed(); }
    bool hasApiKey() const override { return !m_token.isEmpty(); }

    void search(const ProviderSearchQuery& query) override;
    void cancelSearch() override {}
    void fetchProjectDetails(const QString& repoSpec, bool bypassCache = false) override;
    void fetchVersions(const QString& repoSpec,
                       const QString& mcVersionFilter = QString(),
                       const QString& loaderFilter = QString(),
                       bool bypassCache = false) override;
    void testConnection() override;

    // Pure deterministic helpers exposed for unit testing
    static bool parseRepoIdentifier(const QString& input, QString* ownerOut, QString* repoOut, QString* errorOut = nullptr);
    static QUrl buildRepoUrl(const QString& owner, const QString& repo);
    static QUrl buildReleasesUrl(const QString& owner, const QString& repo, int perPage = 25);
    static RemoteProjectDetails parseRepoDetailsResponse(const QByteArray& json,
                                                         ContentType contentType = ContentType::Mod,
                                                         QString* errorOut = nullptr);
    static QVector<RemoteVersionInfo> parseReleasesResponse(const QByteArray& json,
                                                            const QString& canonicalRepoId,
                                                            QString* errorOut = nullptr);

private:
    QNetworkRequest makeRequest(const QUrl& url) const;

    ProviderCache* m_cache = nullptr;
    QNetworkAccessManager m_nam;
    QString m_token;
    bool m_offlineMode = false;
    bool m_destroying = false;
    ProviderRuntimeState m_state = ProviderRuntimeState::Available;
    QString m_statusMessage = "Ready for GitHub repository release URLs (no general MC search)";
    qint64 m_rateLimitResetMs = 0;
};

// ================= GitLab Releases Provider =================
// Supports GitLab repository URLs ("https://gitlab.com/group/project" or
// "https://gitlab.com/group/subgroup/project") via GitLab REST API v4.
class GitLabProvider : public IContentProvider {
    Q_OBJECT
public:
    static constexpr const char* kBaseUrl = "https://gitlab.com/api/v4";

    explicit GitLabProvider(ProviderCache* cache, QObject* parent = nullptr);
    ~GitLabProvider() override;

    ProviderId id() const override { return ProviderId::GitLab; }
    ProviderDescriptor descriptor() const override;

    void setOfflineMode(bool offline) override { m_offlineMode = offline; }
    void setApiKey(const QString& token) override { m_token = token.trimmed(); }
    bool hasApiKey() const override { return !m_token.isEmpty(); }

    void search(const ProviderSearchQuery& query) override;
    void cancelSearch() override {}
    void fetchProjectDetails(const QString& projectSpec, bool bypassCache = false) override;
    void fetchVersions(const QString& projectSpec,
                       const QString& mcVersionFilter = QString(),
                       const QString& loaderFilter = QString(),
                       bool bypassCache = false) override;
    void testConnection() override;

    // Pure deterministic helpers exposed for unit testing
    static bool parseProjectPath(const QString& input, QString* fullPathOut, QString* errorOut = nullptr);
    static QUrl buildProjectUrl(const QString& fullPath);
    static QUrl buildReleasesUrl(const QString& fullPath, int perPage = 25);
    static RemoteProjectDetails parseProjectDetailsResponse(const QByteArray& json,
                                                            ContentType contentType = ContentType::Mod,
                                                            QString* errorOut = nullptr);
    static QVector<RemoteVersionInfo> parseReleasesResponse(const QByteArray& json,
                                                            const QString& canonicalPath,
                                                            QString* errorOut = nullptr);

private:
    QNetworkRequest makeRequest(const QUrl& url) const;

    ProviderCache* m_cache = nullptr;
    QNetworkAccessManager m_nam;
    QString m_token;
    bool m_offlineMode = false;
    bool m_destroying = false;
    ProviderRuntimeState m_state = ProviderRuntimeState::Available;
    QString m_statusMessage = "Ready for GitLab project release URLs (no general MC search)";
    qint64 m_rateLimitResetMs = 0;
};

// ================= Direct HTTPS URL Source =================
// Validates user-supplied HTTPS file URLs and builds honest UnknownCompatibility
// install records routed through ContentInstallService (staging + local archive inspection).
class DirectUrlProvider : public IContentProvider {
    Q_OBJECT
public:
    explicit DirectUrlProvider(QObject* parent = nullptr);
    ~DirectUrlProvider() override = default;

    ProviderId id() const override { return ProviderId::DirectUrl; }
    ProviderDescriptor descriptor() const override;

    void setOfflineMode(bool offline) override { m_offlineMode = offline; }
    void search(const ProviderSearchQuery& query) override;
    void cancelSearch() override {}
    void fetchProjectDetails(const QString& urlSpec, bool bypassCache = false) override;
    void fetchVersions(const QString& urlSpec,
                       const QString& mcVersionFilter = QString(),
                       const QString& loaderFilter = QString(),
                       bool bypassCache = false) override;
    void testConnection() override;

    // Pure deterministic validation and artifact builders
    static bool validateDirectUrl(const QString& rawUrl,
                                  ContentType contentType,
                                  QString* normalizedUrlOut = nullptr,
                                  QString* safeFileNameOut = nullptr,
                                  QString* errorOut = nullptr);
    static bool buildDirectInstallArtifacts(const QString& rawUrl,
                                            ContentType contentType,
                                            RemoteProjectSummary* summaryOut,
                                            RemoteVersionInfo* versionOut,
                                            QString* errorOut = nullptr);

private:
    bool m_offlineMode = false;
};

} // namespace hiko
