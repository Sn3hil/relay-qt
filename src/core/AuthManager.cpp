#include "core/AuthManager.h"
#include "core/Log.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QUrlQuery>

namespace relay::core {
namespace {

constexpr auto kSecretTokenKey = "relay_bearer_token";

QByteArray randomBytes(int count) {
    QByteArray buf(count, Qt::Uninitialized);
    auto *rng = QRandomGenerator::global();
    for (int i = 0; i < count; i += 4) {
        const quint32 word = rng->generate();
        const int take = qMin(4, count - i);
        for (int j = 0; j < take; ++j) {
            buf[i + j] = static_cast<char>((word >> (j * 8)) & 0xFF);
        }
    }
    return buf;
}

QString extractJsonError(const QByteArray &body, const QString &fallback) {
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        if (const QString err = obj.value(QStringLiteral("error")).toString(); !err.isEmpty()) {
            const QString desc = obj.value(QStringLiteral("error_description")).toString();
            return desc.isEmpty() ? err : QStringLiteral("%1: %2").arg(err, desc);
        }
    }
    return fallback;
}

void writeHttpResponse(QTcpSocket *socket, int statusCode, const QByteArray &statusText, const QByteArray &htmlBody) {
    QByteArray resp;
    resp.append("HTTP/1.1 ");
    resp.append(QByteArray::number(statusCode));
    resp.append(' ');
    resp.append(statusText);
    resp.append("\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: ");
    resp.append(QByteArray::number(htmlBody.size()));
    resp.append("\r\n\r\n");
    resp.append(htmlBody);
    socket->write(resp);
    socket->flush();
    socket->disconnectFromHost();
}

} // namespace

AuthManager::AuthManager(Config *config,
                         std::shared_ptr<SecretStore> secretStore,
                         QNetworkAccessManager *nam,
                         QObject *parent)
    : QObject(parent)
    , config_(config)
    , secretStore_(std::move(secretStore))
    , nam_(nam) {
    if (!nam_) {
        nam_ = new QNetworkAccessManager(this);
        ownsNam_ = true;
    }
    if (!secretStore_) {
        secretStore_ = std::make_shared<MemorySecretStore>();
    }
}

AuthManager::~AuthManager() {
    cancelOAuthSignIn();
}

bool AuthManager::isValidApiKeyFormat(const QString &apiKey) {
    static const QRegularExpression kRe(QStringLiteral("^[A-Za-z0-9_-]+:[0-9a-fA-F]{16,}$"));
    return kRe.match(apiKey.trimmed()).hasMatch();
}

