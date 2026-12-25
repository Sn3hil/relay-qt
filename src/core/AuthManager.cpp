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

QString extractApiErrorMessage(const QByteArray &body, const QString &fallback) {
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

namespace {

constexpr auto kSecretTokenKey = "relay_bearer_token";
constexpr qsizetype kMaxLoopbackRequestBytes = 16 * 1024;
constexpr int kOAuthRequestTimeoutMs = 15000;

QByteArray randomBytes(int count) {
    QByteArray buf(count, Qt::Uninitialized);
    auto *rng = QRandomGenerator::system();
    for (int i = 0; i < count; i += 4) {
        const quint32 word = rng->generate();
        const int take = qMin(4, count - i);
        for (int j = 0; j < take; ++j) {
            buf[i + j] = static_cast<char>((word >> (j * 8)) & 0xFF);
        }
    }
    return buf;
}

int effectivePort(const QUrl &url) {
    if (url.port() > 0) return url.port();
    if (url.scheme() == QLatin1String("https")) return 443;
    if (url.scheme() == QLatin1String("http")) return 80;
    return -1;
}

bool isSameOriginHttpEndpoint(const QString &candidate, const QString &baseUrl) {
    const QUrl url(candidate, QUrl::StrictMode);
    const QUrl base(baseUrl, QUrl::StrictMode);
    if (!url.isValid() || !base.isValid()) return false;
    const QString scheme = url.scheme().toLower();
    const QString baseScheme = base.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) return false;
    if (scheme != baseScheme) return false;
    if (url.host().compare(base.host(), Qt::CaseInsensitive) != 0) return false;
    if (effectivePort(url) != effectivePort(base)) return false;
    if (!url.userInfo().isEmpty()) return false;
    return true;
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

}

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
    }
    if (!secretStore_) {
        secretStore_ = std::make_shared<MemorySecretStore>();
    }
    if (config_) {
        connect(config_, &Config::serverUrlChanged, this, [this]() {
            if (isAuthenticated() || busy_ || callbackServer_ || activeVerifyReply_ || activeOAuthReply_) {
                signOut();
            }
        });
    }
}

AuthManager::~AuthManager() {
    abortVerifyReply();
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
    if (!message.isEmpty()) {
        qCWarning(relayAuth) << message;
        emit errorOccurred(message);
    }
}

