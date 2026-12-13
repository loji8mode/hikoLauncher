#pragma once

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

namespace hiko {

// Shared bounded network retry policy (§6-§9).
// Covers transient DNS, connection, timeout, HTTP 429 (Retry-After), and 5xx failures
// with exponential backoff while strictly refusing to retry explicit cancellations,
// TLS certificate failures, or permanent 4xx errors.
struct NetworkRetryConfig {
    int maxRetries = 3;            // Up to 3 additional attempts (4 total)
    int baseDelayMs = 1000;        // 1s -> 2s -> 4s exponential backoff
    int maxDelayMs = 16000;        // Upper cap for exponential backoff
    int maxRetryAfterMs = 30000;   // Upper cap for server Retry-After header
    int transferTimeoutMs = 15000; // Per-attempt transfer timeout
};

struct RetryDecision {
    bool shouldRetry = false;
    int retryAfterMs = -1; // >= 0 if server supplied valid Retry-After header
    QString shortReason;
};

class NetworkRetryPolicy {
public:
    static RetryDecision classify(QNetworkReply::NetworkError netErr,
                                  int httpStatus,
                                  const QByteArray& retryAfterHeader = {},
                                  const QString& errorString = {});

    // Parse RFC 9110 Retry-After (delta-seconds or IMF-fixdate) -> milliseconds, or -1 if invalid/absent
    static int parseRetryAfterMs(const QByteArray& rawHeader);

    // Compute bounded backoff delay for retryAttempt1Based (1, 2, 3...)
    static int computeDelayMs(int retryAttempt1Based,
                              const NetworkRetryConfig& cfg,
                              int retryAfterMs = -1);

    // Strip query string, fragment, and userinfo before logging URLs (§8)
    static QString sanitizeUrlForLog(const QUrl& url);

    static QString formatRetryStatus(const QString& operationLabel,
                                     const QUrl& url,
                                     int retryAttempt1Based,
                                     int maxRetries,
                                     int delayMs,
                                     const QString& shortReason);
};

// Reusable cancellation-safe GET helper with bounded exponential backoff retries.
// Strictly for idempotent GET requests (metadata, manifests, JSON APIs).
class RetryingHttpGet : public QObject {
    Q_OBJECT
public:
    explicit RetryingHttpGet(QNetworkAccessManager* nam, QObject* parent = nullptr);
    ~RetryingHttpGet() override;

    void start(const QNetworkRequest& request,
               const QString& operationLabel,
               const NetworkRetryConfig& config = {},
               qint64 maxResponseBytes = 32LL * 1024 * 1024);

    void cancel();
    bool isActive() const { return m_active; }
    int attemptsMade() const { return m_attempt; }

signals:
    void retryScheduled(int retryAttempt, int maxRetries, int delayMs, const QString& statusMessage);
    void finished(bool ok,
                  const QByteArray& body,
                  int httpStatus,
                  QNetworkReply::NetworkError networkError,
                  const QString& errorMessage);

private:
    void launchAttempt();
    void onReplyFinished();

    QPointer<QNetworkAccessManager> m_nam;
    QNetworkRequest m_request;
    QString m_operationLabel;
    NetworkRetryConfig m_config;
    qint64 m_maxResponseBytes = 32LL * 1024 * 1024;

    QPointer<QNetworkReply> m_reply;
    QTimer m_backoffTimer;
    QByteArray m_buffer;
    bool m_active = false;
    bool m_cancelled = false;
    bool m_exceededLimit = false;
    int m_attempt = 0; // 0 = initial attempt, 1..maxRetries = retries
};

} // namespace hiko
