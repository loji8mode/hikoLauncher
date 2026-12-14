#include "MicrosoftAuthService.h"
#include "DirectoryOpener.h"
#include "NetworkRetryPolicy.h"

#include <QHostAddress>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimeZone>
#include <QUrlQuery>

#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

namespace hiko {

static QByteArray base64UrlEncodeNoPad(const QByteArray& raw) {
    QByteArray b64 = raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return b64;
}

MicrosoftAuthService::MicrosoftAuthService(SecretStore* secretStore, QObject* parent)
    : QObject(parent), m_secretStore(secretStore) {
    m_interactiveTimer.setSingleShot(true);
    m_interactiveTimer.setInterval(kInteractiveTimeoutMs);
    connect(&m_interactiveTimer, &QTimer::timeout, this, [this]() {
        if (m_busy && m_step == MicrosoftAuthStep::WaitingForBrowser) {
            finishError(MicrosoftAuthErrorKind::Timeout,
                        QStringLiteral("Microsoft sign-in timed out while waiting for browser confirmation. Please try again."));
        }
    });
}

MicrosoftAuthService::~MicrosoftAuthService() {
    cancelActiveOperation();
    resetTransientFlowState();
}

bool MicrosoftAuthService::isValidClientIdUuid(const QString& clientId) {
    static const QRegularExpression rx(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    return rx.match(clientId.trimmed()).hasMatch();
}

QString MicrosoftAuthService::effectiveClientId() const {
    if (isValidClientIdUuid(m_configuredClientId)) {
        return m_configuredClientId.trimmed();
    }
    const QString envId = qEnvironmentVariable("HIKO_MS_CLIENT_ID").trimmed();
    if (isValidClientIdUuid(envId)) {
        return envId;
    }
#ifdef HIKO_MS_CLIENT_ID
    const QString buildId = QStringLiteral(HIKO_MS_CLIENT_ID).trimmed();
    if (isValidClientIdUuid(buildId)) {
        return buildId;
    }
#endif
    return QString::fromLatin1(kRegisteredPublicClientId);
}

void MicrosoftAuthService::setConfiguredClientId(const QString& clientId) {
    m_configuredClientId = clientId.trimmed();
}

QByteArray MicrosoftAuthService::generatePkceCodeVerifier() {
    unsigned char buf[48];
    if (RAND_bytes(buf, sizeof(buf)) != 1) {
        return {};
    }
    QByteArray raw(reinterpret_cast<const char*>(buf), sizeof(buf));
    OPENSSL_cleanse(buf, sizeof(buf));
    QByteArray verifier = base64UrlEncodeNoPad(raw);
    SecretStore::secureZero(raw);
    return verifier; // 64 URL-safe ASCII chars (RFC 7636 requires 43..128)
}

QByteArray MicrosoftAuthService::computePkceCodeChallengeS256(const QByteArray& codeVerifier) {
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(codeVerifier.constData()),
           static_cast<size_t>(codeVerifier.size()),
           digest);
    return base64UrlEncodeNoPad(QByteArray(reinterpret_cast<const char*>(digest), SHA256_DIGEST_LENGTH));
}

QString MicrosoftAuthService::generateOAuthState() {
    unsigned char buf[24];
    if (RAND_bytes(buf, sizeof(buf)) != 1) {
        return {};
    }
    QString hex = QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(buf), sizeof(buf)).toHex());
    OPENSSL_cleanse(buf, sizeof(buf));
    return hex;
}

bool MicrosoftAuthService::constantTimeEquals(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size() || a.isEmpty()) return false;
    return CRYPTO_memcmp(a.constData(), b.constData(), static_cast<size_t>(a.size())) == 0;
}

QUrl MicrosoftAuthService::buildAuthorizeUrl(const QString& authorizeEndpoint,
                                             const QString& clientId,
                                             const QString& redirectUri,
                                             const QString& state,
                                             const QByteArray& codeChallenge) {
    QUrl url(authorizeEndpoint);
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("client_id"), clientId);
    q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    q.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    q.addQueryItem(QStringLiteral("response_mode"), QStringLiteral("query"));
    q.addQueryItem(QStringLiteral("scope"), QStringLiteral("XboxLive.signin offline_access"));
    q.addQueryItem(QStringLiteral("state"), state);
    q.addQueryItem(QStringLiteral("code_challenge"), QString::fromLatin1(codeChallenge));
    q.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    q.addQueryItem(QStringLiteral("prompt"), QStringLiteral("select_account"));
    url.setQuery(q);
    return url;
}

QString MicrosoftAuthService::describeXboxXErr(qint64 xerr, MicrosoftAuthErrorKind* kindOut) {
    switch (xerr) {
        case 2148916233LL:
            if (kindOut) *kindOut = MicrosoftAuthErrorKind::XboxNoProfile;
            return QStringLiteral(
                "This Microsoft account does not have an Xbox Live profile yet. "
                "Sign in at https://xbox.com once to create a free Xbox profile, then retry.");
        case 2148916235LL:
            if (kindOut) *kindOut = MicrosoftAuthErrorKind::XboxRegionUnavailable;
            return QStringLiteral("Xbox Live is not available in this account's country or region.");
        case 2148916236LL:
        case 2148916237LL:
            if (kindOut) *kindOut = MicrosoftAuthErrorKind::XboxAgeVerificationRequired;
            return QStringLiteral("This Microsoft account requires adult age verification on the Xbox website before signing in.");
        case 2148916238LL:
            if (kindOut) *kindOut = MicrosoftAuthErrorKind::XboxChildAccountFamilyRequired;
            return QStringLiteral(
                "This is a child account and must be added to a Microsoft Family by an adult before Minecraft can sign in.");
        default:
            if (kindOut) *kindOut = MicrosoftAuthErrorKind::OAuthError;
            return QStringLiteral("Xbox Live authorization rejected the sign-in request (XErr %1).").arg(xerr);
    }
}

