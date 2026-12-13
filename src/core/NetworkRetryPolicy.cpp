#include "NetworkRetryPolicy.h"

#include <QDateTime>
#include <QLocale>
#include <QTimeZone>

namespace hiko {

int NetworkRetryPolicy::parseRetryAfterMs(const QByteArray& rawHeader) {
    const QString s = QString::fromLatin1(rawHeader).trimmed();
    if (s.isEmpty()) return -1;

    bool ok = false;
    const qint64 secs = s.toLongLong(&ok);
    if (ok) {
        if (secs < 0) return 0;
        return static_cast<int>(qMin<qint64>(secs * 1000LL, 300000LL));
    }

    // IMF-fixdate (RFC 9110): e.g. "Sun, 06 Nov 1994 08:49:37 GMT"
    const QDateTime dt = QLocale::c().toDateTime(s, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'"));
    if (dt.isValid()) {
        const QDateTime utcDt(dt.date(), dt.time(), QTimeZone(0));
        const qint64 deltaMs = QDateTime::currentDateTimeUtc().msecsTo(utcDt);
        return static_cast<int>(qBound<qint64>(0, deltaMs, 300000LL));
    }
    return -1;
}

RetryDecision NetworkRetryPolicy::classify(QNetworkReply::NetworkError netErr,
                                           int httpStatus,
                                           const QByteArray& retryAfterHeader,
                                           const QString& errorString) {
    RetryDecision d;
    d.retryAfterMs = parseRetryAfterMs(retryAfterHeader);

    // 1. NEVER retry explicit cancellations or TLS certificate validation failures (§7)
    if (netErr == QNetworkReply::OperationCanceledError) {
        d.shouldRetry = false;
        d.shortReason = QStringLiteral("Cancelled");
        return d;
    }
    if (netErr == QNetworkReply::SslHandshakeFailedError) {
        d.shouldRetry = false;
        d.shortReason = QStringLiteral("TLS certificate verification failed");
        return d;
    }

    // 2. Check explicit HTTP status codes first when present
    if (httpStatus > 0) {
        if (httpStatus == 429) {
            d.shouldRetry = true;
            d.shortReason = QStringLiteral("HTTP 429 Too Many Requests");
            return d;
        }
        if (httpStatus == 408) {
            d.shouldRetry = true;
            d.shortReason = QStringLiteral("HTTP 408 Request Timeout");
            return d;
        }
        if (httpStatus >= 500 && httpStatus <= 599) {
            d.shouldRetry = true;
            d.shortReason = QString("HTTP %1 server error").arg(httpStatus);
            return d;
        }
        if (httpStatus >= 400 && httpStatus < 500) {
            d.shouldRetry = false;
            d.shortReason = QString("HTTP %1 client error").arg(httpStatus);
            return d;
        }
    }

    // 3. Classify transport / DNS / socket errors
    switch (netErr) {
        case QNetworkReply::NoError:
            d.shouldRetry = false;
            return d;

        case QNetworkReply::HostNotFoundError:
            d.shouldRetry = true;
            d.shortReason = QStringLiteral("DNS lookup failed");
            return d;

        case QNetworkReply::TimeoutError:
            d.shouldRetry = true;
            d.shortReason = QStringLiteral("Request timed out");
            return d;

        case QNetworkReply::RemoteHostClosedError:
            d.shouldRetry = true;
            d.shortReason = QStringLiteral("Connection reset by host");
            return d;

        case QNetworkReply::ConnectionRefusedError:
            d.shouldRetry = true;
            d.shortReason = QStringLiteral("Connection refused");
            return d;

        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::NetworkSessionFailedError:
        case QNetworkReply::BackgroundRequestNotAllowedError:
        case QNetworkReply::UnknownNetworkError:
        case QNetworkReply::ProxyConnectionRefusedError:
        case QNetworkReply::ProxyConnectionClosedError:
        case QNetworkReply::ProxyNotFoundError:
        case QNetworkReply::ProxyTimeoutError:
        case QNetworkReply::InternalServerError:
        case QNetworkReply::ServiceUnavailableError:
        case QNetworkReply::UnknownServerError:
            d.shouldRetry = true;
            d.shortReason = errorString.trimmed().isEmpty() ? QStringLiteral("Transient network failure") : errorString.trimmed();
            return d;

        default:
            d.shouldRetry = false;
            d.shortReason = errorString.trimmed().isEmpty() ? QStringLiteral("Network error") : errorString.trimmed();
            return d;
    }
}

int NetworkRetryPolicy::computeDelayMs(int retryAttempt1Based,
                                       const NetworkRetryConfig& cfg,
                                       int retryAfterMs) {
    const int attemptIdx = qMax(1, retryAttempt1Based) - 1;
    const int shift = qMin(attemptIdx, 6);
    const qint64 expDelay = static_cast<qint64>(qMax(0, cfg.baseDelayMs)) * (1LL << shift);
    const int boundedExp = static_cast<int>(qMin<qint64>(expDelay, qMax(0, cfg.maxDelayMs)));
    if (retryAfterMs >= 0) {
        const int boundedAfter = qMin(retryAfterMs, qMax(0, cfg.maxRetryAfterMs));
        return qMax(boundedExp, boundedAfter);
    }
    return boundedExp;
}

QString NetworkRetryPolicy::sanitizeUrlForLog(const QUrl& url) {
    if (!url.isValid()) return QStringLiteral("<invalid-url>");
    QString out = url.scheme() + "://" + url.host();
    if (url.port() > 0) out += ":" + QString::number(url.port());
    if (!url.path().isEmpty()) out += url.path();
    return out;
}

QString NetworkRetryPolicy::formatRetryStatus(const QString& operationLabel,
                                              const QUrl& url,
                                              int retryAttempt1Based,
                                              int maxRetries,
                                              int delayMs,
                                              const QString& shortReason) {
    const QString host = url.host().isEmpty() ? sanitizeUrlForLog(url) : url.host();
    const QString op = operationLabel.trimmed().isEmpty() ? QStringLiteral("Network request") : operationLabel.trimmed();
    const double secs = delayMs / 1000.0;
    return QString("%1: %2 (%3) — retrying (%4/%5 in %6s)...")
        .arg(op, host, shortReason)
        .arg(retryAttempt1Based)
        .arg(maxRetries)
        .arg(secs, 0, 'f', 1);
}

// ================= RetryingHttpGet =================

RetryingHttpGet::RetryingHttpGet(QNetworkAccessManager* nam, QObject* parent)
    : QObject(parent), m_nam(nam) {
    m_backoffTimer.setSingleShot(true);
    connect(&m_backoffTimer, &QTimer::timeout, this, &RetryingHttpGet::launchAttempt);
}

RetryingHttpGet::~RetryingHttpGet() {
    cancel();
}

void RetryingHttpGet::start(const QNetworkRequest& request,
                            const QString& operationLabel,
                            const NetworkRetryConfig& config,
                            qint64 maxResponseBytes) {
    cancel();
    m_request = request;
    m_operationLabel = operationLabel;
    m_config = config;
    m_maxResponseBytes = qMax<qint64>(1024, maxResponseBytes);
    m_attempt = 0;
    m_cancelled = false;
    m_exceededLimit = false;
    m_active = true;
    launchAttempt();
}

void RetryingHttpGet::cancel() {
    m_cancelled = true;
    m_active = false;
    m_backoffTimer.stop();
    if (m_reply) {
        QNetworkReply* r = m_reply;
        m_reply = nullptr;
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    m_buffer.clear();
}

void RetryingHttpGet::launchAttempt() {
    if (m_cancelled || !m_active || !m_nam) return;

    m_buffer.clear();
    m_exceededLimit = false;

    QNetworkRequest req = m_request;
    if (m_config.transferTimeoutMs > 0) {
        req.setTransferTimeout(m_config.transferTimeoutMs);
    }

    QNetworkReply* reply = m_nam->get(req);
    m_reply = reply;

    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
        if (m_reply != reply || m_cancelled) return;
        const QByteArray chunk = reply->readAll();
        if (m_buffer.size() + chunk.size() > m_maxResponseBytes) {
            m_exceededLimit = true;
            reply->abort();
            return;
        }
        m_buffer.append(chunk);
    });

    connect(reply, &QNetworkReply::finished, this, &RetryingHttpGet::onReplyFinished);
}

void RetryingHttpGet::onReplyFinished() {
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    if (!reply) return;

    if (m_cancelled) {
        reply->deleteLater();
        m_buffer.clear();
        return;
    }

    const QByteArray tail = reply->isOpen() ? reply->readAll() : QByteArray();
    if (!m_exceededLimit && (m_buffer.size() + tail.size() <= m_maxResponseBytes)) {
        m_buffer.append(tail);
    } else if (!tail.isEmpty()) {
        m_exceededLimit = true;
    }

    auto netErr = reply->error();
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray retryAfter = reply->rawHeader("Retry-After");
    const QString errStr = reply->errorString();
    reply->deleteLater();

    // Qt 6.4 reports transfer timeouts as OperationCanceledError; when neither cancelled nor size-limited, treat as TimeoutError.
    if (netErr == QNetworkReply::OperationCanceledError && !m_cancelled && !m_exceededLimit && m_config.transferTimeoutMs > 0) {
        netErr = QNetworkReply::TimeoutError;
    }

    if (m_exceededLimit) {
        m_active = false;
        m_buffer.clear();
        emit finished(false, {}, httpStatus, QNetworkReply::UnknownContentError,
                      QStringLiteral("Response exceeded maximum allowed size."));
        return;
    }

    if (netErr == QNetworkReply::NoError && (httpStatus == 0 || (httpStatus >= 200 && httpStatus < 300))) {
        m_active = false;
        const QByteArray okBody = m_buffer;
        m_buffer.clear();
        emit finished(true, okBody, httpStatus, QNetworkReply::NoError, {});
        return;
    }

    const RetryDecision decision = NetworkRetryPolicy::classify(netErr, httpStatus, retryAfter, errStr);
    if (decision.shouldRetry && m_attempt < m_config.maxRetries) {
        ++m_attempt;
        const int delayMs = NetworkRetryPolicy::computeDelayMs(m_attempt, m_config, decision.retryAfterMs);
        const QString statusMsg = NetworkRetryPolicy::formatRetryStatus(
            m_operationLabel, m_request.url(), m_attempt, m_config.maxRetries, delayMs, decision.shortReason);
        emit retryScheduled(m_attempt, m_config.maxRetries, delayMs, statusMsg);
        if (delayMs <= 0) {
            QTimer::singleShot(0, this, &RetryingHttpGet::launchAttempt);
        } else {
            m_backoffTimer.start(delayMs);
        }
        return;
    }

    m_active = false;
    m_buffer.clear();
    const QString finalErr = !errStr.trimmed().isEmpty() ? errStr.trimmed() : decision.shortReason;
    emit finished(false, {}, httpStatus, netErr, finalErr);
}

} // namespace hiko
