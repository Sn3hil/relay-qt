#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/PlaybackCoordinator.h"
#include "core/PlayerBackend.h"
#include "core/RelayClient.h"

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace relay::core;

namespace {

class FakePlayerBackend final : public PlayerBackend {
public:
    explicit FakePlayerBackend(QObject *parent = nullptr)
        : PlayerBackend(parent) {}

    void loadStream(const QString &url, double startSeconds) override {
        loadedUrls.append(url);
        loadedStarts.append(startSeconds);
        position_ = startSeconds;
        paused_ = false;
        emit mediaLoaded();
        emit pausedChanged(false);
    }
    void play() override {
        paused_ = false;
        emit pausedChanged(false);
    }
    void pause() override {
        paused_ = true;
        emit pausedChanged(true);
    }
    void togglePause() override { paused_ ? play() : pause(); }
    void stop() override {
        stopped = true;
        paused_ = true;
    }
    void seek(double seconds) override {
        position_ = seconds;
        emit positionChanged(position_);
    }
    void seekRelative(double deltaSeconds) override { seek(position_ + deltaSeconds); }

    bool isPaused() const override { return paused_; }
    bool isBuffering() const override { return false; }
    double position() const override { return position_; }
    double duration() const override { return duration_; }

    void simulateDuration(double dur) {
        duration_ = dur;
        emit durationChanged(dur);
    }
    void simulateTime(double pos) {
        position_ = pos;
        emit positionChanged(pos);
    }
    void simulateEof() { emit mediaEnded(); }

    QStringList loadedUrls;
    QList<double> loadedStarts;
    bool stopped = false;

private:
    bool paused_ = true;
    double position_ = 0.0;
    double duration_ = 0.0;
};

struct ProgressRecord {
    int torrentId = 0;
    int fileId = 0;
    double position = 0.0;
    bool completed = false;
};

class MockPlaybackRelayServer final : public QObject {
public:
    explicit MockPlaybackRelayServer(QObject *parent = nullptr)
        : QObject(parent) {
        connect(&server_, &QTcpServer::newConnection, this, [this]() { onConnection(); });
    }

    bool start() { return server_.listen(QHostAddress::LocalHost, 0); }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server_.serverPort()); }

    QList<ProgressRecord> reportedProgress;
    int nextEpisodeRequests = 0;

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
                int contentLength = 0;
                for (int i = 1; i < lines.size(); ++i) {
                    const QByteArray line = lines.at(i).trimmed();
                    const int colon = line.indexOf(':');
                    if (colon > 0 && line.left(colon).trimmed().toLower() == "content-length") {
                        contentLength = line.mid(colon + 1).trimmed().toInt();
                    }
                }
                if (buf.size() < headerEnd + 4 + contentLength) return;

                const QByteArray body = buf.mid(headerEnd + 4, contentLength);
                const QList<QByteArray> reqParts = lines.first().trimmed().split(' ');
                const QByteArray method = reqParts.value(0);
                const QString target = QString::fromUtf8(reqParts.value(1));
                buffers_.remove(sock);

                handleRequest(sock, method, target, body);
            });
            connect(sock, &QTcpSocket::disconnected, this, [this, sock]() {
                buffers_.remove(sock);
                sock->deleteLater();
            });
        }
    }

    void sendJson(QTcpSocket *sock, int status, const QByteArray &statusText, const QByteArray &json) {
        QByteArray resp;
        resp.append("HTTP/1.1 ").append(QByteArray::number(status)).append(' ').append(statusText).append("\r\n");
        resp.append("Content-Type: application/json\r\n");
        resp.append("Content-Length: ").append(QByteArray::number(json.size())).append("\r\n");
        resp.append("Connection: close\r\n\r\n");
        resp.append(json);
        sock->write(resp);
        sock->flush();
        sock->disconnectFromHost();
    }

    void handleRequest(QTcpSocket *sock, const QByteArray &method, const QString &target, const QByteArray &body) {
        if (target == QLatin1String("/api/auth/me")) {
            sendJson(sock, 200, "OK", R"({"success":true,"username":"alice"})");
            return;
        }
        if (method == "POST" && target == QLatin1String("/api/cdn-link")) {
            sendJson(sock, 200, "OK", R"({"success":true,"url":"https://cdn.torbox.app/ep1.mkv"})");
            return;
        }
        if (target.startsWith(QLatin1String("/api/progress?"))) {
            sendJson(sock, 200, "OK", R"({"position":425.7,"duration":1400,"completed":false})");
            return;
        }
        if (method == "POST" && target == QLatin1String("/api/progress")) {
            const QJsonObject obj = QJsonDocument::fromJson(body).object();
            reportedProgress.append(ProgressRecord{
                obj.value(QStringLiteral("torrent_id")).toInt(),
                obj.value(QStringLiteral("file_id")).toInt(),
                obj.value(QStringLiteral("position")).toDouble(),
                obj.value(QStringLiteral("completed")).toBool(),
            });
            sendJson(sock, 200, "OK", R"({"ok":true})");
            return;
        }
        if (method == "POST" && target == QLatin1String("/api/next-episode")) {
            ++nextEpisodeRequests;
            sendJson(sock, 200, "OK",
                     "{\"next\":{\"url\":\"https://cdn.torbox.app/ep2.mkv\","
                     "\"account_id\":1,\"torrent_id\":54321,\"file_id\":1,"
                     "\"startTime\":\"00:00\",\"season_number\":1,\"episode_number\":2,"
                     "\"filename\":\"S01E02.mkv\",\"episode_title\":\"46 Long\"}}");
            return;
        }
        sendJson(sock, 404, "Not Found", R"({"error":"Not found"})");
    }

    QTcpServer server_;
    QHash<QTcpSocket *, QByteArray> buffers_;
};

} // namespace

