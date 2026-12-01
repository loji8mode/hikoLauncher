#pragma once

#include "DataPaths.h"
#include "MinecraftMetadata.h"
#include "Models.h"

#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QVector>
#include <functional>

namespace hiko {

enum class LoaderQueryState {
    Idle = 0,
    Loading,
    Ready,
    OfflineCached,
    Unsupported,
    Error
};

struct LoaderVersionInfo {
    LoaderType loader = LoaderType::Vanilla;
    QString mcVersion;
    QString version;            // Exact upstream version string
    bool stable = true;
    bool recommended = false;   // Set ONLY when upstream explicitly classifies as recommended
    bool latest = false;
    int minJavaMajor = 0;       // From upstream metadata when available
    QString intermediaryVersion;
    QString sourceUrl;          // Official profile JSON or installer artifact URL

    QString displayLabel() const;
};

struct LoaderVersionQueryResult {
    LoaderType loader = LoaderType::Vanilla;
    QString mcVersion;
    LoaderQueryState state = LoaderQueryState::Idle;
    QVector<LoaderVersionInfo> versions;
    QString statusMessage;
    QString lastUpdatedUtc;
};

// Unified asynchronous, cached, offline-capable Mod Loader metadata service (Milestone 2.3).
// 2.3A: Official Fabric Meta (https://meta.fabricmc.net/, https://maven.fabricmc.net/).
// 2.3B: Official Forge metadata & promotions (added in Milestone 2.3B).
// 2.3C: Official NeoForge Maven metadata (added in Milestone 2.3C).
class LoaderMetadataService : public QObject {
    Q_OBJECT
public:
    explicit LoaderMetadataService(const DataPaths* paths, QObject* parent = nullptr);
    ~LoaderMetadataService() override;

    // Pure deterministic parsers (directly unit-tested)
    static bool parseFabricLoaderListJson(const QByteArray& rawJson,
                                          const QString& mcVersion,
                                          QVector<LoaderVersionInfo>* out,
                                          QString* errorOut = nullptr);

    static QString fabricLoaderListUrl(const QString& mcVersion);
    static QString fabricProfileJsonUrl(const QString& mcVersion, const QString& loaderVersion);

    LoaderVersionQueryResult cachedVersions(LoaderType loader, const QString& mcVersion) const;
    void fetchVersionsForMinecraft(LoaderType loader,
                                   const QString& mcVersion,
                                   bool offlineMode,
                                   bool forceRefresh = false);

    bool isProfileOverlayCached(LoaderType loader,
                                const QString& mcVersion,
                                const QString& loaderVersion) const;

    bool loadCachedLoaderOverlay(LoaderType loader,
                                 const QString& mcVersion,
                                 const QString& loaderVersion,
                                 LoaderOverlayMetadata* out,
                                 QString* errorOut = nullptr) const;

    void fetchFabricProfileOverlay(const QString& mcVersion,
                                   const QString& loaderVersion,
                                   bool offlineMode,
                                   std::function<void(bool ok, const LoaderOverlayMetadata& ov, const QString& err)> callback);

    void cancelPendingOverlayRequest();

signals:
    void versionsUpdated(LoaderType loader, const QString& mcVersion, const LoaderVersionQueryResult& result);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    static QString cacheKey(LoaderType loader, const QString& mcVersion);
    QString loaderListCacheFile(LoaderType loader, const QString& mcVersion) const;
    bool loadLoaderListFromDisk(LoaderType loader,
                                const QString& mcVersion,
                                QVector<LoaderVersionInfo>* out,
                                QString* lastModifiedUtc = nullptr) const;
    void saveRawAtomically(const QString& filePath, const QByteArray& bytes) const;

    const DataPaths* m_paths = nullptr;
    QNetworkAccessManager m_nam;
    QHash<QString, LoaderVersionQueryResult> m_memoryCache;
    QHash<QString, QPointer<QNetworkReply>> m_inFlightListReplies;
    QPointer<QNetworkReply> m_inFlightOverlayReply;
};

} // namespace hiko