QString AuthManager::generateCodeVerifier() {
    return QString::fromLatin1(
        randomBytes(32).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString AuthManager::computeCodeChallengeS256(const QString &verifier) {
    const QByteArray digest = QCryptographicHash::hash(verifier.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString AuthManager::keyringWarningMessage() const {
    if (secretStore_->isPersistent()) {
        return {};
    }
    return QStringLiteral(
        "No system keyring backend detected (%1). You will need to sign in again on next launch unless a keyring is installed.")
        .arg(secretStore_->backendName());
}

quint16 AuthManager::oauthLoopbackPort() const {
    return callbackServer_ ? callbackServer_->serverPort() : 0;
}

void AuthManager::setBusy(bool busy) {
    if (busy_ == busy) return;
    busy_ = busy;
    emit busyChanged();
}

void AuthManager::setInitializing(bool initializing) {
    if (initializing_ == initializing) return;
    initializing_ = initializing;
    emit initializingChanged();
}

void AuthManager::setError(const QString &message) {
    lastError_ = message;
    if (!message.isEmpty()) {
        qCWarning(relayAuth) << message;
        emit errorOccurred(message);
    }
}

void AuthManager::restoreSession() {
    emit keyringWarningChanged();
    if (!secretStore_->isPersistent()) {
        setInitializing(false);
        return;
    }

    QString readErr;
    const auto stored = secretStore_->readSecret(QString::fromLatin1(kSecretTokenKey), &readErr);
    if (!stored.has_value() || stored->trimmed().isEmpty()) {
        setInitializing(false);
        return;
    }

    setInitializing(true);
    const AuthMethod savedMethod = config_->authMethod() == AuthMethod::None
                                       ? (stored->startsWith(QLatin1String("oauth:")) ? AuthMethod::OAuth
                                                                                      : AuthMethod::ApiKey)
                                       : config_->authMethod();
    verifyToken(stored->trimmed(), savedMethod, false);
}

void AuthManager::signInWithApiKey(const QString &apiKey) {
    const QString trimmed = apiKey.trimmed();
    if (!isValidApiKeyFormat(trimmed)) {
        setError(QStringLiteral("Invalid API key format. Expected '<userId>:<hmac_hex>'."));
        return;
    }
    setInitializing(false);
    cancelOAuthSignIn();
    lastError_.clear();
    verifyToken(trimmed, AuthMethod::ApiKey, true);
}

void AuthManager::verifyToken(const QString &token, AuthMethod method, bool persistOnSuccess) {
    const QString base = config_->serverUrl();
    if (base.isEmpty()) {
        setInitializing(false);
        setError(QStringLiteral("Relay server URL is not configured."));
        return;
    }

    setBusy(true);
    QNetworkRequest req(QUrl(base + QStringLiteral("/api/auth/me")));
    req.setTransferTimeout(10000);
    req.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());

    QNetworkReply *reply = nam_->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, token, method, persistOnSuccess]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        setBusy(false);

        if (reply->error() != QNetworkReply::NoError || status != 200) {
            if (!persistOnSuccess && (status == 401 || status == 404)) {
                secretStore_->deleteSecret(QString::fromLatin1(kSecretTokenKey));
                config_->setAuthMethod(AuthMethod::None);
            }
            setInitializing(false);
            setError(extractJsonError(
                body,
                reply->errorString().isEmpty()
                    ? QStringLiteral("Authentication failed (HTTP %1)").arg(status)
                    : reply->errorString()));
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        const QString user = doc.object().value(QStringLiteral("username")).toString();
        if (user.isEmpty()) {
            setInitializing(false);
            setError(QStringLiteral("Unexpected response from /api/auth/me."));
            return;
        }

        bearerToken_ = token;
        username_ = user;
        lastError_.clear();

        if (persistOnSuccess) {
            QString writeErr;
            if (!secretStore_->writeSecret(QString::fromLatin1(kSecretTokenKey), token, &writeErr)) {
                qCWarning(relayAuth) << "Failed to write secret to keyring:" << writeErr;
            }
            config_->setAuthMethod(method);
        }

        qCInfo(relayAuth) << "Authenticated as" << username_ << "via" << Config::authMethodToString(method);
        emit authStateChanged();
        setInitializing(false);
        emit signInSucceeded(username_);
    });
}

void AuthManager::startOAuthSignIn() {
    if (config_->serverUrl().isEmpty()) {
        setError(QStringLiteral("Relay server URL is not configured."));
        return;
    }

    cancelOAuthSignIn();
    lastError_.clear();
    setBusy(true);

    startLoopbackServer();
    if (!callbackServer_ || !callbackServer_->isListening()) {
        setBusy(false);
        return;
    }

    pkceVerifier_ = generateCodeVerifier();
    oauthState_ = QString::fromLatin1(
        randomBytes(16).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    oauthRedirectUri_ = QStringLiteral("http://127.0.0.1:%1/callback").arg(callbackServer_->serverPort());

    fetchOAuthMetadataAndRegister();
}

void AuthManager::cancelOAuthSignIn() {
    if (callbackServer_) {
        callbackServer_->close();
        callbackServer_.reset();
    }
    pkceVerifier_.clear();
    oauthState_.clear();
    oauthRedirectUri_.clear();
    oauthClientId_.clear();
    oauthAuthorizationEndpoint_.clear();
    oauthTokenEndpoint_.clear();
    setBusy(false);
}

void AuthManager::signOut() {
    setInitializing(false);
    cancelOAuthSignIn();
    secretStore_->deleteSecret(QString::fromLatin1(kSecretTokenKey));
    bearerToken_.clear();
    username_.clear();
    lastError_.clear();
    config_->setAuthMethod(AuthMethod::None);
    emit authStateChanged();
}

void AuthManager::startLoopbackServer() {
    callbackServer_ = std::make_unique<QTcpServer>();
    if (!callbackServer_->listen(QHostAddress::LocalHost, 0)) {
        setError(QStringLiteral("Failed to bind local OAuth callback listener: %1")
                     .arg(callbackServer_->errorString()));
        callbackServer_.reset();
        return;
    }

    connect(callbackServer_.get(), &QTcpServer::newConnection, this, [this]() {
        while (callbackServer_ && callbackServer_->hasPendingConnections()) {
            QTcpSocket *sock = callbackServer_->nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, this, [this, sock]() {
                handleLoopbackConnection(sock);
            });
            connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        }
    });
}

void AuthManager::handleLoopbackConnection(QTcpSocket *socket) {
    const QByteArray raw = socket->readAll();
    const int lineEnd = raw.indexOf("\r\n");
    const QByteArray requestLine = lineEnd >= 0 ? raw.left(lineEnd) : raw;
    const QList<QByteArray> parts = requestLine.split(' ');
    if (parts.size() < 2) {
        writeHttpResponse(socket, 400, "Bad Request", "<h1>Bad OAuth Callback</h1>");
        return;
    }

    const QUrl reqUrl(QString::fromUtf8(parts.at(1)));
    if (reqUrl.path() != QLatin1String("/callback")) {
        writeHttpResponse(socket, 404, "Not Found", "<h1>Not Found</h1>");
        return;
    }

    const QUrlQuery query(reqUrl);
    if (const QString err = query.queryItemValue(QStringLiteral("error")); !err.isEmpty()) {
        writeHttpResponse(socket, 400, "Bad Request",
                          "<h1>Relay Sign-In Cancelled</h1><p>You can close this tab.</p>");
        cancelOAuthSignIn();
        setError(QStringLiteral("OAuth error: %1").arg(err));
        return;
    }

    const QString code = query.queryItemValue(QStringLiteral("code"));
    const QString state = query.queryItemValue(QStringLiteral("state"));
    if (code.isEmpty() || state != oauthState_) {
        writeHttpResponse(socket, 400, "Bad Request",
                          "<h1>Invalid OAuth Callback</h1><p>State mismatch or missing code.</p>");
        cancelOAuthSignIn();
        setError(QStringLiteral("OAuth callback state mismatch or missing authorization code."));
        return;
    }

    writeHttpResponse(
        socket,
        200,
        "OK",
        "<html><body style='background:#000;color:#fff;font-family:sans-serif;text-align:center;padding:64px'>"
        "<h2>Signed in to Relay</h2><p>You can close this browser tab and return to relay-qt.</p></body></html>");

    if (callbackServer_) {
        callbackServer_->close();
    }
    exchangeAuthCode(code);
}

void AuthManager::fetchOAuthMetadataAndRegister() {
    const QString base = config_->serverUrl();
    QNetworkRequest req(QUrl(base + QStringLiteral("/.well-known/oauth-authorization-server")));
    QNetworkReply *reply = nam_->get(req);

    connect(reply, &QNetworkReply::finished, this, [this, reply, base]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

        QString regEndpoint = base + QStringLiteral("/api/oauth/register");
        QString authEndpoint = base + QStringLiteral("/api/oauth/authorize");
        QString tokenEndpoint = base + QStringLiteral("/api/oauth/token");

        if (reply->error() == QNetworkReply::NoError && status == 200) {
            const QJsonObject meta = QJsonDocument::fromJson(reply->readAll()).object();
            if (const QString r = meta.value(QStringLiteral("registration_endpoint")).toString(); !r.isEmpty()) {
                regEndpoint = r;
            }
            if (const QString a = meta.value(QStringLiteral("authorization_endpoint")).toString(); !a.isEmpty()) {
                authEndpoint = a;
            }
            if (const QString t = meta.value(QStringLiteral("token_endpoint")).toString(); !t.isEmpty()) {
                tokenEndpoint = t;
            }
        } else {
            qCDebug(relayAuth) << "OAuth discovery returned" << status << "- falling back to default endpoints";
        }

        registerClientAndLaunchBrowser(regEndpoint, authEndpoint, tokenEndpoint);
    });
}

