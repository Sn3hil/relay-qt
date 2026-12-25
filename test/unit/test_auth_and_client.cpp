#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/LibraryModels.h"
#include "core/RelayClient.h"
#include "core/ThumbnailCache.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest/QtTest>

using namespace relay::core;

namespace {

class PersistentMockSecretStore final : public SecretStore {
public:
    QString backendName() const override { return QStringLiteral("mock-persistent"); }
    bool isPersistent() const override { return true; }

    std::optional<QString> readSecret(const QString &key, QString * = nullptr) override {
        return map_.contains(key) ? std::optional<QString>(map_.value(key)) : std::nullopt;
    }
    bool writeSecret(const QString &key, const QString &value, QString * = nullptr) override {
        map_.insert(key, value);
        return true;
    }
    bool deleteSecret(const QString &key, QString * = nullptr) override {
        map_.remove(key);
        return true;
    }

private:
    QHash<QString, QString> map_;
};

class MockRelayServer final : public QObject {
public:
    explicit MockRelayServer(QObject *parent = nullptr)
        : QObject(parent) {
        connect(&server_, &QTcpServer::newConnection, this, [this]() { onConnection(); });
    }

    bool start() { return server_.listen(QHostAddress::LocalHost, 0); }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server_.serverPort()); }

    int cdnLinkCalls = 0;
    int moviesCalls = 0;
    int thumbCalls = 0;
    QString expectedChallenge;
    QString lastIssuedCode = QStringLiteral("code_123");

private:
    void onConnection() {
        while (server_.hasPendingConnections()) {
            QTcpSocket *sock = server_.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, this, [this, sock]() {
                QByteArray &buf = buffers_[sock];
                buf.append(sock->readAll());
                const int headerEnd = buf.indexOf("\r\n\r\n");
                if (headerEnd < 0) return;

                const QByteArray headerBlock = buf.left(headerEnd);
                const QList<QByteArray> lines = headerBlock.split('\n');
                if (lines.isEmpty()) return;

                int contentLength = 0;
                QByteArray ifNoneMatch;
                QByteArray authHeader;
                for (int i = 1; i < lines.size(); ++i) {
                    const QByteArray line = lines.at(i).trimmed();
                    const int colon = line.indexOf(':');
                    if (colon <= 0) continue;
                    const QByteArray name = line.left(colon).trimmed().toLower();
                    const QByteArray val = line.mid(colon + 1).trimmed();
                    if (name == "content-length") contentLength = val.toInt();
                    if (name == "if-none-match") ifNoneMatch = val;
                    if (name == "authorization") authHeader = val;
                }

                if (buf.size() < headerEnd + 4 + contentLength) return;
                const QByteArray body = buf.mid(headerEnd + 4, contentLength);
                const QList<QByteArray> reqParts = lines.first().trimmed().split(' ');
                const QByteArray method = reqParts.value(0);
                const QString target = QString::fromUtf8(reqParts.value(1));

                handleRequest(sock, method, target, authHeader, ifNoneMatch, body);
                buffers_.remove(sock);
            });
            connect(sock, &QTcpSocket::disconnected, this, [this, sock]() {
                buffers_.remove(sock);
                sock->deleteLater();
            });
        }
    }