bool MicrosoftAuthService::parseEntitlementsPayload(const QByteArray& jsonBytes) {
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
    if (!doc.isObject()) return false;
    const QJsonArray items = doc.object().value(QStringLiteral("items")).toArray();
    for (const QJsonValue& v : items) {
        const QString name = v.toObject().value(QStringLiteral("name")).toString().trimmed().toLower();
        if (name == QStringLiteral("product_minecraft") || name == QStringLiteral("game_minecraft")) {
            return true;
        }
    }
    return false;
}

bool MicrosoftAuthService::parseProfilePayload(const QByteArray& jsonBytes,
                                               QString* uuidOut,
                                               QString* usernameOut,
                                               QString* skinUrlOut,
                                               QString* skinVariantOut,
                                               QString* capeUrlOut,
                                               QString* capeAliasOut) {
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes);
    if (!doc.isObject()) return false;
    const QJsonObject obj = doc.object();
    const QString id = obj.value(QStringLiteral("id")).toString().trimmed().toLower().remove('-');
    const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
    static const QRegularExpression uuidRx(QStringLiteral("^[0-9a-f]{32}$"));
    if (!uuidRx.match(id).hasMatch() || name.isEmpty()) {
        return false;
    }
    if (uuidOut) *uuidOut = id;
    if (usernameOut) *usernameOut = name;

    QString skinUrl;
    QString skinVariant = QStringLiteral("classic");
    const QJsonArray skins = obj.value(QStringLiteral("skins")).toArray();
    for (const QJsonValue& sv : skins) {
        const QJsonObject so = sv.toObject();
        const QString state = so.value(QStringLiteral("state")).toString().trimmed().toUpper();
        if (state == QStringLiteral("ACTIVE") || skinUrl.isEmpty()) {
            const QString u = so.value(QStringLiteral("url")).toString().trimmed();
            if (!u.isEmpty()) {
                skinUrl = u;
                const QString var = so.value(QStringLiteral("variant")).toString().trimmed().toLower();
                skinVariant = (var == QStringLiteral("slim")) ? QStringLiteral("slim") : QStringLiteral("classic");
                if (state == QStringLiteral("ACTIVE")) break;
            }
        }
    }
    if (skinUrlOut) *skinUrlOut = skinUrl;
    if (skinVariantOut) *skinVariantOut = skinVariant;

    QString capeUrl;
    QString capeAlias;
    const QJsonArray capes = obj.value(QStringLiteral("capes")).toArray();
    for (const QJsonValue& cv : capes) {
        const QJsonObject co = cv.toObject();
        if (co.value(QStringLiteral("state")).toString().trimmed().toUpper() == QStringLiteral("ACTIVE")) {
            capeUrl = co.value(QStringLiteral("url")).toString().trimmed();
            capeAlias = co.value(QStringLiteral("alias")).toString().trimmed();
            break;
        }
    }
    if (capeUrlOut) *capeUrlOut = capeUrl;
    if (capeAliasOut) *capeAliasOut = capeAlias;
    return true;
}

void MicrosoftAuthService::setStep(MicrosoftAuthStep step, const QString& detail) {
    m_step = step;
    emit stepChanged(step, detail.isEmpty() ? microsoftAuthStepLabel(step) : detail);
}

void MicrosoftAuthService::stopCallbackServer() {
    m_interactiveTimer.stop();
    if (m_callbackServer) {
        m_callbackServer->close();
        m_callbackServer->deleteLater();
        m_callbackServer = nullptr;
    }
}

void MicrosoftAuthService::resetTransientFlowState() {
    stopCallbackServer();
    if (m_activeReply) {
        m_activeReply->abort();
        m_activeReply->deleteLater();
        m_activeReply = nullptr;
    }
    SecretStore::secureZero(m_codeVerifier);
    m_expectedState.clear();
    m_redirectUri.clear();
    m_activeAuthorizeUrl.clear();
    m_pendingResult.wipeSecrets();
    m_pendingResult = MicrosoftAuthResult{};
    m_targetAccountId.clear();
    m_busy = false;
}

