#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/PlaybackCoordinator.h"
#include "core/RelayClient.h"
#include "player/MpvController.h"
#include "plugins/PluginManager.h"
#include "plugins/SyncplayClient.h"
#include "plugins/ThemeManager.h"
#include "ui/AppController.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace relay::core;
using namespace relay::player;
using namespace relay::plugins;
using namespace relay::ui;

namespace {

class MockSyncplayServer final : public QObject {
public:
    explicit MockSyncplayServer(QObject *parent = nullptr)
        : QObject(parent) {
        connect(&server_, &QTcpServer::newConnection, this, [this]() {
            while (server_.hasPendingConnections()) {
                clientSock_ = server_.nextPendingConnection();
                connect(clientSock_, &QTcpSocket::readyRead, this, [this]() {
                    buf_.append(clientSock_->readAll());
                    int nl = -1;
                    while ((nl = buf_.indexOf('\n')) >= 0) {
                        const QByteArray line = buf_.left(nl).trimmed();
                        buf_.remove(0, nl + 1);
                        if (!line.isEmpty()) handleClientLine(line);
                    }
                });
            }
        });
    }

    bool start() { return server_.listen(QHostAddress::LocalHost, 0); }
    quint16 port() const { return server_.serverPort(); }

    void sendJson(const QJsonObject &obj) {
        if (!clientSock_) return;
        QByteArray out = QJsonDocument(obj).toJson(QJsonDocument::Compact);
        out.append("\r\n");
        clientSock_->write(out);
        clientSock_->flush();
    }

    QString startTlsReply = QStringLiteral("false");
    bool replyToHello = true;
    bool sawStartTls = false;
    bool sawHello = false;
    QString lastRealVersion;
    bool lastReadyFeature = false;
    bool sawReadySet = false;
    bool lastReadyValue = false;
    bool sawFileSet = false;
    bool sawRoomInFileSet = false;
    QString lastChatSent;
    int stateSeekCount = 0;

private:
    void handleClientLine(const QByteArray &line) {
        const QJsonObject obj = QJsonDocument::fromJson(line).object();
        if (obj.contains(QStringLiteral("TLS"))) {
            sawStartTls = true;
            if (!startTlsReply.isEmpty()) {
                sendJson(QJsonObject{{QStringLiteral("TLS"), QJsonObject{
                    {QStringLiteral("startTLS"), startTlsReply},
                }}});
            }
        } else if (obj.contains(QStringLiteral("Hello"))) {
            sawHello = true;
            const QJsonObject h = obj.value(QStringLiteral("Hello")).toObject();
            lastRealVersion = h.value(QStringLiteral("realversion")).toString();
            lastReadyFeature = h.value(QStringLiteral("features")).toObject().value(QStringLiteral("readiness")).toBool();
            if (replyToHello) {
                sendJson(QJsonObject{{QStringLiteral("Hello"), QJsonObject{
                    {QStringLiteral("username"), h.value(QStringLiteral("username")).toString()},
                    {QStringLiteral("room"), h.value(QStringLiteral("room")).toObject()},
                    {QStringLiteral("version"), QStringLiteral("1.7.0")},
                    {QStringLiteral("motd"), QStringLiteral("Welcome to mock server")},
                }}});
            }
        } else if (obj.contains(QStringLiteral("Set"))) {
            const QJsonObject s = obj.value(QStringLiteral("Set")).toObject();
            if (s.contains(QStringLiteral("file"))) {
                sawFileSet = true;
                if (s.contains(QStringLiteral("room"))) {
                    sawRoomInFileSet = true;
                }
            }
            if (s.contains(QStringLiteral("ready"))) {
                sawReadySet = true;
                lastReadyValue = s.value(QStringLiteral("ready")).toObject().value(QStringLiteral("isReady")).toBool();
            }
        } else if (obj.contains(QStringLiteral("List"))) {
            sendJson(QJsonObject{{QStringLiteral("List"), QJsonObject{
                {QStringLiteral("movie-room"), QJsonObject{
                    {QStringLiteral("alice"), QJsonObject{
                        {QStringLiteral("isReady"), lastReadyValue},
                        {QStringLiteral("file"), QJsonObject{{QStringLiteral("name"), QStringLiteral("Arrival.mkv")}}}
                    }},
                    {QStringLiteral("bob"), QJsonObject{
                        {QStringLiteral("isReady"), true},
                        {QStringLiteral("file"), QJsonObject{{QStringLiteral("name"), QStringLiteral("Arrival.mkv")}}}
                    }}
                }}
            }}});
        } else if (obj.contains(QStringLiteral("Chat"))) {
            lastChatSent = obj.value(QStringLiteral("Chat")).toString();
            sendJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
                {QStringLiteral("username"), QStringLiteral("bob")},
                {QStringLiteral("message"), QStringLiteral("ready!")},
            }}});
        } else if (obj.contains(QStringLiteral("State"))) {
            if (obj.value(QStringLiteral("State")).toObject()
                    .value(QStringLiteral("playstate")).toObject()
                    .value(QStringLiteral("doSeek")).toBool()) {
                ++stateSeekCount;
            }
        }
    }

    QTcpServer server_;
    QTcpSocket *clientSock_ = nullptr;
    QByteArray buf_;
};

}