private:
    void sendJson(QTcpSocket *sock, int status, const QByteArray &statusText, const QByteArray &json,
                  const QByteArray &extraHeaders = {}) {
        QByteArray resp;
        resp.append("HTTP/1.1 ").append(QByteArray::number(status)).append(' ').append(statusText).append("\r\n");
        if (!json.isEmpty()) {
            resp.append("Content-Type: application/json\r\n");
        }
        resp.append(extraHeaders);
        resp.append("Content-Length: ").append(QByteArray::number(json.size())).append("\r\n");
        resp.append("Connection: close\r\n\r\n");
        resp.append(json);
        sock->write(resp);
        sock->flush();
        sock->disconnectFromHost();
    }

    void handleRequest(QTcpSocket *sock,
                       const QByteArray &method,
                       const QString &target,
                       const QByteArray &authHeader,
                       const QByteArray &ifNoneMatch,
                       const QByteArray &body) {
        if (target == QLatin1String("/.well-known/oauth-authorization-server")) {
            QJsonObject obj{
                {QStringLiteral("issuer"), baseUrl()},
                {QStringLiteral("authorization_endpoint"), baseUrl() + QStringLiteral("/api/oauth/authorize")},
                {QStringLiteral("token_endpoint"), baseUrl() + QStringLiteral("/api/oauth/token")},
                {QStringLiteral("registration_endpoint"), baseUrl() + QStringLiteral("/api/oauth/register")},
            };
            sendJson(sock, 200, "OK", QJsonDocument(obj).toJson(QJsonDocument::Compact));
            return;
        }

        if (method == "POST" && target == QLatin1String("/api/oauth/register")) {
            QJsonObject obj{
                {QStringLiteral("client_id"), QStringLiteral("client_abc")},
            };
            sendJson(sock, 201, "Created", QJsonDocument(obj).toJson(QJsonDocument::Compact));
            return;
        }

        if (method == "POST" && target == QLatin1String("/api/oauth/token")) {
            const QUrlQuery form(QString::fromUtf8(body));
            const QString verifier = form.queryItemValue(QStringLiteral("code_verifier"));
            if (form.queryItemValue(QStringLiteral("code")) != lastIssuedCode ||
                AuthManager::computeCodeChallengeS256(verifier) != expectedChallenge) {
                sendJson(sock, 400, "Bad Request", R"({"error":"invalid_grant"})");
                return;
            }
            sendJson(sock, 200, "OK",
                     R"({"access_token":"oauth:1:9999999:deadbeef","token_type":"Bearer","expires_in":2592000})");
            return;
        }

        if (target == QLatin1String("/api/auth/me")) {
            if (authHeader == "Bearer 1:abcdef0123456789" ||
                authHeader == "Bearer oauth:1:9999999:deadbeef") {
                sendJson(sock, 200, "OK", R"({"success":true,"username":"alice"})");
            } else {
                sendJson(sock, 401, "Unauthorized", R"({"success":false,"error":"Not authenticated"})");
            }
            return;
        }

        if (target == QLatin1String("/api/library/movies")) {
            ++moviesCalls;
            if (ifNoneMatch == "\"v1\"") {
                sendJson(sock, 304, "Not Modified", {});
                return;
            }
            const QByteArray payload = R"({
              "items": [
                {
                  "id": 10, "account_id": 1, "torrent_id": 100, "file_id": 0,
                  "filename": "Interstellar.2160p.mkv", "short_name": "Interstellar 4K",
                  "size": 70000000000, "sizeFormatted": "65.19 GB",
                  "tmdb_id": 157336, "title": "Interstellar", "year": "2014",
                  "poster_url": "https://img/p.jpg", "backdrop_url": "https://img/b.jpg",
                  "overview": "Space voyage.", "percent": 25, "completed": false
                },
                {
                  "id": 11, "account_id": 1, "torrent_id": 101, "file_id": 0,
                  "filename": "Interstellar.1080p.mkv", "short_name": "Interstellar 1080p",
                  "size": 5000000000, "sizeFormatted": "4.65 GB",
                  "tmdb_id": 157336, "title": "Interstellar", "year": "2014",
                  "poster_url": "https://img/p.jpg", "backdrop_url": "https://img/b.jpg",
                  "overview": "Space voyage.", "percent": 0, "completed": false
                }
              ]
            })";
            sendJson(sock, 200, "OK", payload, "ETag: \"v1\"\r\n");
            return;
        }

        if (target == QLatin1String("/thumbs/a.jpg") || target == QLatin1String("/thumbs/b.jpg")) {
            ++thumbCalls;
            const QByteArray fakeJpg = QByteArray::fromHex("FFD8FFE000104A46494600010101004800480000FFD9");
            QByteArray resp;
            resp.append("HTTP/1.1 200 OK\r\n");
            resp.append("Content-Type: image/jpeg\r\n");
            resp.append("Content-Length: ").append(QByteArray::number(fakeJpg.size())).append("\r\n");
            resp.append("Connection: close\r\n\r\n");
            resp.append(fakeJpg);
            sock->write(resp);
            sock->flush();
            sock->disconnectFromHost();
            return;
        }

        if (method == "POST" && target == QLatin1String("/api/cdn-link")) {
            ++cdnLinkCalls;
            if (cdnLinkCalls == 1) {
                sendJson(sock, 409, "Conflict", R"({"error":"A CDN link request is already in progress"})");
                return;
            }
            sendJson(sock, 200, "OK", R"({"success":true,"url":"https://cdn.torbox.app/stream.mkv"})");
            return;
        }

        sendJson(sock, 404, "Not Found", R"({"error":"Not found"})");
    }

    QTcpServer server_;
    QHash<QTcpSocket *, QByteArray> buffers_;
};

}