bool MicrosoftAuthService::startInteractiveLogin(const QString& reauthAccountId,
                                                 bool openSystemBrowser,
                                                 QString* errorOut) {
    if (m_busy) {
        if (errorOut) *errorOut = QStringLiteral("A Microsoft authentication flow is already in progress.");
        return false;
    }

    const QString clientId = effectiveClientId();
    if (!isValidClientIdUuid(clientId)) {
        const QString msg = QStringLiteral(
            "Microsoft OAuth Client ID is not configured for this build.\n\n"
            "hikoLauncher does not embed third-party or official Minecraft Launcher client IDs. "
            "Register a hikoLauncher application in Microsoft Entra, submit it to Mojang's Java Edition "
            "Game Service API review (docs/MICROSOFT_APP_REGISTRATION.md), and set HIKO_MS_CLIENT_ID.");
        if (errorOut) *errorOut = msg;
        emit logMessage(LogSeverity::Warning, QStringLiteral("Auth"), msg);
        MicrosoftAuthResult res;
        res.ok = false;
        res.errorKind = MicrosoftAuthErrorKind::MissingClientId;
        res.errorMessage = msg;
        res.existingAccountId = reauthAccountId;
        QTimer::singleShot(0, this, [this, res]() { emit authenticationFinished(res); });
        return false;
    }

    resetTransientFlowState();
    m_busy = true;
    m_targetAccountId = reauthAccountId;
    m_pendingResult.existingAccountId = reauthAccountId;
    m_pendingResult.credentialStorageMode =
        (m_secretStore && m_secretStore->isPersistent()) ? QStringLiteral("keyring") : QStringLiteral("session_only");

    m_codeVerifier = generatePkceCodeVerifier();
    m_expectedState = generateOAuthState();
    if (m_codeVerifier.isEmpty() || m_expectedState.isEmpty()) {
        resetTransientFlowState();
        if (errorOut) *errorOut = QStringLiteral("Cryptographic random generator failed while preparing PKCE.");
        return false;
    }

    // Bind strictly to IPv4 loopback on an ephemeral port (RFC 8252 native public client)
    m_callbackServer = new QTcpServer(this);
    if (!m_callbackServer->listen(QHostAddress::LocalHost, 0)) {
        const QString err = QStringLiteral("Could not bind local OAuth callback listener on 127.0.0.1: %1")
                                .arg(m_callbackServer->errorString());
        resetTransientFlowState();
        if (errorOut) *errorOut = err;
        return false;
    }
    connect(m_callbackServer, &QTcpServer::newConnection, this, &MicrosoftAuthService::handleLoopbackConnection);

    m_redirectUri = QStringLiteral("http://127.0.0.1:%1/oauth/callback").arg(m_callbackServer->serverPort());
    const QByteArray challenge = computePkceCodeChallengeS256(m_codeVerifier);
    m_activeAuthorizeUrl = buildAuthorizeUrl(m_endpoints.authorizeUrl, clientId, m_redirectUri, m_expectedState, challenge);

    setStep(MicrosoftAuthStep::WaitingForBrowser,
            QStringLiteral("Waiting for Microsoft sign-in in your system browser (127.0.0.1:%1)…")
                .arg(m_callbackServer->serverPort()));
    emit logMessage(LogSeverity::Info, QStringLiteral("Auth"),
                    QStringLiteral("Started Microsoft OAuth 2.0 + PKCE loopback listener on 127.0.0.1:%1.")
                        .arg(m_callbackServer->serverPort()));
    emit browserUrlReady(m_activeAuthorizeUrl);

    if (openSystemBrowser) {
        DirectoryOpener::openExternalUrl(m_activeAuthorizeUrl);
    }

    m_interactiveTimer.start();
    return true;
}

void MicrosoftAuthService::cancelActiveOperation() {
    if (!m_busy) return;
    const QString target = m_targetAccountId;
    resetTransientFlowState();
    setStep(MicrosoftAuthStep::Cancelled);
    emit logMessage(LogSeverity::Info, QStringLiteral("Auth"), QStringLiteral("Microsoft authentication cancelled by user."));
    MicrosoftAuthResult res;
    res.ok = false;
    res.errorKind = MicrosoftAuthErrorKind::Cancelled;
    res.errorMessage = QStringLiteral("Microsoft sign-in was cancelled.");
    res.existingAccountId = target;
    emit authenticationFinished(res);
}

void MicrosoftAuthService::handleLoopbackConnection() {
    while (m_callbackServer && m_callbackServer->hasPendingConnections()) {
        QTcpSocket* sock = m_callbackServer->nextPendingConnection();
        if (!sock) continue;
        if (!sock->peerAddress().isLoopback()) {
            sock->abort();
            sock->deleteLater();
            continue;
        }
        auto buf = std::make_shared<QByteArray>();
        connect(sock, &QTcpSocket::readyRead, this, [this, sock, buf]() {
            if (!sock) return;
            buf->append(sock->read(8192 - buf->size()));
            if (buf->size() >= 8192 && !buf->contains("\r\n\r\n")) {
                sock->write("HTTP/1.1 413 Payload Too Large\r\nConnection: close\r\n\r\n");
                sock->disconnectFromHost();
                return;
            }
            if (buf->contains("\r\n\r\n")) {
                handleOAuthCallbackRequest(sock, *buf);
            }
        });
        connect(sock, &QTcpSocket::disconnected, sock, &QTcpSocket::deleteLater);
    }
}