class TestSyncplayClient : public QObject {
    Q_OBJECT

private slots:
    void parsesHostAndPortVariants() {
        const auto p1 = SyncplayClient::parseEndpoint(QStringLiteral("europa:8969"), 8999);
        QCOMPARE(p1.host, QStringLiteral("europa"));
        QCOMPARE(p1.port, 8969);

        const auto p2 = SyncplayClient::parseEndpoint(QStringLiteral("tcp://europa:8969/"), 8999);
        QCOMPARE(p2.host, QStringLiteral("europa"));
        QCOMPARE(p2.port, 8969);

        const auto p3 = SyncplayClient::parseEndpoint(QStringLiteral("[::1]:8969"), 8999);
        QCOMPARE(p3.host, QStringLiteral("::1"));
        QCOMPARE(p3.port, 8969);

        const auto p4 = SyncplayClient::parseEndpoint(QStringLiteral("::1"), 8999);
        QCOMPARE(p4.host, QStringLiteral("::1"));
        QCOMPARE(p4.port, 8999);

        const auto p5 = SyncplayClient::parseEndpoint(QStringLiteral("syncplay.pl"), 8999);
        QCOMPARE(p5.host, QStringLiteral("syncplay.pl"));
        QCOMPARE(p5.port, 8999);
    }

