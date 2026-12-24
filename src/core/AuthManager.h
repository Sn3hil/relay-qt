#pragma once

#include "core/Config.h"
#include "core/SecretStore.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QUrl>

#include <memory>

namespace relay::core {

/// Manages Bearer authentication (OAuth 2.0 PKCE + DCR loopback, and MCP API Key).
/// Pure QtCore + QtNetwork: emits openExternalUrlRequested() instead of calling QDesktopServices.
class AuthManager final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool authenticated READ isAuthenticated NOTIFY authStateChanged)
    Q_PROPERTY(bool initializing READ isInitializing NOTIFY initializingChanged)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(QString username READ username NOTIFY authStateChanged)
    Q_PROPERTY(QString authMethodName READ authMethodName NOTIFY authStateChanged)
    Q_PROPERTY(bool ephemeralSessionWarning READ ephemeralSessionWarning NOTIFY keyringWarningChanged)
    Q_PROPERTY(QString keyringWarningMessage READ keyringWarningMessage NOTIFY keyringWarningChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorOccurred)

public:
    AuthManager(Config *config,
                std::shared_ptr<SecretStore> secretStore,
                QNetworkAccessManager *nam = nullptr,
                QObject *parent = nullptr);
    ~AuthManager() override;

    static bool isValidApiKeyFormat(const QString &apiKey);
    static QString generateCodeVerifier();
    static QString computeCodeChallengeS256(const QString &verifier);

    /// Restores any stored token from SecretStore and validates it against /api/auth/me.
    void restoreSession();

    /// Validates and persists an MCP API key (<userId>:<hmac>) via GET /api/auth/me.
    Q_INVOKABLE void signInWithApiKey(const QString &apiKey);

    /// Starts OAuth 2.0 PKCE S256 + DCR flow with a local loopback callback server.
    Q_INVOKABLE void startOAuthSignIn();

    /// Cancels an in-flight OAuth loopback sign-in flow.
    Q_INVOKABLE void cancelOAuthSignIn();

    /// Clears stored credentials and returns to unauthenticated state.
    Q_INVOKABLE void signOut();

    bool isAuthenticated() const { return !bearerToken_.isEmpty(); }
    bool isInitializing() const { return initializing_; }
    bool isBusy() const { return busy_; }
    QString username() const { return username_; }
    QString bearerToken() const { return bearerToken_; }
    QString authMethodName() const { return Config::authMethodToString(config_->authMethod()); }
    bool ephemeralSessionWarning() const { return !secretStore_->isPersistent(); }
    QString keyringWarningMessage() const;
    QString lastError() const { return lastError_; }

    /// Exposed for integration tests verifying the loopback redirect listener.
    quint16 oauthLoopbackPort() const;

signals:
    void authStateChanged();
    void initializingChanged();
    void busyChanged();
    void keyringWarningChanged();
    void errorOccurred(const QString &message);
    void signInSucceeded(const QString &username);
    void openExternalUrlRequested(const QUrl &url);

private:
    void setBusy(bool busy);
    void setInitializing(bool initializing);
    void setError(const QString &message);
    void verifyToken(const QString &token, AuthMethod method, bool persistOnSuccess);
    void startLoopbackServer();
    void handleLoopbackConnection(QTcpSocket *socket);
    void fetchOAuthMetadataAndRegister();
    void registerClientAndLaunchBrowser(const QString &registrationEndpoint,
                                        const QString &authorizationEndpoint,
                                        const QString &tokenEndpoint);
    void exchangeAuthCode(const QString &code);

    Config *config_ = nullptr;
    std::shared_ptr<SecretStore> secretStore_;
    QNetworkAccessManager *nam_ = nullptr;
    bool ownsNam_ = false;

    QString bearerToken_;
    QString username_;
    QString lastError_;
    bool initializing_ = false;
    bool busy_ = false;

    // Active OAuth PKCE transaction state
    std::unique_ptr<QTcpServer> callbackServer_;
    QString pkceVerifier_;
    QString oauthState_;
    QString oauthRedirectUri_;
    QString oauthClientId_;
    QString oauthAuthorizationEndpoint_;
    QString oauthTokenEndpoint_;
};

} // namespace relay::core