static void sendCallbackHtml(QTcpSocket* sock, int statusCode, const QString& title, const QString& bodyMsg) {
    if (!sock) return;
    const QByteArray html = QStringLiteral(
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>%1</title>"
        "<style>body{font-family:sans-serif;background:#181b20;color:#e6edf3;display:flex;"
        "align-items:center;justify-content:center;height:100vh;margin:0;}"
        ".card{background:#222730;padding:28px 34px;border-radius:12px;max-width:440px;text-align:center;"
        "box-shadow:0 8px 30px rgba(0,0,0,.35);}</style></head>"
        "<body><div class=\"card\"><h2>%1</h2><p>%2</p></div></body></html>")
        .arg(title.toHtmlEscaped(), bodyMsg.toHtmlEscaped())
        .toUtf8();
    const QByteArray statusLine = (statusCode == 200)
                                      ? QByteArray("HTTP/1.1 200 OK\r\n")
                                      : QByteArray("HTTP/1.1 400 Bad Request\r\n");
    QByteArray resp = statusLine
                      + "Content-Type: text/html; charset=utf-8\r\n"
                      + "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n"
                      + "Cache-Control: no-store\r\n"
                      + "X-Content-Type-Options: nosniff\r\n"
                      + "Connection: close\r\n"
                      + "Content-Length: " + QByteArray::number(html.size()) + "\r\n\r\n"
                      + html;
    sock->write(resp);
    sock->flush();
    sock->disconnectFromHost();
}

void MicrosoftAuthService::handleOAuthCallbackRequest(QTcpSocket* sock, const QByteArray& rawRequest) {
    const int eol = rawRequest.indexOf("\r\n");
    if (eol <= 0) {
        sendCallbackHtml(sock, 400, QStringLiteral("Invalid Request"), QStringLiteral("Malformed OAuth callback."));
        return;
    }
    const QList<QByteArray> parts = rawRequest.left(eol).split(' ');
    if (parts.size() < 2 || parts[0] != "GET") {
        sendCallbackHtml(sock, 400, QStringLiteral("Invalid Method"), QStringLiteral("Only GET callbacks are accepted."));
        return;
    }
    const QUrl reqUrl(QStringLiteral("http://127.0.0.1") + QString::fromUtf8(parts[1]));
    if (reqUrl.path() != QStringLiteral("/oauth/callback")) {
        sendCallbackHtml(sock, 400, QStringLiteral("Not Found"), QStringLiteral("Unknown callback path."));
        return;
    }

    const QUrlQuery query(reqUrl);
    const QString state = query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
    const QString error = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
    const QString errorDesc = query.queryItemValue(QStringLiteral("error_description"), QUrl::FullyDecoded);
    const QString code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);

    // Strictly validate OAuth state with constant-time compare (CSRF protection)
    if (!constantTimeEquals(state.toUtf8(), m_expectedState.toUtf8())) {
        sendCallbackHtml(sock, 400, QStringLiteral("Sign-in Rejected"),
                         QStringLiteral("OAuth state verification failed. Return to hikoLauncher and retry."));
        stopCallbackServer();
        finishError(MicrosoftAuthErrorKind::StateMismatch,
                    QStringLiteral("OAuth state mismatch detected — sign-in aborted for security."));
        return;
    }

    stopCallbackServer();

    if (!error.isEmpty()) {
        sendCallbackHtml(sock, 200, QStringLiteral("Sign-in Cancelled"),
                         QStringLiteral("You may close this browser tab and return to hikoLauncher."));
        if (error == QStringLiteral("access_denied")) {
            finishError(MicrosoftAuthErrorKind::Cancelled,
                        QStringLiteral("Microsoft sign-in was denied or cancelled in the browser."));
        } else {
            finishError(MicrosoftAuthErrorKind::OAuthError,
                        QStringLiteral("Microsoft sign-in returned error '%1'%2.")
                            .arg(error, errorDesc.isEmpty() ? QString() : (QStringLiteral(": ") + errorDesc)));
        }
        return;
    }

    if (code.trimmed().isEmpty()) {
        sendCallbackHtml(sock, 400, QStringLiteral("Missing Code"),
                         QStringLiteral("No authorization code was returned. Return to hikoLauncher and try again."));
        finishError(MicrosoftAuthErrorKind::InvalidResponse,
                    QStringLiteral("Microsoft OAuth callback did not contain an authorization code."));
        return;
    }

    sendCallbackHtml(sock, 200, QStringLiteral("Sign-in Received"),
                     QStringLiteral("hikoLauncher is completing your Minecraft authentication. You can close this browser tab."));
    exchangeAuthorizationCode(code);
}

QNetworkReply* MicrosoftAuthService::sendFormPost(const QUrl& url, const QByteArray& formBody) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("hikoLauncher/0.6.0 (Linux; Qt6)"));
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(kHttpTimeoutMs);
    QNetworkReply* reply = m_nam.post(req, formBody);
    m_activeReply = reply;
    return reply;
}

QNetworkReply* MicrosoftAuthService::sendJsonPost(const QUrl& url, const QByteArray& jsonBody, const QByteArray& bearerToken) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("hikoLauncher/0.6.0 (Linux; Qt6)"));
    req.setRawHeader("Accept", "application/json");
    if (!bearerToken.isEmpty()) {
        req.setRawHeader("Authorization", QByteArray("Bearer ") + bearerToken);
    }
    req.setTransferTimeout(kHttpTimeoutMs);
    QNetworkReply* reply = m_nam.post(req, jsonBody);
    m_activeReply = reply;
    return reply;
}

QNetworkReply* MicrosoftAuthService::sendBearerGet(const QUrl& url, const QByteArray& bearerToken) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("hikoLauncher/0.6.0 (Linux; Qt6)"));
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("Authorization", QByteArray("Bearer ") + bearerToken);
    req.setTransferTimeout(kHttpTimeoutMs);
    QNetworkReply* reply = m_nam.get(req);
    m_activeReply = reply;
    return reply;
}

