#pragma once

#include "core/Config.h"
#include "core/SecretStore.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTcpServer>
#include <QUrl>

#include <memory>

namespace relay::core {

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

public:
    AuthManager(Config *config,
                std::shared_ptr<SecretStore> secretStore,
                QNetworkAccessManager *nam = nullptr,
                QObject *parent = nullptr);
    ~AuthManager() override;

    static bool isValidApiKeyFormat(const QString &apiKey);
    static QString generateCodeVerifier();
    static QString computeCodeChallengeS256(const QString &verifier);

    void restoreSession();

    Q_INVOKABLE void signInWithApiKey(const QString &apiKey);

    Q_INVOKABLE void startOAuthSignIn();

    Q_INVOKABLE void cancelOAuthSignIn();

    Q_INVOKABLE void signOut();

    bool isAuthenticated() const { return !bearerToken_.isEmpty(); }
    bool isInitializing() const { return initializing_; }
    bool isBusy() const { return busy_; }
    QString username() const { return username_; }
    QString bearerToken() const { return bearerToken_; }
    QString authMethodName() const { return Config::authMethodToString(config_->authMethod()); }
    bool ephemeralSessionWarning() const { return !secretStore_->isPersistent(); }
    QString keyringWarningMessage() const;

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
    void abortVerifyReply();
    void abortOAuthReply();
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

    QString bearerToken_;
    QString username_;
    bool initializing_ = false;
    bool busy_ = false;

    quint64 authEpoch_ = 0;
    quint64 oauthEpoch_ = 0;
    QPointer<QNetworkReply> activeVerifyReply_;
    QPointer<QNetworkReply> activeOAuthReply_;

    std::unique_ptr<QTcpServer> callbackServer_;
    QByteArray loopbackBuffer_;
    QString pkceVerifier_;
    QString oauthState_;
    QString oauthRedirectUri_;
    QString oauthClientId_;
    QString oauthAuthorizationEndpoint_;
    QString oauthTokenEndpoint_;
    QString oauthServerBase_;
};

}