    void connectsExchangesListChatReadinessAndAppliesRemoteState() {
        MockSyncplayServer server;
        QVERIFY(server.start());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config cfg(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<MemorySecretStore>();
        AuthManager auth(&cfg, store);
        RelayClient client(&cfg, &auth);
        MpvController mpv(&cfg);
        PlaybackCoordinator playback(&client, &mpv);
        AppController app(&cfg, &auth, &client, &playback);
        ThemeManager themeMgr(&cfg);
        PluginManager pm(&cfg, store, &playback, &mpv, &app, &themeMgr);

        auto *bridge = qobject_cast<PluginBridge *>(pm.bridgeForPlugin(QStringLiteral("relay.builtin.syncplay")));
        QVERIFY(bridge != nullptr);
        QVERIFY(bridge->syncplay() != nullptr);

        SyncplayClient syncplay;
        syncplay.attachPlayer(bridge->player());

        syncplay.connectToServer(QStringLiteral("127.0.0.1"),
                                 server.port(),
                                 QStringLiteral("off"),
                                 false,
                                 QStringLiteral("alice"),
                                 QStringLiteral("movie-room"),
                                 QStringLiteral("secret"));

        QTRY_VERIFY(syncplay.isConnected());
        QVERIFY(server.sawHello);
        QCOMPARE(server.lastRealVersion, QStringLiteral("1.7.0"));
        QVERIFY(server.lastReadyFeature);
        QTRY_COMPARE(syncplay.participants().size(), 2);
        QCOMPARE(syncplay.participants().at(1).toMap().value(QStringLiteral("hasReady")).toBool(), true);

        PlayRequest req;
        req.accountId = 1;
        req.torrentId = 2;
        req.fileId = 3;
        req.title = QStringLiteral("Arrival.mkv");
        playback.startPlayback(req);
        QTRY_VERIFY(server.sawFileSet);
        QVERIFY2(!server.sawRoomInFileSet,
                 "Set.file must not repeat 'room' or Syncplay servers emit a spurious left+doSeek reset");
        playback.stopPlayback();

        syncplay.toggleReady();
        QTRY_VERIFY(server.sawReadySet);
        QCOMPARE(syncplay.isReady(), false);

        QSignalSpy chatSpy(&syncplay, &SyncplayClient::chatMessagesChanged);
        QSignalSpy chatAddedSpy(&syncplay, &SyncplayClient::chatMessageAdded);
        syncplay.sendChat(QStringLiteral("starting now"));
        QTRY_COMPARE(server.lastChatSent, QStringLiteral("starting now"));
        QTRY_VERIFY(chatSpy.count() >= 1);
        QTRY_VERIFY(chatAddedSpy.count() >= 1);
        QCOMPARE(syncplay.chatMessages().last().toMap().value(QStringLiteral("sender")).toString(),
                 QStringLiteral("bob"));
        const QList<QVariant> lastAdded = chatAddedSpy.last();
        QCOMPARE(lastAdded.at(0).toString(), QStringLiteral("bob"));
        QCOMPARE(lastAdded.at(1).toString(), QStringLiteral("ready!"));
        QVERIFY(!lastAdded.at(2).toString().isEmpty());
        QCOMPARE(lastAdded.at(3).toBool(), false);

        server.sendJson(QJsonObject{{QStringLiteral("Set"), QJsonObject{
            {QStringLiteral("user"), QJsonObject{
                {QStringLiteral("carol"), QJsonObject{
                    {QStringLiteral("event"), QJsonObject{{QStringLiteral("joined"), true}}}
                }}
            }}
        }}});
        QTRY_VERIFY(syncplay.chatMessages().last().toMap().value(QStringLiteral("message")).toString()
                        .contains(QStringLiteral("carol joined")));

        server.sendJson(QJsonObject{{QStringLiteral("State"), QJsonObject{
            {QStringLiteral("ping"), QJsonObject{{QStringLiteral("latencyCalculation"), 1.0}}},
            {QStringLiteral("playstate"), QJsonObject{
                {QStringLiteral("position"), 12.5},
                {QStringLiteral("paused"), false},
                {QStringLiteral("doSeek"), true},
                {QStringLiteral("setBy"), QStringLiteral("bob")},
            }}
        }}});
        QTRY_COMPARE(mpv.isPaused(), false);
        QCOMPARE(server.stateSeekCount, 0);
    }

    void autoTlsFallsBackToPlainTcpAndRequiredTlsRejects() {
        MockSyncplayServer server;
        server.startTlsReply = QStringLiteral("false");
        QVERIFY(server.start());

        SyncplayClient autoClient;
        autoClient.connectToServer(QStringLiteral("127.0.0.1:%1").arg(server.port()),
                                   8999,
                                   QStringLiteral("auto"),
                                   false,
                                   QStringLiteral("alice"),
                                   QStringLiteral("movie-room"));
        QTRY_VERIFY(autoClient.isConnected());
        QVERIFY(server.sawStartTls);
        QVERIFY(server.sawHello);
        autoClient.disconnectFromServer();

        MockSyncplayServer strictServer;
        strictServer.startTlsReply = QStringLiteral("false");
        QVERIFY(strictServer.start());

        SyncplayClient reqClient;
        QSignalSpy errSpy(&reqClient, &SyncplayClient::syncError);
        reqClient.connectToServer(QStringLiteral("127.0.0.1"),
                                  strictServer.port(),
                                  QStringLiteral("required"),
                                  false,
                                  QStringLiteral("alice"),
                                  QStringLiteral("movie-room"));
        QTRY_COMPARE(errSpy.count(), 1);
        QVERIFY(!reqClient.isConnected());
        QVERIFY(reqClient.hasError());
        QVERIFY(errSpy.takeFirst().at(0).toString().contains(QStringLiteral("StartTLS")));
    }

    void timesOutWhenHandshakeStallsAndSupportsLegacyTlsMigration() {
        MockSyncplayServer stalledServer;
        stalledServer.replyToHello = false;
        QVERIFY(stalledServer.start());

        SyncplayClient syncplay;
        syncplay.setConnectTimeoutMs(150);
        QSignalSpy errSpy(&syncplay, &SyncplayClient::syncError);
        syncplay.connectToServer(QStringLiteral("127.0.0.1"),
                                 stalledServer.port(),
                                 QStringLiteral("off"),
                                 false,
                                 QStringLiteral("alice"),
                                 QStringLiteral("movie-room"));
        QTRY_COMPARE(errSpy.count(), 1);
        QVERIFY(!syncplay.isConnecting());
        QVERIFY(syncplay.hasError());
        QVERIFY(syncplay.statusText().startsWith(QStringLiteral("Error: Timed out")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config cfg(dir.filePath(QStringLiteral("config.json")));
        cfg.setPluginSettingValue(QStringLiteral("relay.builtin.syncplay"),
                                  QStringLiteral("useTls"),
                                  false);
        auto store = std::make_shared<MemorySecretStore>();
        AuthManager auth(&cfg, store);
        RelayClient client(&cfg, &auth);
        MpvController mpv(&cfg);
        PlaybackCoordinator playback(&client, &mpv);
        AppController app(&cfg, &auth, &client, &playback);
        ThemeManager themeMgr(&cfg);
        PluginManager pm(&cfg, store, &playback, &mpv, &app, &themeMgr);

        auto *bridge = qobject_cast<PluginBridge *>(pm.bridgeForPlugin(QStringLiteral("relay.builtin.syncplay")));
        QVERIFY(bridge != nullptr);
        QCOMPARE(bridge->settings()->get(QStringLiteral("tlsMode")).toString(), QStringLiteral("off"));

        auto *persistentClient = qobject_cast<SyncplayClient *>(bridge->syncplay());
        QVERIFY(persistentClient != nullptr);
        MockSyncplayServer liveServer;
        QVERIFY(liveServer.start());
        persistentClient->connectToServer(QStringLiteral("127.0.0.1"),
                                          liveServer.port(),
                                          QStringLiteral("off"),
                                          false,
                                          QStringLiteral("alice"),
                                          QStringLiteral("movie-room"));
        QTRY_VERIFY(persistentClient->isConnected());
        pm.setPluginEnabled(QStringLiteral("relay.builtin.syncplay"), false);
        QVERIFY(!persistentClient->isConnected());
    }
};

QTEST_MAIN(TestSyncplayClient)
#include "test_syncplay_client.moc"