void MicrosoftAuthService::exchangeAuthorizationCode(const QString& authCode) {
    setStep(MicrosoftAuthStep::ExchangingCode);
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), effectiveClientId());
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("code"), authCode);
    form.addQueryItem(QStringLiteral("redirect_uri"), m_redirectUri);
    form.addQueryItem(QStringLiteral("code_verifier"), QString::fromLatin1(m_codeVerifier));
    form.addQueryItem(QStringLiteral("scope"), QStringLiteral("XboxLive.signin offline_access"));

    QByteArray body = form.toString(QUrl::FullyEncoded).toUtf8();
    SecretStore::secureZero(m_codeVerifier);

    QNetworkReply* reply = sendFormPost(QUrl(m_endpoints.tokenUrl), body);
    SecretStore::secureZero(body);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        if (!m_busy) return;

        if (netErr != QNetworkReply::NoError && httpStatus == 0) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Could not contact Microsoft token endpoint: %1").arg(errStr));
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        const QByteArray msAccess = obj.value(QStringLiteral("access_token")).toString().toUtf8();
        const QByteArray msRefresh = obj.value(QStringLiteral("refresh_token")).toString().toUtf8();
        if (httpStatus != 200 || msAccess.isEmpty()) {
            const QString oauthErr = obj.value(QStringLiteral("error")).toString();
            const QString oauthDesc = obj.value(QStringLiteral("error_description")).toString();
            finishError(MicrosoftAuthErrorKind::OAuthError,
                        QStringLiteral("Microsoft token exchange failed (HTTP %1%2%3).")
                            .arg(httpStatus)
                            .arg(oauthErr.isEmpty() ? QString() : QStringLiteral(", ") + oauthErr)
                            .arg(oauthDesc.isEmpty() ? QString() : QStringLiteral(": ") + oauthDesc.left(180)));
            return;
        }
        m_pendingResult.msRefreshToken = msRefresh;
        stepXboxLiveAuthenticate(msAccess);
    });
}

bool MicrosoftAuthService::startSilentRefresh(const QString& accountId, QString* errorOut) {
    if (m_busy) {
        if (errorOut) *errorOut = QStringLiteral("An authentication operation is already running.");
        return false;
    }
    if (!m_secretStore) {
        if (errorOut) *errorOut = QStringLiteral("Credential store is unavailable.");
        return false;
    }
    if (!hasConfiguredClientId()) {
        if (errorOut) *errorOut = QStringLiteral("Microsoft OAuth Client ID is not configured.");
        return false;
    }
    QByteArray refreshTok;
    if (!m_secretStore->loadSecret(accountId, QString::fromLatin1(kSecretKeyMsRefresh), &refreshTok) || refreshTok.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("No stored Microsoft refresh token found. Please reauthenticate.");
        return false;
    }

    resetTransientFlowState();
    m_busy = true;
    m_targetAccountId = accountId;
    m_pendingResult.existingAccountId = accountId;
    m_pendingResult.credentialStorageMode =
        m_secretStore->isPersistent() ? QStringLiteral("keyring") : QStringLiteral("session_only");
    m_pendingResult.msRefreshToken = refreshTok;
    exchangeRefreshToken(refreshTok);
    SecretStore::secureZero(refreshTok);
    return true;
}

void MicrosoftAuthService::exchangeRefreshToken(const QByteArray& refreshToken) {
    setStep(MicrosoftAuthStep::RefreshingToken);
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), effectiveClientId());
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    form.addQueryItem(QStringLiteral("refresh_token"), QString::fromUtf8(refreshToken));
    form.addQueryItem(QStringLiteral("scope"), QStringLiteral("XboxLive.signin offline_access"));

    QByteArray body = form.toString(QUrl::FullyEncoded).toUtf8();
    QNetworkReply* reply = sendFormPost(QUrl(m_endpoints.tokenUrl), body);
    SecretStore::secureZero(body);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        if (!m_busy) return;

        if (netErr != QNetworkReply::NoError && httpStatus == 0) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Could not refresh Microsoft session: %1").arg(errStr));
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        const QByteArray msAccess = obj.value(QStringLiteral("access_token")).toString().toUtf8();
        const QByteArray newRefresh = obj.value(QStringLiteral("refresh_token")).toString().toUtf8();
        if (httpStatus != 200 || msAccess.isEmpty()) {
            finishError(MicrosoftAuthErrorKind::TokenExpiredOrRevoked,
                        QStringLiteral("Microsoft session expired or was revoked (HTTP %1). Please sign in again.").arg(httpStatus));
            return;
        }
        if (!newRefresh.isEmpty()) {
            SecretStore::secureZero(m_pendingResult.msRefreshToken);
            m_pendingResult.msRefreshToken = newRefresh;
        }
        stepXboxLiveAuthenticate(msAccess);
    });
}

