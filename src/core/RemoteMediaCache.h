#pragma once

#include "DataPaths.h"

#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QString>

namespace hiko {

// Bounded, asynchronous remote icon & screenshot disk cache inside hiko_core (zero Qt6::Gui).
// Validates HTTPS URLs and image magic bytes, deduplicates in-flight downloads,
// enforces per-file and total cache size caps, and never blocks the UI thread.
class RemoteMediaCache : public QObject {
    Q_OBJECT
public:
    static constexpr qint64 kMaxSingleImageBytes = 4LL * 1024 * 1024;   // 4 MiB
    static constexpr qint64 kDefaultMaxCacheBytes = 64LL * 1024 * 1024; // 64 MiB
    static constexpr int kMaxConcurrent = 4;

    explicit RemoteMediaCache(const DataPaths* paths, QObject* parent = nullptr);
    ~RemoteMediaCache() override;

    // Returns absolute cached file path immediately if already cached on disk; empty otherwise.
    QString cachedPathForUrl(const QString& url) const;

    // Request async download if not cached; emits mediaReady(url, localPath) when available.
    void fetchImage(const QString& url, bool offlineMode = false);

    // Clear disk media cache.
    void clearCache();
    qint64 totalCacheBytes() const;

signals:
    void mediaReady(const QString& url, const QString& localPath);
    void mediaFailed(const QString& url, const QString& reason);

private:
    void pumpQueue();
    void startDownload(const QString& url);
    void enforceCacheBound();
    QString expectedBasePath(const QString& url) const;

    const DataPaths* m_paths = nullptr;
    QNetworkAccessManager m_nam;
    QQueue<QString> m_queue;
    QSet<QString> m_queuedOrActive;
    QSet<QNetworkReply*> m_activeReplies;
    bool m_destroying = false;
};

} // namespace hiko
