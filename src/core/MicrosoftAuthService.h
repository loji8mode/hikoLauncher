#pragma once

#include "Models.h"
#include "SecretStore.h"

#include <QByteArray>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>

namespace hiko {

// Configurable endpoints defaulting strictly to official Microsoft / Xbox / Minecraft Services HTTPS APIs.
// Overridable only programmatically in controlled unit tests.
struct MicrosoftAuthEndpoints {
    QString authorizeUrl = QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/authorize");
    QString tokenUrl = QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/token");
    QString xblAuthenticateUrl = QStringLiteral("https://user.auth.xboxlive.com/user/authenticate");
    QString xstsAuthorizeUrl = QStringLiteral("https://xsts.auth.xboxlive.com/xsts/authorize");
    QString mcLoginWithXboxUrl = QStringLiteral("https://api.minecraftservices.com/authentication/login_with_xbox");
    QString mcEntitlementsUrl = QStringLiteral("https://api.minecraftservices.com/entitlements/mcstore");
    QString mcProfileUrl = QStringLiteral("https://api.minecraftservices.com/minecraft/profile");
    QString mcSkinsUploadUrl = QStringLiteral("https://api.minecraftservices.com/minecraft/profile/skins");
};

enum class MicrosoftAuthStep {
    Idle = 0,
    WaitingForBrowser,
    ExchangingCode,
    RefreshingToken,
    AuthenticatingXboxLive,
    AuthorizingXsts,
    AuthenticatingMinecraft,
    CheckingEntitlements,
    FetchingProfile,
    UploadingSkin,
    Completed,
    Cancelled,
    Failed
};

inline QString microsoftAuthStepLabel(MicrosoftAuthStep step) {
    switch (step) {
        case MicrosoftAuthStep::Idle:                    return QStringLiteral("Ready");
        case MicrosoftAuthStep::WaitingForBrowser:       return QStringLiteral("Waiting for browser sign-in…");
        case MicrosoftAuthStep::ExchangingCode:          return QStringLiteral("Exchanging authorization code (PKCE)…");
        case MicrosoftAuthStep::RefreshingToken:         return QStringLiteral("Refreshing Microsoft session…");
        case MicrosoftAuthStep::AuthenticatingXboxLive:  return QStringLiteral("Authenticating with Xbox Live…");
        case MicrosoftAuthStep::AuthorizingXsts:         return QStringLiteral("Authorizing Xbox Security Token (XSTS)…");
        case MicrosoftAuthStep::AuthenticatingMinecraft: return QStringLiteral("Authenticating with Minecraft Services…");
        case MicrosoftAuthStep::CheckingEntitlements:    return QStringLiteral("Verifying Minecraft: Java Edition entitlement…");
        case MicrosoftAuthStep::FetchingProfile:         return QStringLiteral("Loading official Minecraft profile & skin…");
        case MicrosoftAuthStep::UploadingSkin:           return QStringLiteral("Uploading official Minecraft skin…");
        case MicrosoftAuthStep::Completed:               return QStringLiteral("Authentication complete");
        case MicrosoftAuthStep::Cancelled:               return QStringLiteral("Authentication cancelled");
        case MicrosoftAuthStep::Failed:                  return QStringLiteral("Authentication failed");
    }
    return QStringLiteral("Ready");
}

enum class MicrosoftAuthErrorKind {
    None = 0,
    MissingClientId,
    Cancelled,
    Timeout,
    StateMismatch,
    OAuthError,
    XboxNoProfile,
    XboxRegionUnavailable,
    XboxAgeVerificationRequired,
    XboxChildAccountFamilyRequired,
    AppApprovalRequired403, // HTTP 403 from api.minecraftservices.com — Mojang Game Service API review pending
    NoMinecraftEntitlement,
    NetworkOrServiceError,
    TokenExpiredOrRevoked,
    InvalidResponse
};

struct MicrosoftAuthResult {
    bool ok = false;
    MicrosoftAuthErrorKind errorKind = MicrosoftAuthErrorKind::None;
    QString errorMessage;

