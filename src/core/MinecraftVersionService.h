#pragma once

#include "DataPaths.h"
#include "Database.h"
#include "Models.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QVector>

namespace hiko {

struct ManifestParseResult {
    QString latestRelease;
    QString latestSnapshot;
    QVector<MinecraftVersionEntry> versions;
};

// Real asynchronous Mojang Minecraft Java Edition version metadata service (§8, §9).
// Uses official version_manifest_v2.json with validated SQLite + file caching and safe offline fallback.
class MinecraftVersionService : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kMojangManifestUrl =
        "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";

    explicit MinecraftVersionService(Database* db, const DataPaths* paths, QObject* parent = nullptr);
    ~MinecraftVersionService() override;

    // Pure validator/parser (also unit-tested directly against valid & malformed payloads)
    static bool parseAndValidateManifest(const QByteArray& rawJson,
                                         ManifestParseResult* out,
                                         QString* errorOut = nullptr);

    // Load cached metadata from SQLite (falling back to cache JSON file if DB unavailable)
    bool loadFromCache();

    // Validate & replace cache atomically; preserves previous cache if validation fails
    bool ingestManifestJson(const QByteArray& rawJson,
                            const QString& sourceLabel,
                            QString* errorOut = nullptr);

    // Trigger asynchronous network refresh from Mojang (respects offline mode)
    void refresh(bool offlineMode = false, bool force = true);
    void cancelActiveFetch();
    void setOfflineState(bool offlineMode);

    // Override endpoint URL (useful for testing network errors/timeouts cleanly)
    void setManifestUrl(const QString& url) { m_manifestUrl = url; }
    QString manifestUrl() const { return m_manifestUrl; }

    const QVector<MinecraftVersionEntry>& versions() const { return m_versions; }
    const MinecraftVersionEntry* findVersion(const QString& id) const;

    QString latestRelease() const { return m_latestRelease; }
    QString latestSnapshot() const { return m_latestSnapshot; }
    QString lastFetchedAt() const { return m_lastFetchedAt; }
    MetadataFetchState state() const { return m_state; }
    QString lastError() const { return m_lastError; }
    QString statusSummary() const;
    bool hasCachedData() const { return !m_versions.isEmpty(); }
    bool isCacheFresh(int maxAgeSeconds = 6 * 3600) const;

signals:
    void versionsChanged();
    void stateChanged(MetadataFetchState state);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    bool saveToDatabase(const ManifestParseResult& parsed, const QString& timestampIso, QString* errorOut);
    void saveRawCacheFile(const QByteArray& rawJson);

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_activeReply;

    QString m_manifestUrl = QString::fromLatin1(kMojangManifestUrl);
    QVector<MinecraftVersionEntry> m_versions;
    QString m_latestRelease;
    QString m_latestSnapshot;
    QString m_lastFetchedAt;
    MetadataFetchState m_state = MetadataFetchState::Idle;
    QString m_lastError;
};

} // namespace hiko
