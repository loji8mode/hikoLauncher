#pragma once

#include "ContentBrowserManager.h"
#include "DependencyModels.h"
#include "DependencyResolver.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QVector>

namespace hiko {

enum class ContentUpdateStatus {
    UpToDate = 0,
    UpdateAvailable = 1,
    Pinned = 2,
    NoCompatibleUpdate = 3,
    BlockedByDependency = 4,
    UnknownSource = 5,
    ManualOnly = 6,
    DistributionRestricted = 7,
    UnavailableOffline = 8
};

inline QString contentUpdateStatusName(ContentUpdateStatus s) {
    switch (s) {
        case ContentUpdateStatus::UpToDate:               return "Up to Date";
        case ContentUpdateStatus::UpdateAvailable:        return "Update Available";
        case ContentUpdateStatus::Pinned:                 return "Pinned";
        case ContentUpdateStatus::NoCompatibleUpdate:     return "No Compatible Update";
        case ContentUpdateStatus::BlockedByDependency:    return "Blocked by Dependency";
        case ContentUpdateStatus::UnknownSource:          return "Unknown Source";
        case ContentUpdateStatus::ManualOnly:             return "Manual Only";
        case ContentUpdateStatus::DistributionRestricted: return "External Download Only";
        case ContentUpdateStatus::UnavailableOffline:     return "Unavailable Offline";
    }
    return "Unknown";
}

struct ContentUpdateEntry {
    InstalledContentItem installedItem;
    ContentPinRecord pin;
    ContentUpdateStatus status = ContentUpdateStatus::UnknownSource;

    ProviderId providerId = ProviderId::Modrinth;
    bool hasProviderIdentity = false;
    QString currentVersionDisplay;
    QString currentVersionId;

    bool hasNewerCompatible = false;
    RemoteVersionInfo latestEligibleVersion;
    RemoteVersionFile latestEligibleFile;
    QString changelog;
    qint64 downloadSizeBytes = -1;

    bool fromCache = false;
    qint64 checkedAtMs = 0;
    QString explanation;
    QString officialPageUrl;
};

struct ProfileUpdateReport {
    QString profileId;
    bool fromCache = false;
    bool offlineMode = false;
    qint64 checkedAtMs = 0;
    QVector<ContentUpdateEntry> entries;

    int updatableCount() const {
        int c = 0;
        for (const auto& e : entries) {
            if (e.status == ContentUpdateStatus::UpdateAvailable) ++c;
        }
        return c;
    }
    int pinnedCount() const {
        int c = 0;
        for (const auto& e : entries) {
            if (e.status == ContentUpdateStatus::Pinned) ++c;
        }
        return c;
    }
};

// Real compatible-content update discovery, persistent version pinning & release-channel service (§12-§16).
// Widget-free inside hiko_core. Feeds individual and bulk updates into DependencyResolver + ContentTransactionService.
class ContentUpdateService : public QObject {
    Q_OBJECT
public:
    ContentUpdateService(Database* db,
                         ProfileRepository* profileRepo,
                         InstalledContentService* contentService,
                         ContentBrowserManager* browserManager,
                         QObject* parent = nullptr);

    // Persistent version pinning & release channel preferences (SQLite v5 content_pins)
    QVector<ContentPinRecord> pinsForProfile(const QString& profileId) const;
    ContentPinRecord pinForItem(const QString& profileId,
                                LocalContentType type,
                                const QString& relativePath) const;
    bool pinItemVersion(const QString& profileId,
                        const InstalledContentItem& item,
                        bool excludeFromBulk = true);
    bool unpinItem(const QString& profileId,
                   LocalContentType type,
                   const QString& relativePath);
    bool setItemAllowedChannels(const QString& profileId,
                                const InstalledContentItem& item,
                                ReleaseChannelMask channels);

    ReleaseChannelMask defaultAllowedChannels() const { return m_defaultChannels; }
    void setDefaultAllowedChannels(ReleaseChannelMask mask);

    // Pure deterministic evaluator (used by both live async check & deterministic unit tests!)
    static ContentUpdateEntry evaluateItemUpdate(const GameProfile& profile,
                                                 const InstalledContentItem& item,
                                                 const ContentPinRecord& pin,
                                                 const QVector<RemoteVersionInfo>& availableVersions,
                                                 ReleaseChannelMask defaultChannels,
                                                 bool versionsAvailable,
                                                 bool fromCache,
                                                 qint64 checkedAtMs);

    // Async update discovery across Mods, Resource Packs, Shader Packs, and World-Specific Data Packs.
    void checkUpdatesForProfile(const QString& profileId, bool bypassCache = false);
    void cancelCheck();
    bool isChecking() const { return m_checking; }

    // Last report cached in memory or loaded from SQLite content_update_cache (for offline display with age)
    ProfileUpdateReport lastReportForProfile(const QString& profileId) const;
    ProfileUpdateReport loadCachedReportFromDb(const QString& profileId) const;

    // Build a unified DependencyResolutionRequest for 1 (individual) or N (bulk Update All) selected entries
    DependencyResolutionRequest buildUpdateResolutionRequest(const QString& profileId,
                                                             const QVector<ContentUpdateEntry>& selectedEntries,
                                                             const QSet<QString>& selectedOptionalKeys = {},
                                                             const QSet<QString>& allowEnableDisabledKeys = {}) const;

signals:
    void pinsChanged(const QString& profileId);
    void updateCheckProgress(const QString& profileId, const QString& statusText);
    void updateCheckFinished(const ProfileUpdateReport& report);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private slots:
    void onVersionsFinished(ProviderId providerId,
                            const QString& projectId,
                            const QVector<RemoteVersionInfo>& versions,
                            bool fromCache,
                            bool cacheExpired,
                            const QString& errorMessage);

private:
    void saveReportToDb(const ProfileUpdateReport& report);
    void finalizeCheckIfDone();
    void loadDefaultChannels();

    Database* m_db = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    InstalledContentService* m_contentService = nullptr;
    ContentBrowserManager* m_browser = nullptr;

    ReleaseChannelMask m_defaultChannels = ReleaseChannelFlag::Release;
    bool m_checking = false;
    QString m_activeProfileId;
    bool m_activeBypassCache = false;
    QVector<InstalledContentItem> m_activeItems;
    QHash<QString, ContentPinRecord> m_activePinsByRel;
    QSet<QString> m_pendingProjectKeys;
    QHash<QString, QVector<RemoteVersionInfo>> m_fetchedVersions;
    QHash<QString, bool> m_fetchedFromCache;
    QHash<QString, bool> m_fetchedOk;

    QHash<QString, ProfileUpdateReport> m_lastReports;
};

} // namespace hiko