    QString existingAccountId; // Non-empty when refreshing/reauthenticating an existing Account
    QString minecraftUuid;     // 32-char lowercase hex UUID
    QString username;          // Official Minecraft username
    QString xuid;              // Xbox User ID
    bool ownsMinecraftJava = false;
    MicrosoftAccountAuthState authState = MicrosoftAccountAuthState::NeedsReauth;
    QString tokenExpiresAtIso;
    QString officialSkinUrl;
    QString officialSkinVariant = QStringLiteral("classic"); // "classic" or "slim"
    QString officialCapeUrl;
    QString officialCapeAlias;
    QString credentialStorageMode; // "keyring" or "session_only"

    // Transient tokens returned for immediate storage into SecretStore (NEVER written to SQLite/logs!)
    QByteArray msRefreshToken;
    QByteArray mcAccessToken;
    qint64 mcTokenExpiresEpochSec = 0;

    void wipeSecrets() {
        SecretStore::secureZero(msRefreshToken);
        SecretStore::secureZero(mcAccessToken);
    }
};

struct OfficialSkinUploadResult {
    bool ok = false;
    QString errorMessage;
    QString officialSkinUrl;
    QString officialSkinVariant;
    QString officialCapeUrl;
    QString officialCapeAlias;
};

// Widget-free genuine Microsoft OAuth 2.0 (Authorization Code + PKCE S256 over loopback redirect)
// -> Xbox Live -> XSTS -> Minecraft Services -> Entitlement -> Profile & Official Skin engine (§3-§8).
// Security invariants:
//  - Public native client flow only (NO embedded client secret, NO password collection, NO fake login page).
//  - Never reuses Prism/MultiMC/official Launcher client IDs without explicit authorization.
//  - Strictly stores tokens in SecretStore (libsecret/KWallet or explicit session-only memory).
//  - Never forwards official credentials to VanillaSkinSessionService or local skin services.
//  - Never logs OAuth codes, code verifiers, refresh tokens, or access tokens.
class MicrosoftAuthService : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kSecretKeyMsRefresh = "ms_refresh_token";
    static constexpr const char* kSecretKeyMcAccess = "mc_access_token";
    static constexpr const char* kSecretKeyMcExpires = "mc_token_expires_epoch";
    // Official hikoLauncher Microsoft Entra public native-client ID (zero embedded client secret; §7).
    // Registered redirect URI: http://127.0.0.1/oauth/callback (RFC 8252 loopback dynamic port).
    static constexpr const char* kRegisteredPublicClientId = "2fb0f952-2cd4-42e2-9e0e-6de3fdd70087";
    static constexpr const char* kRegisteredRedirectPath = "/oauth/callback";
    static constexpr const char* kMojangAppReviewUrl =
        "https://help.minecraft.net/hc/en-us/articles/16254801392141-New-Java-Edition-Game-Service-API-Review-or-Application-Process";
    static constexpr int kInteractiveTimeoutMs = 5 * 60 * 1000;
    static constexpr int kHttpTimeoutMs = 20 * 1000;
    static constexpr qint64 kTokenRefreshSkewSec = 300; // Refresh 5 min before expiry

    explicit MicrosoftAuthService(SecretStore* secretStore, QObject* parent = nullptr);
    ~MicrosoftAuthService() override;

    // Client ID management (§4): checks explicit override -> HIKO_MS_CLIENT_ID env -> compile-time HIKO_MS_CLIENT_ID.
    static bool isValidClientIdUuid(const QString& clientId);
    QString effectiveClientId() const;
    void setConfiguredClientId(const QString& clientId);
    bool hasConfiguredClientId() const { return isValidClientIdUuid(effectiveClientId()); }

    // Programmatic endpoint override (for controlled local HTTP test fixtures only).
    void setEndpoints(const MicrosoftAuthEndpoints& endpoints) { m_endpoints = endpoints; }
    const MicrosoftAuthEndpoints& endpoints() const { return m_endpoints; }

    // Cryptographic PKCE & state helpers (public for unit testing)
    static QByteArray generatePkceCodeVerifier();
    static QByteArray computePkceCodeChallengeS256(const QByteArray& codeVerifier);
    static QString generateOAuthState();
    static bool constantTimeEquals(const QByteArray& a, const QByteArray& b);
    static QUrl buildAuthorizeUrl(const QString& authorizeEndpoint,
                                  const QString& clientId,
                                  const QString& redirectUri,
                                  const QString& state,
                                  const QByteArray& codeChallenge);
    static QString describeXboxXErr(qint64 xerr, MicrosoftAuthErrorKind* kindOut = nullptr);
    static bool parseEntitlementsPayload(const QByteArray& jsonBytes);
    static bool parseProfilePayload(const QByteArray& jsonBytes,
                                    QString* uuidOut,
                                    QString* usernameOut,
                                    QString* skinUrlOut,
                                    QString* skinVariantOut,
                                    QString* capeUrlOut,
                                    QString* capeAliasOut);