void MicrosoftAuthService::stepXboxLiveAuthenticate(const QByteArray& msAccessToken) {
    setStep(MicrosoftAuthStep::AuthenticatingXboxLive);
    QJsonObject props;
    props.insert(QStringLiteral("AuthMethod"), QStringLiteral("RPS"));
    props.insert(QStringLiteral("SiteName"), QStringLiteral("user.auth.xboxlive.com"));
    props.insert(QStringLiteral("RpsTicket"), QStringLiteral("d=") + QString::fromUtf8(msAccessToken));

    QJsonObject root;
    root.insert(QStringLiteral("Properties"), props);
    root.insert(QStringLiteral("RelyingParty"), QStringLiteral("http://auth.xboxlive.com"));
    root.insert(QStringLiteral("TokenType"), QStringLiteral("JWT"));

    QByteArray body = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = sendJsonPost(QUrl(m_endpoints.xblAuthenticateUrl), body);
    SecretStore::secureZero(body);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        if (!m_busy) return;

        if (netErr != QNetworkReply::NoError && httpStatus == 0) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Could not reach Xbox Live authentication service: %1").arg(errStr));
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        const QByteArray xblToken = obj.value(QStringLiteral("Token")).toString().toUtf8();
        if (httpStatus != 200 || xblToken.isEmpty()) {
            finishError(MicrosoftAuthErrorKind::OAuthError,
                        QStringLiteral("Xbox Live authentication failed (HTTP %1).").arg(httpStatus));
            return;
        }
        stepXstsAuthorize(xblToken);
    });
}

void MicrosoftAuthService::stepXstsAuthorize(const QByteArray& xblToken) {
    setStep(MicrosoftAuthStep::AuthorizingXsts);
    QJsonObject props;
    props.insert(QStringLiteral("SandboxId"), QStringLiteral("RETAIL"));
    props.insert(QStringLiteral("UserTokens"), QJsonArray{QString::fromUtf8(xblToken)});

    QJsonObject root;
    root.insert(QStringLiteral("Properties"), props);
    root.insert(QStringLiteral("RelyingParty"), QStringLiteral("rp://api.minecraftservices.com/"));
    root.insert(QStringLiteral("TokenType"), QStringLiteral("JWT"));

    QByteArray body = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = sendJsonPost(QUrl(m_endpoints.xstsAuthorizeUrl), body);
    SecretStore::secureZero(body);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        if (!m_busy) return;

        if (netErr != QNetworkReply::NoError && httpStatus == 0) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Could not reach Xbox XSTS authorization service: %1").arg(errStr));
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        if (httpStatus != 200) {
            if (obj.contains(QStringLiteral("XErr"))) {
                const qint64 xerr = static_cast<qint64>(obj.value(QStringLiteral("XErr")).toDouble());
                MicrosoftAuthErrorKind kind = MicrosoftAuthErrorKind::OAuthError;
                const QString msg = describeXboxXErr(xerr, &kind);
                finishError(kind, msg);
                return;
            }
            finishError(MicrosoftAuthErrorKind::OAuthError,
                        QStringLiteral("Xbox XSTS authorization failed (HTTP %1).").arg(httpStatus));
            return;
        }

        const QByteArray xstsToken = obj.value(QStringLiteral("Token")).toString().toUtf8();
        const QJsonArray xui = obj.value(QStringLiteral("DisplayClaims")).toObject().value(QStringLiteral("xui")).toArray();
        const QString uhs = xui.isEmpty() ? QString() : xui.first().toObject().value(QStringLiteral("uhs")).toString();
        const QString xid = xui.isEmpty() ? QString() : xui.first().toObject().value(QStringLiteral("xid")).toString();
        if (xstsToken.isEmpty() || uhs.isEmpty()) {
            finishError(MicrosoftAuthErrorKind::InvalidResponse,
                        QStringLiteral("Xbox XSTS response was missing required user hash or token."));
            return;
        }
        m_pendingResult.xuid = xid;
        stepMinecraftLogin(uhs, xstsToken);
    });
}

void MicrosoftAuthService::stepMinecraftLogin(const QString& uhs, const QByteArray& xstsToken) {
    setStep(MicrosoftAuthStep::AuthenticatingMinecraft);
    QJsonObject root;
    root.insert(QStringLiteral("identityToken"), QStringLiteral("XBL3.0 x=%1;%2").arg(uhs, QString::fromUtf8(xstsToken)));

    QByteArray body = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = sendJsonPost(QUrl(m_endpoints.mcLoginWithXboxUrl), body);
    SecretStore::secureZero(body);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        if (!m_busy) return;

        if (netErr != QNetworkReply::NoError && httpStatus == 0) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Could not reach Minecraft Services login endpoint: %1").arg(errStr));
            return;
        }
        if (httpStatus == 403) {
            finishError(MicrosoftAuthErrorKind::AppApprovalRequired403,
                        QStringLiteral(
                            "Minecraft Services returned HTTP 403 (Invalid App Registration).\n\n"
                            "Your configured Microsoft OAuth Client ID has not yet been approved by Mojang for "
                            "the Minecraft: Java Edition Game Service API. Follow docs/MICROSOFT_APP_REGISTRATION.md "
                            "to complete Mojang's official application review."));
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(payload).object();
        const QByteArray mcToken = obj.value(QStringLiteral("access_token")).toString().toUtf8();
        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toInteger(86400);
        if (httpStatus != 200 || mcToken.isEmpty()) {
            finishError(MicrosoftAuthErrorKind::OAuthError,
                        QStringLiteral("Minecraft Services authentication failed (HTTP %1).").arg(httpStatus));
            return;
        }

        const qint64 nowSec = QDateTime::currentSecsSinceEpoch();
        m_pendingResult.mcAccessToken = mcToken;
        m_pendingResult.mcTokenExpiresEpochSec = nowSec + qMax<qint64>(60, expiresIn);
        m_pendingResult.tokenExpiresAtIso =
            QDateTime::fromSecsSinceEpoch(m_pendingResult.mcTokenExpiresEpochSec, QTimeZone(0)).toString(Qt::ISODate);
        stepCheckEntitlements(mcToken);
    });
}

