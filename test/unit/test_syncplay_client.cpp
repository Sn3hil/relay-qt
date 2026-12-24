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

    bool sawHello = false;
    QString lastChatSent;

private:
    void handleClientLine(const QByteArray &line) {
        const QJsonObject obj = QJsonDocument::fromJson(line).object();
        if (obj.contains(QStringLiteral("Hello"))) {
            sawHello = true;
            const QJsonObject h = obj.value(QStringLiteral("Hello")).toObject();
            sendJson(QJsonObject{{QStringLiteral("Hello"), QJsonObject{
                {QStringLiteral("username"), h.value(QStringLiteral("username")).toString()},
                {QStringLiteral("room"), h.value(QStringLiteral("room")).toObject()},
                {QStringLiteral("version"), QStringLiteral("1.7.0")},
            }}});
        } else if (obj.contains(QStringLiteral("List"))) {
            sendJson(QJsonObject{{QStringLiteral("List"), QJsonObject{
                {QStringLiteral("movie-room"), QJsonObject{
                    {QStringLiteral("alice"), QJsonObject{
                        {QStringLiteral("file"), QJsonObject{{QStringLiteral("name"), QStringLiteral("Arrival.mkv")}}}
                    }},
                    {QStringLiteral("bob"), QJsonObject{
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
        }
    }

    QTcpServer server_;
    QTcpSocket *clientSock_ = nullptr;
    QByteArray buf_;
};

} // namespace

class TestSyncplayClient : public QObject {
    Q_OBJECT

private slots:
    void connectsExchangesListChatAndAppliesRemoteState() {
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

        // Built-in Syncplay plugin should be discovered and enabled by default
        auto *bridge = qobject_cast<PluginBridge *>(pm.bridgeForPlugin(QStringLiteral("relay.builtin.syncplay")));
        QVERIFY(bridge != nullptr);

        SyncplayClient syncplay;
        syncplay.attachPlayer(bridge->player());

        syncplay.connectToServer(QStringLiteral("127.0.0.1"),
                                 server.port(),
                                 false,
                                 QStringLiteral("alice"),
                                 QStringLiteral("movie-room"),
                                 QStringLiteral("secret"));

        QTRY_VERIFY(syncplay.isConnected());
        QVERIFY(server.sawHello);
        QTRY_COMPARE(syncplay.participants().size(), 2);

        // Chat round-trip
        QSignalSpy chatSpy(&syncplay, &SyncplayClient::chatMessagesChanged);
        syncplay.sendChat(QStringLiteral("starting now"));
        QTRY_COMPARE(server.lastChatSent, QStringLiteral("starting now"));
        QTRY_VERIFY(chatSpy.count() >= 1);
        QCOMPARE(syncplay.chatMessages().last().toMap().value(QStringLiteral("sender")).toString(),
                 QStringLiteral("bob"));

        // Remote state from another peer should unpause mpv without throwing errors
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
    }
};

QTEST_MAIN(TestSyncplayClient)
#include "test_syncplay_client.moc"