class TestAuthAndClient : public QObject {
    Q_OBJECT

private slots:
    void memoryKeyringEmitsWarningAndApiKeySignInWorks() {
        MockRelayServer server;
        QVERIFY(server.start());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config cfg(dir.filePath(QStringLiteral("config.json")));
        cfg.setServerUrl(server.baseUrl());

        auto memStore = std::make_shared<MemorySecretStore>();
        AuthManager emptyAuth(&cfg, memStore);
        QVERIFY(!emptyAuth.isInitializing());
        emptyAuth.restoreSession();
        QVERIFY(!emptyAuth.isInitializing());

        AuthManager auth(&cfg, memStore);
        QVERIFY(auth.ephemeralSessionWarning());
        QVERIFY(auth.keyringWarningMessage().contains(QStringLiteral("sign in again")));

        QSignalSpy signInSpy(&auth, &AuthManager::signInSucceeded);
        auth.signInWithApiKey(QStringLiteral("1:abcdef0123456789"));
        QTRY_COMPARE(signInSpy.count(), 1);
        QVERIFY(auth.isAuthenticated());
        QCOMPARE(auth.username(), QStringLiteral("alice"));
        QCOMPARE(cfg.authMethod(), AuthMethod::ApiKey);
    }

    void oauthPkceLoopbackFlowAndClientEtagAnd409Retry() {
        MockRelayServer server;
        QVERIFY(server.start());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config cfg(dir.filePath(QStringLiteral("config.json")));
        cfg.setServerUrl(server.baseUrl());

        auto persistentStore = std::make_shared<PersistentMockSecretStore>();
        AuthManager auth(&cfg, persistentStore);
        QVERIFY(!auth.ephemeralSessionWarning());

        QNetworkAccessManager helperNam;
        QObject::connect(&auth, &AuthManager::openExternalUrlRequested, this,
                         [&server, &helperNam](const QUrl &authUrl) {
                             const QUrlQuery q(authUrl);
                             server.expectedChallenge = q.queryItemValue(QStringLiteral("code_challenge"));
                             QUrl cb(q.queryItemValue(QStringLiteral("redirect_uri")));
                             QUrlQuery cbQuery;
                             cbQuery.addQueryItem(QStringLiteral("code"), server.lastIssuedCode);
                             cbQuery.addQueryItem(QStringLiteral("state"), q.queryItemValue(QStringLiteral("state")));
                             cb.setQuery(cbQuery);
                             QNetworkReply *r = helperNam.get(QNetworkRequest(cb));
                             QObject::connect(r, &QNetworkReply::finished, r, &QObject::deleteLater);
                         });

        QSignalSpy signInSpy(&auth, &AuthManager::signInSucceeded);
        auth.startOAuthSignIn();
        QTRY_COMPARE_WITH_TIMEOUT(signInSpy.count(), 1, 5000);
        QCOMPARE(auth.username(), QStringLiteral("alice"));
        QCOMPARE(cfg.authMethod(), AuthMethod::OAuth);
        QCOMPARE(persistentStore->readSecret(QStringLiteral("relay_bearer_token")).value(),
                 QStringLiteral("oauth:1:9999999:deadbeef"));

        const QString apiCacheDir = dir.filePath(QStringLiteral("api-cache"));
        {
            RelayClient client(&cfg, &auth);
            client.setCacheDirectory(apiCacheDir);
            client.setConflictRetryDelayMs(25);

            QSignalSpy moviesSpy(&client, &RelayClient::moviesFetched);
            client.fetchMovies();
            QTRY_COMPARE(moviesSpy.count(), 1);
            QCOMPARE(moviesSpy.at(0).at(1).toBool(), false);

            const QList<MovieItem> fetchedMovies = moviesSpy.at(0).at(0).value<QList<MovieItem>>();
            MovieListModel model;
            model.setItems(fetchedMovies);
            QCOMPARE(model.rowCount(), 1);
            QCOMPARE(model.versionsForGroup(0).size(), 2);

            client.fetchMovies();
            QTRY_COMPARE(moviesSpy.count(), 2);
            QCOMPARE(moviesSpy.at(1).at(1).toBool(), true);
            QCOMPARE(server.moviesCalls, 2);

            QSignalSpy cdnSpy(&client, &RelayClient::cdnLinkReady);
            client.requestCdnLink(1, 100, 0);
            QTRY_COMPARE(cdnSpy.count(), 1);
            QCOMPARE(server.cdnLinkCalls, 2);
            QCOMPARE(cdnSpy.at(0).at(3).toString(), QStringLiteral("https://cdn.torbox.app/stream.mkv"));
        }

        Config restoredCfg(dir.filePath(QStringLiteral("config.json")));
        AuthManager restoredAuth(&restoredCfg, persistentStore);
        RelayClient restartedClient(&restoredCfg, &restoredAuth);
        restartedClient.setCacheDirectory(apiCacheDir);
        QSignalSpy restoreAuthSpy(&restoredAuth, &AuthManager::authStateChanged);
        restoredAuth.restoreSession();
        QVERIFY(restoredAuth.isInitializing());
        QTRY_COMPARE(restoreAuthSpy.count(), 1);
        QTRY_VERIFY(!restoredAuth.isInitializing());
        QVERIFY(restoredAuth.isAuthenticated());

        QSignalSpy snapSpy(&restartedClient, &RelayClient::moviesFetched);
        restartedClient.emitCachedLibrarySnapshots();
        QCOMPARE(snapSpy.count(), 1);
        QCOMPARE(snapSpy.at(0).at(1).toBool(), true);
        restartedClient.fetchMovies();
        QTRY_COMPARE(snapSpy.count(), 2);
        QCOMPARE(snapSpy.at(1).at(1).toBool(), true);
        QCOMPARE(server.moviesCalls, 3);

        const QString thumbDir = dir.filePath(QStringLiteral("thumbnails"));
        ThumbnailCache thumbs(thumbDir);
        QSignalSpy thumbSpy(&thumbs, &ThumbnailCache::thumbnailReady);
        const QUrl urlA(server.baseUrl() + QStringLiteral("/thumbs/a.jpg"));
        const QUrl urlB(server.baseUrl() + QStringLiteral("/thumbs/b.jpg"));
        const QUrl urlC(server.baseUrl() + QStringLiteral("/thumbs/c_canceled.jpg"));

        const quint64 reqA = thumbs.nextRequestId();
        const quint64 reqB = thumbs.nextRequestId();
        const quint64 reqC = thumbs.nextRequestId();
        thumbs.requestThumbnail(reqA, urlA);
        thumbs.requestThumbnail(reqB, urlB);
        thumbs.requestThumbnail(reqC, urlC);
        thumbs.cancelRequest(reqC);

        QTRY_COMPARE(thumbSpy.count(), 2);
        QCOMPARE(server.thumbCalls, 2);
        const QString localA = thumbs.cachedFilePath(urlA);
        QVERIFY(!localA.isEmpty());
        QVERIFY(localA.endsWith(QStringLiteral(".jpg")));
        QVERIFY(localA.startsWith(thumbDir));
        QCOMPARE(thumbs.cachedFilePath(urlC), QString());

        const quint64 reqA2 = thumbs.nextRequestId();
        thumbs.requestThumbnail(reqA2, urlA);
        QCOMPARE(thumbSpy.count(), 3);
        QCOMPARE(thumbSpy.at(2).at(1).toBool(), true);
        QCOMPARE(thumbSpy.at(2).at(2).toString(), localA);
        QCOMPARE(server.thumbCalls, 2);
    }