void MicrosoftAuthService::stepCheckEntitlements(const QByteArray& mcAccessToken) {
    setStep(MicrosoftAuthStep::CheckingEntitlements);
    QNetworkReply* reply = sendBearerGet(QUrl(m_endpoints.mcEntitlementsUrl), mcAccessToken);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        if (!m_busy) return;

        if (netErr != QNetworkReply::NoError && httpStatus == 0) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Could not verify Minecraft: Java Edition entitlements: %1").arg(errStr));
            return;
        }
        if (httpStatus != 200) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Minecraft entitlements check failed (HTTP %1).").arg(httpStatus));
            return;
        }

        m_pendingResult.ownsMinecraftJava = parseEntitlementsPayload(payload);
        if (!m_pendingResult.ownsMinecraftJava) {
            finishError(MicrosoftAuthErrorKind::NoMinecraftEntitlement,
                        QStringLiteral(
                            "This Microsoft account does not own Minecraft: Java Edition (no product_minecraft / "
                            "game_minecraft entitlement returned). hikoLauncher does not bypass entitlement checks."));
            return;
        }
        stepFetchProfile(m_pendingResult.mcAccessToken);
    });
}

void MicrosoftAuthService::stepFetchProfile(const QByteArray& mcAccessToken) {
    setStep(MicrosoftAuthStep::FetchingProfile);
    QNetworkReply* reply = sendBearerGet(QUrl(m_endpoints.mcProfileUrl), mcAccessToken);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto netErr = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        if (!m_busy) return;

        if (netErr != QNetworkReply::NoError && httpStatus == 0) {
            finishError(MicrosoftAuthErrorKind::NetworkOrServiceError,
                        QStringLiteral("Could not fetch official Minecraft profile: %1").arg(errStr));
            return;
        }
        if (httpStatus == 404) {
            finishError(MicrosoftAuthErrorKind::NoMinecraftEntitlement,
                        QStringLiteral("No Minecraft: Java Edition profile exists for this Microsoft account."));
            return;
        }
        if (httpStatus != 200 ||
            !parseProfilePayload(payload,
                                 &m_pendingResult.minecraftUuid,
                                 &m_pendingResult.username,
                                 &m_pendingResult.officialSkinUrl,
                                 &m_pendingResult.officialSkinVariant,
                                 &m_pendingResult.officialCapeUrl,
                                 &m_pendingResult.officialCapeAlias)) {
            finishError(MicrosoftAuthErrorKind::InvalidResponse,
                        QStringLiteral("Minecraft Services returned an invalid profile response (HTTP %1).").arg(httpStatus));
            return;
        }

        finishSuccess();
    });
}

void MicrosoftAuthService::finishError(MicrosoftAuthErrorKind kind, const QString& message) {
    const QString target = m_targetAccountId;
    resetTransientFlowState();
    setStep(MicrosoftAuthStep::Failed, message);
    emit logMessage(LogSeverity::Warning, QStringLiteral("Auth"), message);
    MicrosoftAuthResult res;
    res.ok = false;
    res.errorKind = kind;
    res.errorMessage = message;
    res.existingAccountId = target;
    emit authenticationFinished(res);
}

void MicrosoftAuthService::finishSuccess() {
    MicrosoftAuthResult out = m_pendingResult;
    out.ok = true;
    out.errorKind = MicrosoftAuthErrorKind::None;
    out.authState = (m_secretStore && m_secretStore->isPersistent())
                        ? MicrosoftAccountAuthState::Authenticated
                        : MicrosoftAccountAuthState::SessionOnly;
    resetTransientFlowState();
    setStep(MicrosoftAuthStep::Completed);
    emit logMessage(LogSeverity::Info, QStringLiteral("Auth"),
                    QStringLiteral("Authenticated Microsoft account '%1' [uuid=%2, storage=%3].")
                        .arg(out.username, out.minecraftUuid.left(8), out.credentialStorageMode));
    emit authenticationFinished(out);
    out.wipeSecrets();
}

bool MicrosoftAuthService::persistAccountTokens(const QString& accountId,
                                                const MicrosoftAuthResult& res,
                                                QString* errorOut) {
    if (!m_secretStore) {
        if (errorOut) *errorOut = QStringLiteral("Credential store is unavailable.");
        return false;
    }
    if (accountId.trimmed().isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid account ID.");
        return false;
    }
    if (!res.msRefreshToken.isEmpty()) {
        if (!m_secretStore->storeSecret(accountId, QString::fromLatin1(kSecretKeyMsRefresh), res.msRefreshToken, errorOut)) {
            return false;
        }
    }
    if (!res.mcAccessToken.isEmpty()) {
        if (!m_secretStore->storeSecret(accountId, QString::fromLatin1(kSecretKeyMcAccess), res.mcAccessToken, errorOut)) {
            return false;
        }
    }
    const QByteArray expBytes = QByteArray::number(res.mcTokenExpiresEpochSec);
    if (!m_secretStore->storeSecret(accountId, QString::fromLatin1(kSecretKeyMcExpires), expBytes, errorOut)) {
        return false;
    }
    return true;
}