class TestPlaybackCoordinator : public QObject {
    Q_OBJECT

private slots:
    void orchestratesResumeProgressPrefetchAndAutoAdvance() {
        MockPlaybackRelayServer server;
        QVERIFY(server.start());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config cfg(dir.filePath(QStringLiteral("config.json")));
        cfg.setServerUrl(server.baseUrl());

        auto memStore = std::make_shared<MemorySecretStore>();
        AuthManager auth(&cfg, memStore);
        QSignalSpy signInSpy(&auth, &AuthManager::signInSucceeded);
        auth.signInWithApiKey(QStringLiteral("1:abcdef0123456789"));
        QTRY_COMPARE(signInSpy.count(), 1);

        RelayClient client(&cfg, &auth);
        FakePlayerBackend backend;
        PlaybackCoordinator coordinator(&client, &backend);
        coordinator.setProgressReportIntervalMs(50);

        PlayRequest req;
        req.kind = MediaKind::TvEpisode;
        req.accountId = 1;
        req.torrentId = 54321;
        req.fileId = 0;
        req.title = QStringLiteral("The Sopranos");
        req.subtitle = QStringLiteral("S01E01 · Pilot");

        coordinator.startPlayback(req);
        QTRY_COMPARE(backend.loadedUrls.size(), 1);
        QCOMPARE(backend.loadedUrls.first(), QStringLiteral("https://cdn.torbox.app/ep1.mkv"));
        QCOMPARE(backend.loadedStarts.first(), 425.0);
        QVERIFY(coordinator.isIdleInhibitRequested());

        backend.simulateDuration(1400.0);
        backend.simulateTime(450.0);

        // Periodic timer or pause triggers /api/progress
        backend.pause();
        QTRY_VERIFY(server.reportedProgress.size() >= 1);
        QVERIFY(!coordinator.isIdleInhibitRequested());
        backend.play();
        QVERIFY(coordinator.isIdleInhibitRequested());

        // Entering last 40s prefetches /api/next-episode
        QSignalSpy nextSpy(&coordinator, &PlaybackCoordinator::nextEpisodeChanged);
        backend.simulateTime(1365.0);
        QTRY_VERIFY(coordinator.hasNextEpisode());
        QCOMPARE(server.nextEpisodeRequests, 1);
        QCOMPARE(coordinator.nextEpisodeLabel(), QStringLiteral("S01E02 · 46 Long"));

        // EOF completes episode 1 and automatically starts episode 2
        backend.simulateEof();
        QTRY_COMPARE(backend.loadedUrls.size(), 2);
        QCOMPARE(backend.loadedUrls.at(1), QStringLiteral("https://cdn.torbox.app/ep2.mkv"));
        QCOMPARE(backend.loadedStarts.at(1), 0.0);
        QCOMPARE(coordinator.currentSubtitle(), QStringLiteral("S01E02 · 46 Long"));
        QTRY_VERIFY(!server.reportedProgress.isEmpty() && server.reportedProgress.last().completed);
        QCOMPARE(server.reportedProgress.last().fileId, 0);

        // User clicking Back inside player must emit stateChanged and transition active -> false
        QSignalSpy stateSpy(&coordinator, &PlaybackCoordinator::stateChanged);
        backend.simulateTime(42.0);
        coordinator.stopPlayback();
        QVERIFY(!coordinator.isActive());
        QVERIFY(!coordinator.isIdleInhibitRequested());
        QVERIFY(stateSpy.count() >= 1);
    }
};

QTEST_MAIN(TestPlaybackCoordinator)
#include "test_playback_coordinator.moc"
