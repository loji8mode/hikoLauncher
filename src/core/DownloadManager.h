#pragma once

#include "Models.h"
#include "NetworkRetryPolicy.h"

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>

namespace hiko {

struct DownloadRequest {
    QString url;
    QString destPath;
    QString expectedSha1;       // Optional 40-hex lowercase SHA-1
    QString expectedSha512;     // Optional 128-hex lowercase SHA-512
    qint64 expectedSize = -1;   // Optional expected byte size (-1 if unknown)
    QString label;
    int maxRetries = 3;
    QList<QPair<QByteArray, QByteArray>> customHeaders; // Never logged
};

struct DownloadBatchProgress {
    int totalFiles = 0;
    int queuedNetworkFiles = 0;
    int completedFiles = 0;
    int skippedValidFiles = 0;
    int failedFiles = 0;
    qint64 downloadedBytes = 0;
    qint64 totalBytes = 0;
    double bytesPerSecond = 0.0;
    int etaSeconds = -1;
    QString currentLabel;
};

struct DownloadBatchResult {
    bool ok = false;
    bool cancelled = false;
    int downloadedCount = 0;
    int skippedValidCount = 0;
    int failedCount = 0;
    qint64 totalDownloadedBytes = 0;
    QStringList errors;
};

// Reusable bounded-concurrency asynchronous download queue with streaming SHA-1
// verification, atomic temp-file publishing, deduplication, retry, and cancellation (§7).
class DownloadManager : public QObject {
    Q_OBJECT
public:
    explicit DownloadManager(QObject* parent = nullptr);
    ~DownloadManager() override;

    static QString computeFileSha1(const QString& filePath, QString* errorOut = nullptr);
    static QString computeFileSha512(const QString& filePath, QString* errorOut = nullptr);
    static bool isFileValidOnDisk(const QString& filePath,
                                  const QString& expectedSha1,
                                  qint64 expectedSize = -1,
                                  const QString& expectedSha512 = QString());

    void setMaxConcurrent(int maxConcurrent);
    int maxConcurrent() const { return m_maxConcurrent; }
    void setRetryConfig(const NetworkRetryConfig& cfg) { m_retryConfig = cfg; }
    const NetworkRetryConfig& retryConfig() const { return m_retryConfig; }
    bool isRunning() const { return m_running; }

    // Deduplicates requests by destPath, skips already-valid files, and downloads missing/corrupt files asynchronously.
    void startBatch(const QVector<DownloadRequest>& requests, bool offlineMode = false);
    void cancel();

signals:
    void progressUpdated(const DownloadBatchProgress& progress);
    void batchFinished(const DownloadBatchResult& result);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    struct ActiveTransfer {
        DownloadRequest req;
        int attempt = 0;
        QString tempPath;
        QFile* file = nullptr;
        QNetworkReply* reply = nullptr;
        qint64 bytesReceived = 0;
    };

    void pumpQueue();
    void startTransfer(const DownloadRequest& req, int attempt);
    void handleTransferFinished(ActiveTransfer* transfer);
    void emitProgress(bool force = false);
    void finishIfDone();

    QNetworkAccessManager m_nam;
    int m_maxConcurrent = 4;
    bool m_running = false;
    bool m_cancelled = false;

    QQueue<DownloadRequest> m_pending;
    QVector<ActiveTransfer*> m_active;
    QVector<QTimer*> m_retryTimers;
    QSet<QString> m_inFlightDestinations;
    NetworkRetryConfig m_retryConfig;

    DownloadBatchProgress m_progress;
    qint64 m_completedNetworkBytes = 0;
    QStringList m_errors;
    QElapsedTimer m_batchTimer;
    QElapsedTimer m_progressEmitTimer;
};

} // namespace hiko