bool MicrosoftAuthService::loadValidMinecraftAccessToken(const QString& accountId,
                                                         QByteArray* accessTokenOut,
                                                         bool* needsRefreshOut,
                                                         QString* errorOut) const {
    if (accessTokenOut) accessTokenOut->clear();
    if (needsRefreshOut) *needsRefreshOut = false;
    if (!m_secretStore) {
        if (errorOut) *errorOut = QStringLiteral("Credential store is unavailable.");
        return false;
    }
    QByteArray expBytes;
    const bool hasExp = m_secretStore->loadSecret(accountId, QString::fromLatin1(kSecretKeyMcExpires), &expBytes);
    const qint64 expSec = hasExp ? expBytes.toLongLong() : 0;
    const qint64 nowSec = QDateTime::currentSecsSinceEpoch();

    QByteArray tok;
    if (!m_secretStore->loadSecret(accountId, QString::fromLatin1(kSecretKeyMcAccess), &tok, errorOut) || tok.isEmpty()) {
        if (needsRefreshOut) *needsRefreshOut = true;
        return false;
    }
    if (expSec > 0 && nowSec + kTokenRefreshSkewSec >= expSec) {
        SecretStore::secureZero(tok);
        if (needsRefreshOut) *needsRefreshOut = true;
        if (errorOut) *errorOut = QStringLiteral("Minecraft session token expired and needs refresh.");
        return false;
    }
    if (accessTokenOut) *accessTokenOut = tok;
    SecretStore::secureZero(tok);
    return true;
}

bool MicrosoftAuthService::hasRefreshToken(const QString& accountId) const {
    if (!m_secretStore) return false;
    QByteArray tok;
    const bool ok = m_secretStore->loadSecret(accountId, QString::fromLatin1(kSecretKeyMsRefresh), &tok) && !tok.isEmpty();
    SecretStore::secureZero(tok);
    return ok;
}

void MicrosoftAuthService::clearAccountSecrets(const QString& accountId) {
    if (!m_secretStore || accountId.trimmed().isEmpty()) return;
    m_secretStore->deleteScope(accountId, {
        QString::fromLatin1(kSecretKeyMsRefresh),
        QString::fromLatin1(kSecretKeyMcAccess),
        QString::fromLatin1(kSecretKeyMcExpires)
    });
}

bool MicrosoftAuthService::uploadOfficialSkin(const QString& accountId,
                                              const QByteArray& validatedPngBytes,
                                              SkinModel model,
                                              QString* errorOut) {
    if (m_busy) {
        if (errorOut) *errorOut = QStringLiteral("Another Microsoft authentication operation is already running.");
        return false;
    }
    if (validatedPngBytes.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Skin PNG data is empty.");
        return false;
    }
    QByteArray accessTok;
    bool needsRefresh = false;
    if (!loadValidMinecraftAccessToken(accountId, &accessTok, &needsRefresh, errorOut)) {
        if (errorOut && errorOut->isEmpty()) {
            *errorOut = QStringLiteral("Microsoft session expired. Reauthenticate before changing your official Minecraft skin.");
        }
        return false;
    }

    m_busy = true;
    setStep(MicrosoftAuthStep::UploadingSkin);

    auto* multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart variantPart;
    variantPart.setHeader(QNetworkRequest::ContentDispositionHeader, QVariant(QStringLiteral("form-data; name=\"variant\"")));
    variantPart.setBody(model == SkinModel::Slim ? QByteArray("slim") : QByteArray("classic"));
    multiPart->append(variantPart);

    QHttpPart filePart;
    filePart.setHeader(QNetworkRequest::ContentTypeHeader, QVariant(QStringLiteral("image/png")));
    filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QVariant(QStringLiteral("form-data; name=\"file\"; filename=\"skin.png\"")));
    filePart.setBody(validatedPngBytes);
    multiPart->append(filePart);

    QNetworkRequest req(QUrl(m_endpoints.mcSkinsUploadUrl));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("hikoLauncher/0.6.0 (Linux; Qt6)"));
    req.setRawHeader("Authorization", QByteArray("Bearer ") + accessTok);
    req.setTransferTimeout(kHttpTimeoutMs);
    SecretStore::secureZero(accessTok);

    QNetworkReply* reply = m_nam.post(req, multiPart);
    multiPart->setParent(reply);
    m_activeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, accountId]() {
        const QByteArray payload = reply->readAll();
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (m_activeReply == reply) m_activeReply = nullptr;
        m_busy = false;
        setStep(MicrosoftAuthStep::Idle);

        OfficialSkinUploadResult out;
        if (httpStatus != 200) {
            out.ok = false;
            out.errorMessage = QStringLiteral("Official skin upload failed (HTTP %1%2).")
                                   .arg(httpStatus)
                                   .arg(errStr.isEmpty() ? QString() : QStringLiteral(": ") + errStr);
            emit officialSkinUploadFinished(accountId, out);
            return;
        }
        QString uuid, uname;
        parseProfilePayload(payload, &uuid, &uname,
                            &out.officialSkinUrl, &out.officialSkinVariant,
                            &out.officialCapeUrl, &out.officialCapeAlias);
        out.ok = true;
        emit logMessage(LogSeverity::Info, QStringLiteral("Auth"),
                        QStringLiteral("Updated official Minecraft skin via Minecraft Services API."));
        emit officialSkinUploadFinished(accountId, out);
    });
    return true;
}

} // namespace hiko