void AuthManager::registerClientAndLaunchBrowser(const QString &registrationEndpoint,
                                                 const QString &authorizationEndpoint,
                                                 const QString &tokenEndpoint) {
    if (!callbackServer_ || !callbackServer_->isListening()) {
        return;
    }

    QJsonObject payload;
    payload.insert(QStringLiteral("client_name"), QStringLiteral("relay-qt"));
    payload.insert(QStringLiteral("redirect_uris"), QJsonArray{oauthRedirectUri_});

    QNetworkRequest req{QUrl(registrationEndpoint)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

    QNetworkReply *reply = nam_->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, authorizationEndpoint, tokenEndpoint]() {
                reply->deleteLater();
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray body = reply->readAll();

                if (reply->error() != QNetworkReply::NoError || (status != 200 && status != 201)) {
                    cancelOAuthSignIn();
                    setError(extractJsonError(
                        body, QStringLiteral("OAuth client registration failed (HTTP %1)").arg(status)));
                    return;
                }

                const QJsonObject obj = QJsonDocument::fromJson(body).object();
                oauthClientId_ = obj.value(QStringLiteral("client_id")).toString();
                if (oauthClientId_.isEmpty()) {
                    oauthClientId_ = QStringLiteral("relay-qt");
                }
                oauthAuthorizationEndpoint_ = authorizationEndpoint;
                oauthTokenEndpoint_ = tokenEndpoint;

                QUrl authUrl(oauthAuthorizationEndpoint_);
                QUrlQuery q;
                q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
                q.addQueryItem(QStringLiteral("client_id"), oauthClientId_);
                q.addQueryItem(QStringLiteral("redirect_uri"), oauthRedirectUri_);
                q.addQueryItem(QStringLiteral("code_challenge"), computeCodeChallengeS256(pkceVerifier_));
                q.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
                q.addQueryItem(QStringLiteral("state"), oauthState_);
                authUrl.setQuery(q);

                qCInfo(relayAuth) << "Opening browser for OAuth PKCE authorization:" << authUrl.toString();
                emit openExternalUrlRequested(authUrl);
            });
}

void AuthManager::exchangeAuthCode(const QString &code) {
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("code_verifier"), pkceVerifier_);
    form.addQueryItem(QStringLiteral("redirect_uri"), oauthRedirectUri_);
    if (!oauthClientId_.isEmpty()) {
        form.addQueryItem(QStringLiteral("client_id"), oauthClientId_);
    }

    QNetworkRequest req{QUrl(oauthTokenEndpoint_)};
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  QStringLiteral("application/x-www-form-urlencoded"));

    QNetworkReply *reply = nam_->post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();

        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        const QString accessToken = obj.value(QStringLiteral("access_token")).toString();
        if (reply->error() != QNetworkReply::NoError || status != 200 || accessToken.isEmpty()) {
            cancelOAuthSignIn();
            setError(extractJsonError(body, QStringLiteral("OAuth token exchange failed (HTTP %1)").arg(status)));
            return;
        }

        callbackServer_.reset();
        pkceVerifier_.clear();
        oauthState_.clear();
        verifyToken(accessToken, AuthMethod::OAuth, true);
    });
}

} // namespace relay::core