    // Interactive browser sign-in (starts loopback server, emits browserUrlReady; caller or service opens browser)
    bool isBusy() const { return m_busy; }
    MicrosoftAuthStep currentStep() const { return m_step; }
    QUrl activeAuthorizeUrl() const { return m_activeAuthorizeUrl; }
    quint16 activeCallbackPort() const { return m_callbackServer ? m_callbackServer->serverPort() : 0; }

    bool startInteractiveLogin(const QString& reauthAccountId = QString(),
                               bool openSystemBrowser = true,
                               QString* errorOut = nullptr);
    void cancelActiveOperation();

    // Silent token refresh using SecretStore refresh_token (used automatically before launch when expired)
    bool startSilentRefresh(const QString& accountId, QString* errorOut = nullptr);

    // Credential persistence helpers backed strictly by SecretStore
    bool persistAccountTokens(const QString& accountId, const MicrosoftAuthResult& res, QString* errorOut = nullptr);
    bool loadValidMinecraftAccessToken(const QString& accountId,
                                       QByteArray* accessTokenOut,
                                       bool* needsRefreshOut = nullptr,
                                       QString* errorOut = nullptr) const;
    bool hasRefreshToken(const QString& accountId) const;
    void clearAccountSecrets(const QString& accountId);

    // Official Mojang skin upload (POST /minecraft/profile/skins) — requires explicit user confirmation in UI (§8)
    bool uploadOfficialSkin(const QString& accountId,
                            const QByteArray& validatedPngBytes,
                            SkinModel model,
                            QString* errorOut = nullptr);

signals:
    void stepChanged(MicrosoftAuthStep step, const QString& statusText);
    void browserUrlReady(const QUrl& url);
    void authenticationFinished(const MicrosoftAuthResult& result);
    void officialSkinUploadFinished(const QString& accountId, const OfficialSkinUploadResult& result);
    void logMessage(LogSeverity severity, const QString& category, const QString& message);

private:
    void setStep(MicrosoftAuthStep step, const QString& detail = QString());
    void stopCallbackServer();
    void handleLoopbackConnection();
    void handleOAuthCallbackRequest(QTcpSocket* sock, const QByteArray& rawRequest);

    void exchangeAuthorizationCode(const QString& authCode);
    void exchangeRefreshToken(const QByteArray& refreshToken);
    void stepXboxLiveAuthenticate(const QByteArray& msAccessToken);
    void stepXstsAuthorize(const QByteArray& xblToken);
    void stepMinecraftLogin(const QString& uhs, const QByteArray& xstsToken);
    void stepCheckEntitlements(const QByteArray& mcAccessToken);
    void stepFetchProfile(const QByteArray& mcAccessToken);

    void finishError(MicrosoftAuthErrorKind kind, const QString& message);
    void finishSuccess();
    void resetTransientFlowState();

    QNetworkReply* sendJsonPost(const QUrl& url, const QByteArray& jsonBody, const QByteArray& bearerToken = QByteArray());
    QNetworkReply* sendFormPost(const QUrl& url, const QByteArray& formBody);
    QNetworkReply* sendBearerGet(const QUrl& url, const QByteArray& bearerToken);

    SecretStore* m_secretStore = nullptr;
    QNetworkAccessManager m_nam;
    MicrosoftAuthEndpoints m_endpoints;
    QString m_configuredClientId;

    bool m_busy = false;
    MicrosoftAuthStep m_step = MicrosoftAuthStep::Idle;
    QString m_targetAccountId;
    QPointer<QTcpServer> m_callbackServer;
    QTimer m_interactiveTimer;
    QPointer<QNetworkReply> m_activeReply;

    // Transient PKCE / OAuth flow state (wiped immediately after flow completes or cancels)
    QString m_expectedState;
    QByteArray m_codeVerifier;
    QString m_redirectUri;
    QUrl m_activeAuthorizeUrl;
    MicrosoftAuthResult m_pendingResult;
};

} // namespace hiko