    void fileSecretStorePersistsWithOwnerOnlyPermissions() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString secretPath = dir.filePath(QStringLiteral("secrets/secrets.json"));

        {
            FileSecretStore store(secretPath);
            QVERIFY(store.isPersistent());
            QVERIFY(!store.readSecret(QStringLiteral("relay_bearer_token")).has_value());
            QVERIFY(store.writeSecret(QStringLiteral("relay_bearer_token"), QStringLiteral("tok-123")));
            QVERIFY(store.writeSecret(QStringLiteral("plugin:relay.builtin.syncplay:password"), QStringLiteral("pw")));
        }

        const QFileInfo fi(secretPath);
        QVERIFY(fi.exists());
#ifdef Q_OS_UNIX
        const QFileDevice::Permissions perms = fi.permissions();
        QVERIFY(perms.testFlag(QFileDevice::ReadOwner));
        QVERIFY(perms.testFlag(QFileDevice::WriteOwner));
        QVERIFY(!perms.testFlag(QFileDevice::ReadGroup));
        QVERIFY(!perms.testFlag(QFileDevice::WriteGroup));
        QVERIFY(!perms.testFlag(QFileDevice::ReadOther));
        QVERIFY(!perms.testFlag(QFileDevice::WriteOther));
#endif

        FileSecretStore reloaded(secretPath);
        QCOMPARE(reloaded.readSecret(QStringLiteral("relay_bearer_token")).value(), QStringLiteral("tok-123"));
        QCOMPARE(reloaded.readSecret(QStringLiteral("plugin:relay.builtin.syncplay:password")).value(),
                 QStringLiteral("pw"));
        QVERIFY(reloaded.deleteSecret(QStringLiteral("plugin:relay.builtin.syncplay:password")));
        QVERIFY(!reloaded.readSecret(QStringLiteral("plugin:relay.builtin.syncplay:password")).has_value());
        QCOMPARE(reloaded.readSecret(QStringLiteral("relay_bearer_token")).value(), QStringLiteral("tok-123"));