void AuthManager::abortVerifyReply() {
    if (activeVerifyReply_) {
        QNetworkReply *reply = activeVerifyReply_;
        activeVerifyReply_.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void AuthManager::abortOAuthReply() {
    if (activeOAuthReply_) {
        QNetworkReply *reply = activeOAuthReply_;
        activeOAuthReply_.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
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
    if (!readErr.isEmpty()) {
        qCWarning(relayAuth) << "Failed to read stored secret:" << readErr;
        setInitializing(false);
        return;
    }
    const QString token = stored.has_value() ? stored->trimmed() : QString();
    if (token.isEmpty()) {
        setInitializing(false);
        return;
    }

    setInitializing(true);
    const AuthMethod savedMethod = config_->authMethod() == AuthMethod::None
                                       ? (token.startsWith(QLatin1String("oauth:")) ? AuthMethod::OAuth
                                                                                    : AuthMethod::ApiKey)
                                       : config_->authMethod();
    verifyToken(token, savedMethod, false);
}

void AuthManager::signInWithApiKey(const QString &apiKey) {
    const QString trimmed = apiKey.trimmed();
    if (!isValidApiKeyFormat(trimmed)) {
        setError(QStringLiteral("Invalid API key format. Expected '<userId>:<hmac_hex>'."));
        return;
    }
    setInitializing(false);
    cancelOAuthSignIn();
    verifyToken(trimmed, AuthMethod::ApiKey, true);
}

void AuthManager::verifyToken(const QString &token, AuthMethod method, bool persistOnSuccess) {
    abortVerifyReply();
    const quint64 epoch = ++authEpoch_;

    const QString base = config_->serverUrl();
    if (base.isEmpty()) {
        setBusy(false);
        setInitializing(false);
        setError(QStringLiteral("Relay server URL is not configured."));
        return;
    }

    setBusy(true);
    QNetworkRequest req(QUrl(base + QStringLiteral("/api/auth/me")));
    req.setTransferTimeout(10000);
    req.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());

    QNetworkReply *reply = nam_->get(req);
    activeVerifyReply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, epoch, token, method, persistOnSuccess]() {
        if (activeVerifyReply_ == reply) {
            activeVerifyReply_.clear();
        }
        reply->deleteLater();
        if (epoch != authEpoch_) return;

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        setBusy(false);

        if (reply->error() != QNetworkReply::NoError || status != 200) {
            if (!persistOnSuccess && status == 401) {
                secretStore_->deleteSecret(QString::fromLatin1(kSecretTokenKey));
                config_->setAuthMethod(AuthMethod::None);
            }
            setInitializing(false);
            setError(extractApiErrorMessage(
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
    oauthServerBase_ = config_->serverUrl();

    fetchOAuthMetadataAndRegister();
}

void AuthManager::cancelOAuthSignIn() {
    ++oauthEpoch_;
    abortOAuthReply();
    if (callbackServer_) {
        callbackServer_->close();
        callbackServer_.reset();
    }
    loopbackBuffer_.clear();
    pkceVerifier_.clear();
    oauthState_.clear();
    oauthRedirectUri_.clear();
    oauthClientId_.clear();
    oauthAuthorizationEndpoint_.clear();
    oauthTokenEndpoint_.clear();
    oauthServerBase_.clear();
    if (!activeVerifyReply_) {
        setBusy(false);
    }
}

void AuthManager::signOut() {
    ++authEpoch_;
    abortVerifyReply();
    setInitializing(false);
    cancelOAuthSignIn();
    secretStore_->deleteSecret(QString::fromLatin1(kSecretTokenKey));
    bearerToken_.clear();
    username_.clear();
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
    if (!callbackServer_ || oauthState_.isEmpty()) {
        socket->disconnectFromHost();
        return;
    }

    loopbackBuffer_.append(socket->readAll());
    if (loopbackBuffer_.size() > kMaxLoopbackRequestBytes) {
        loopbackBuffer_.clear();
        socket->disconnect(this);
        writeHttpResponse(socket, 413, "Payload Too Large", "<h1>Request Too Large</h1>");
        return;
    }
    const int lineEnd = loopbackBuffer_.indexOf("\r\n");
    if (lineEnd < 0 && loopbackBuffer_.indexOf('\n') < 0) {
        return;
    }

    socket->disconnect(this);
    const QByteArray raw = loopbackBuffer_;
    loopbackBuffer_.clear();

    const int sep = lineEnd >= 0 ? lineEnd : raw.indexOf('\n');
    const QByteArray requestLine = raw.left(sep);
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
    const QString state = query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
    if (state != oauthState_) {
        writeHttpResponse(socket, 400, "Bad Request",
                          "<h1>Invalid OAuth Callback</h1><p>State mismatch.</p>");
        cancelOAuthSignIn();
        setError(QStringLiteral("OAuth callback state mismatch."));
        return;
    }

    if (const QString err = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded); !err.isEmpty()) {
        writeHttpResponse(socket, 400, "Bad Request",
                          "<h1>Relay Sign-In Cancelled</h1><p>You can close this tab.</p>");
        cancelOAuthSignIn();
        setError(QStringLiteral("OAuth error: %1").arg(err));
        return;
    }

    const QString code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
    if (code.isEmpty()) {
        writeHttpResponse(socket, 400, "Bad Request",
                          "<h1>Invalid OAuth Callback</h1><p>Missing authorization code.</p>");
        cancelOAuthSignIn();
        setError(QStringLiteral("OAuth callback missing authorization code."));
        return;
    }

    writeHttpResponse(
        socket,
        200,
        "OK",
        "<html><body style='background:#000;color:#fff;font-family:sans-serif;text-align:center;padding:64px'>"
        "<h2>Signed in to Relay</h2><p>You can close this browser tab and return to relay-qt.</p></body></html>");

    oauthState_.clear();
    if (callbackServer_) {
        callbackServer_->close();
    }
    exchangeAuthCode(code);
}

void AuthManager::fetchOAuthMetadataAndRegister() {
    const quint64 epoch = oauthEpoch_;
    const QString base = oauthServerBase_;
    QNetworkRequest req(QUrl(base + QStringLiteral("/.well-known/oauth-authorization-server")));
    req.setTransferTimeout(kOAuthRequestTimeoutMs);
    QNetworkReply *reply = nam_->get(req);
    activeOAuthReply_ = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply, epoch, base]() {
        if (activeOAuthReply_ == reply) {
            activeOAuthReply_.clear();
        }
        reply->deleteLater();
        if (epoch != oauthEpoch_ || !callbackServer_ || !callbackServer_->isListening()) {
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

        QString regEndpoint = base + QStringLiteral("/api/oauth/register");
        QString authEndpoint = base + QStringLiteral("/api/oauth/authorize");
        QString tokenEndpoint = base + QStringLiteral("/api/oauth/token");

        if (reply->error() == QNetworkReply::NoError && status == 200) {
            const QJsonObject meta = QJsonDocument::fromJson(reply->readAll()).object();
            const QString r = meta.value(QStringLiteral("registration_endpoint")).toString();
            const QString a = meta.value(QStringLiteral("authorization_endpoint")).toString();
            const QString t = meta.value(QStringLiteral("token_endpoint")).toString();
            if ((!r.isEmpty() && !isSameOriginHttpEndpoint(r, base)) ||
                (!a.isEmpty() && !isSameOriginHttpEndpoint(a, base)) ||
                (!t.isEmpty() && !isSameOriginHttpEndpoint(t, base))) {
                cancelOAuthSignIn();
                setError(QStringLiteral("OAuth metadata returned an untrusted or cross-origin endpoint."));
                return;
            }
            if (!r.isEmpty()) regEndpoint = r;
            if (!a.isEmpty()) authEndpoint = a;
            if (!t.isEmpty()) tokenEndpoint = t;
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

    const quint64 epoch = oauthEpoch_;
    QJsonObject payload;
    payload.insert(QStringLiteral("client_name"), QStringLiteral("relay-qt"));
    payload.insert(QStringLiteral("redirect_uris"), QJsonArray{oauthRedirectUri_});

    QNetworkRequest req{QUrl(registrationEndpoint)};
    req.setTransferTimeout(kOAuthRequestTimeoutMs);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

    QNetworkReply *reply = nam_->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    activeOAuthReply_ = reply;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, epoch, authorizationEndpoint, tokenEndpoint]() {
                if (activeOAuthReply_ == reply) {
                    activeOAuthReply_.clear();
                }
                reply->deleteLater();
                if (epoch != oauthEpoch_ || !callbackServer_ || !callbackServer_->isListening()) {
                    return;
                }
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray body = reply->readAll();

                if (reply->error() != QNetworkReply::NoError || (status != 200 && status != 201)) {
                    cancelOAuthSignIn();
                    setError(extractApiErrorMessage(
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
                QUrlQuery q(authUrl);
                q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
                q.addQueryItem(QStringLiteral("client_id"), oauthClientId_);
                q.addQueryItem(QStringLiteral("redirect_uri"), oauthRedirectUri_);
                q.addQueryItem(QStringLiteral("code_challenge"), computeCodeChallengeS256(pkceVerifier_));
                q.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
                q.addQueryItem(QStringLiteral("state"), oauthState_);
                authUrl.setQuery(q);

                qCInfo(relayAuth) << "Opening browser for OAuth PKCE authorization at"
                                  << authUrl.toString(QUrl::RemoveQuery);
                emit openExternalUrlRequested(authUrl);
            });
}

void AuthManager::exchangeAuthCode(const QString &code) {
    const quint64 epoch = oauthEpoch_;
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("code_verifier"), pkceVerifier_);
    form.addQueryItem(QStringLiteral("redirect_uri"), oauthRedirectUri_);
    if (!oauthClientId_.isEmpty()) {
        form.addQueryItem(QStringLiteral("client_id"), oauthClientId_);
    }

    QNetworkRequest req{QUrl(oauthTokenEndpoint_)};
    req.setTransferTimeout(kOAuthRequestTimeoutMs);
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  QStringLiteral("application/x-www-form-urlencoded"));

    QNetworkReply *reply = nam_->post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    activeOAuthReply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, epoch]() {
        if (activeOAuthReply_ == reply) {
            activeOAuthReply_.clear();
        }
        reply->deleteLater();
        if (epoch != oauthEpoch_) return;

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();

        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        const QString accessToken = obj.value(QStringLiteral("access_token")).toString().trimmed();
        if (reply->error() != QNetworkReply::NoError || status != 200 || accessToken.isEmpty()) {
            cancelOAuthSignIn();
            setError(extractApiErrorMessage(body, QStringLiteral("OAuth token exchange failed (HTTP %1)").arg(status)));
            return;
        }

        callbackServer_.reset();
        pkceVerifier_.clear();
        oauthRedirectUri_.clear();
        oauthClientId_.clear();
        oauthAuthorizationEndpoint_.clear();
        oauthTokenEndpoint_.clear();
        oauthServerBase_.clear();
        verifyToken(accessToken, AuthMethod::OAuth, true);
    });
}

}