        QVERIFY(reloaded.deleteSecret(QStringLiteral("relay_bearer_token")));
        QVERIFY(!QFileInfo::exists(secretPath));
    }

    void tvEpisodeModelGroupsDuplicateEpisodes() {
        TvShowDetails details;
        details.showTitle = QStringLiteral("Example Show");

        TvSeasonGroup s1;
        s1.seasonNumber = 1;

        TvEpisodeItem ep1a;
        ep1a.accountId = 1;
        ep1a.torrentId = 10;
        ep1a.fileId = 1;
        ep1a.seasonNumber = 1;
        ep1a.episodeNumber = 1;
        ep1a.filename = QStringLiteral("Example.Show.S01E01.2160p.mkv");
        ep1a.shortName = QStringLiteral("4K Remux");
        ep1a.sizeFormatted = QStringLiteral("8.5 GB");

        TvEpisodeItem ep1b;
        ep1b.accountId = 1;
        ep1b.torrentId = 11;
        ep1b.fileId = 2;
        ep1b.seasonNumber = 1;
        ep1b.episodeNumber = 1;
        ep1b.episodeTitle = QStringLiteral("Pilot");
        ep1b.episodeOverview = QStringLiteral("First episode.");
        ep1b.stillUrl = QStringLiteral("https://img.example/s1e1.jpg");
        ep1b.filename = QStringLiteral("Example.Show.S01E01.1080p.mkv");
        ep1b.shortName = QStringLiteral("1080p WEB-DL");
        ep1b.sizeFormatted = QStringLiteral("2.1 GB");

        TvEpisodeItem ep2;
        ep2.accountId = 1;
        ep2.torrentId = 12;
        ep2.fileId = 3;
        ep2.seasonNumber = 1;
        ep2.episodeNumber = 2;
        ep2.episodeTitle = QStringLiteral("Second");
        ep2.filename = QStringLiteral("Example.Show.S01E02.1080p.mkv");
        ep2.sizeFormatted = QStringLiteral("1.9 GB");

        s1.episodes = {ep1a, ep1b, ep2};
        details.seasons = {s1};

        TvEpisodeListModel model;
        model.setShowDetails(details);

        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.versionsForRow(0).size(), 2);
        QCOMPARE(model.versionsForRow(1).size(), 1);

        const QVariantMap first = model.get(0);
        QCOMPARE(first.value(QStringLiteral("versionCount")).toInt(), 2);
        QCOMPARE(first.value(QStringLiteral("episodeTitle")).toString(), QStringLiteral("Pilot"));
        QCOMPARE(first.value(QStringLiteral("episodeOverview")).toString(), QStringLiteral("First episode."));
        QCOMPARE(first.value(QStringLiteral("stillUrl")).toString(), QStringLiteral("https://img.example/s1e1.jpg"));
        QCOMPARE(model.get(1).value(QStringLiteral("versionCount")).toInt(), 1);

        TvEpisodeItem unnumberedA;
        unnumberedA.accountId = 1;
        unnumberedA.torrentId = 20;
        unnumberedA.fileId = 1;
        unnumberedA.seasonNumber = 1;
        unnumberedA.episodeNumber = 0;

        TvEpisodeItem unnumberedB;
        unnumberedB.accountId = 1;
        unnumberedB.torrentId = 20;
        unnumberedB.fileId = 2;
        unnumberedB.seasonNumber = 1;
        unnumberedB.episodeNumber = 0;

        s1.episodes.append(unnumberedA);
        s1.episodes.append(unnumberedB);
        details.seasons = {s1};
        model.setShowDetails(details);
        QCOMPARE(model.rowCount(), 4);
    }
};

QTEST_MAIN(TestAuthAndClient)
#include "test_auth_and_client.moc"
