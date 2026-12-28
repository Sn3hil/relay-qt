#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/PlaybackCoordinator.h"
#include "core/RelayClient.h"
#include "player/MpvController.h"
#include "plugins/PluginManager.h"
#include "plugins/ThemeManager.h"
#include "ui/AppController.h"

#include <QDir>
#include <QFile>
#include <QJSEngine>
#include <QJSValue>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace relay::core;
using namespace relay::player;
using namespace relay::plugins;
using namespace relay::ui;

namespace {

void writeTextFile(const QString &path, const QByteArray &content) {
    QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
    f.write(content);
    f.close();
}

}

class TestPluginsAndThemes : public QObject {
    Q_OBJECT

private slots:
    void rejectsPathTraversalInManifestsAndStorage() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(resolveContainedPath(dir.path(), QStringLiteral("../outside.json")).isEmpty());
        QVERIFY(resolveContainedPath(dir.path(), QStringLiteral("/etc/passwd")).isEmpty());
        QVERIFY(resolveContainedPath(dir.path(), QStringLiteral(".")).isEmpty());
        QVERIFY(!resolveContainedPath(dir.path(), QStringLiteral("notes/Movie.json")).isEmpty());

        const QString traversalPlugin = dir.filePath(QStringLiteral("bad-id"));
        writeTextFile(traversalPlugin + QStringLiteral("/manifest.json"),
                      "{\"id\":\"../escape\",\"name\":\"Bad\",\"type\":\"extension\"}");
        PluginManifest parsed;
        QString err;
        QVERIFY(!parsePluginManifest(traversalPlugin, false, &parsed, &err));

        const QString colonPlugin = dir.filePath(QStringLiteral("colon-id"));
        writeTextFile(colonPlugin + QStringLiteral("/manifest.json"),
                      "{\"id\":\"a:b\",\"name\":\"Bad\",\"type\":\"extension\"}");
        QVERIFY(!parsePluginManifest(colonPlugin, false, &parsed, &err));

        const QString realRoot = dir.filePath(QStringLiteral("real-root"));
        const QString outsideDir = dir.filePath(QStringLiteral("outside"));
        QVERIFY(QDir().mkpath(realRoot));
        QVERIFY(QDir().mkpath(outsideDir));

        const QString rootAlias = dir.filePath(QStringLiteral("root-alias"));
        if (QFile::link(realRoot, rootAlias)) {
            QVERIFY(!resolveContainedPath(rootAlias, QStringLiteral("notes/Movie.json")).isEmpty());
        }

        const QString escapeLink = QDir(realRoot).filePath(QStringLiteral("escape"));
        if (QFile::link(outsideDir, escapeLink)) {
            QVERIFY(resolveContainedPath(realRoot, QStringLiteral("escape/secret.json")).isEmpty());
        }
    }

    void discoversThemesAndPluginsPermissionsKeybindsAndStorage() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString builtInDir = dir.filePath(QStringLiteral("builtin"));
        const QString userDir = dir.filePath(QStringLiteral("user"));
        const QString dataRoot = dir.filePath(QStringLiteral("data"));
        const QString customNotesDir = dir.filePath(QStringLiteral("custom-notes"));
        QDir().mkpath(builtInDir);
        QDir().mkpath(userDir);
        QDir().mkpath(customNotesDir);

        writeTextFile(userDir + QStringLiteral("/ocean-theme/osd/CustomOsd.qml"),
                      "import QtQuick\nItem { property var theme; property var player; property var appController; "
                      "property string mediaTitle; property string mediaSubtitle; property bool osdVisible; "
                      "property bool isFullscreen; property bool nextEpisodeReady; property string nextEpisodeLabel; "
                      "property bool loadingStream: false; property bool keepOsdOpen: false }\n");
        writeTextFile(userDir + QStringLiteral("/ocean-theme/manifest.json"),
                      "{"
                      "\"id\":\"com.test.ocean\","
                      "\"name\":\"Ocean\","
                      "\"version\":\"1.0.0\","
                      "\"type\":\"theme\","
                      "\"author\":\"Tester\","
                      "\"theme\":{"
                      "\"tokens\":{\"bgCanvas\":\"#020A12\",\"accent\":\"#33CCFF\"},"
                      "\"osdQml\":\"osd/CustomOsd.qml\""
                      "}"
                      "}");

        writeTextFile(userDir + QStringLiteral("/notes/ui/Sidebar.qml"), "import QtQuick\nItem {}\n");
        writeTextFile(userDir + QStringLiteral("/notes/manifest.json"),
                      "{"
                      "\"id\":\"com.test.notes\","
                      "\"name\":\"Timestamp Notes\","
                      "\"version\":\"1.0.0\","
                      "\"type\":\"extension\","
                      "\"defaultEnabled\":true,"
                      "\"permissions\":[\"player.read\",\"storage\",\"storage.userDir\",\"ui.playerSidebar\"],"
                      "\"settingsSchema\":["
                      "{\"key\":\"hotkey\",\"type\":\"keybind\",\"label\":\"Capture\",\"default\":\"Ctrl+N\"},"
                      "{\"key\":\"notesDir\",\"type\":\"directory\",\"label\":\"Folder\",\"default\":\"\"},"
                      "{\"key\":\"token\",\"type\":\"secret\",\"label\":\"Token\",\"default\":\"\"}"
                      "],"
                      "\"actions\":["
                      "{\"id\":\"capture_note\",\"label\":\"Capture\",\"settingKey\":\"hotkey\",\"defaultKeybind\":\"Ctrl+N\"}"
                      "],"
                      "\"ui\":{\"playerSidebar\":{\"title\":\"Notes\",\"qml\":\"ui/Sidebar.qml\",\"width\":360}}"
                      "}");

        writeTextFile(userDir + QStringLiteral("/evil/manifest.json"),
                      "{"
                      "\"id\":\"com.test.evil\","
                      "\"name\":\"Evil\","
                      "\"type\":\"extension\","
                      "\"entryQml\":\"../../outside.qml\""
                      "}");

        Config cfg(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<MemorySecretStore>();
        AuthManager auth(&cfg, store);
        RelayClient client(&cfg, &auth);
        MpvController mpv(&configDummy(&cfg));
        PlaybackCoordinator playback(&client, &mpv);
        AppController app(&cfg, &auth, &client, &playback);
        ThemeManager themeMgr(&cfg);
        PluginManager pm(&cfg, store, &playback, &mpv, &app, &themeMgr);
        pm.setDirectories(builtInDir, userDir, dataRoot);

        QVERIFY(themeMgr.availableThemes().size() == 2);
        themeMgr.selectTheme(QStringLiteral("com.test.ocean"));
        QCOMPARE(themeMgr.tokens().value(QStringLiteral("bgCanvas")).toString(), QStringLiteral("#020A12"));
        QCOMPARE(themeMgr.tokens().value(QStringLiteral("accent")).toString(), QStringLiteral("#33CCFF"));
        QCOMPARE(themeMgr.tokens().value(QStringLiteral("surfaceDialog")).toString(), QStringLiteral("#141416"));
        QVERIFY(themeMgr.customOsdUrl().endsWith(QStringLiteral("CustomOsd.qml")));

        QCOMPARE(pm.discoveryWarnings().size(), 1);
        QCOMPARE(pm.plugins().size(), 1);
        QCOMPARE(pm.activeSidebars().size(), 1);

        auto *bridge = qobject_cast<PluginBridge *>(pm.bridgeForPlugin(QStringLiteral("com.test.notes")));
        QVERIFY(bridge != nullptr);

        bridge->settings()->set(QStringLiteral("token"), QStringLiteral("secret-xyz"));
        QCOMPARE(bridge->settings()->get(QStringLiteral("token")).toString(), QStringLiteral("secret-xyz"));
        bridge->settings()->set(QStringLiteral("token"), QString());
        QVERIFY(!store->readSecret(QStringLiteral("plugin:com.test.notes:token")).has_value());

        QVERIFY(!bridge->storage()->writeJson(QStringLiteral("../escape.json"), QVariantMap{{QStringLiteral("a"), 1}}));
        QVERIFY(!bridge->storage()->writeJson(QStringLiteral("scalar.json"), QStringLiteral("not-an-object")));
        QVERIFY(!bridge->storage()->exists(QStringLiteral("scalar.json")));
        QVERIFY(bridge->storage()->writeJson(QStringLiteral("Arrival.json"),
                                             QVariantMap{{QStringLiteral("title"), QStringLiteral("Arrival")}}));
        QVERIFY(bridge->storage()->exists(QStringLiteral("Arrival.json")));
        QCOMPARE(bridge->storage()->readJson(QStringLiteral("Arrival.json")).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Arrival"));

        bridge->settings()->set(QStringLiteral("notesDir"), customNotesDir);
        QVERIFY(bridge->storage()->writeJson(QStringLiteral("Custom.json"),
                                             QVariantMap{{QStringLiteral("ok"), true}},
                                             QStringLiteral("notesDir")));
        QVERIFY(QFileInfo::exists(customNotesDir + QStringLiteral("/Custom.json")));

        // Saved theme must survive ThemeManager construction before plugins load.
        QCOMPARE(ThemeManager::defaultNoirTokens().value(QStringLiteral("modalScrim")).toString(),
                 QStringLiteral("#9E000000"));
        ThemeManager restartedThemeMgr(&cfg);
        PluginManager restartedPm(&cfg, store, &playback, &mpv, &app, &restartedThemeMgr);
        restartedPm.setDirectories(builtInDir, userDir, dataRoot);
        QCOMPARE(restartedThemeMgr.activeThemeId(), QStringLiteral("com.test.ocean"));
        QCOMPARE(restartedThemeMgr.tokens().value(QStringLiteral("accent")).toString(),
                 QStringLiteral("#33CCFF"));

        // Permission enforcement: notes did NOT ask for player.screenshot
        const QVariantMap shot = bridge->player()->captureScreenshot(QStringLiteral("shot.png"), true);
        QCOMPARE(shot.value(QStringLiteral("ok")).toBool(), false);

        QSignalSpy actSpy(bridge->actions(), &PluginActionsProxy::triggered);
        QVERIFY(pm.dispatchKeyEvent(Qt::Key_N, Qt::ControlModifier));
        QCOMPARE(actSpy.count(), 1);
        QCOMPARE(actSpy.takeFirst().at(0).toString(), QStringLiteral("capture_note"));

        pm.setPluginEnabled(QStringLiteral("com.test.notes"), false);
        QCOMPARE(pm.activeSidebars().size(), 0);
        QVERIFY(!pm.dispatchKeyEvent(Qt::Key_N, Qt::ControlModifier));
    }

    void launchesAndCommunicatesWithSidecarPlugin() {
        const QString catBin = QStandardPaths::findExecutable(QStringLiteral("cat"));
        QVERIFY2(!catBin.isEmpty(), "cat executable required for sidecar echo test");

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString builtInDir = dir.filePath(QStringLiteral("builtin"));
        const QString userDir = dir.filePath(QStringLiteral("user"));
        const QString dataRoot = dir.filePath(QStringLiteral("data"));
        QDir().mkpath(builtInDir);
        QDir().mkpath(userDir);

        writeTextFile(userDir + QStringLiteral("/echo-sidecar/manifest.json"),
                      "{"
                      "\"id\":\"com.test.echo\","
                      "\"name\":\"Echo Sidecar\","
                      "\"version\":\"1.0.0\","
                      "\"type\":\"sidecar\","
                      "\"defaultEnabled\":true,"
                      "\"permissions\":[\"process\"],"
                      "\"sidecar\":{\"command\":\"cat\",\"args\":[]}"
                      "}");

        Config cfg(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<MemorySecretStore>();
        AuthManager auth(&cfg, store);
        RelayClient client(&cfg, &auth);
        MpvController mpv(&cfg);
        PlaybackCoordinator playback(&client, &mpv);
        AppController app(&cfg, &auth, &client, &playback);
        ThemeManager themeMgr(&cfg);
        PluginManager pm(&cfg, store, &playback, &mpv, &app, &themeMgr);
        pm.setDirectories(builtInDir, userDir, dataRoot);

        QVERIFY(pm.isSidecarRunning(QStringLiteral("com.test.echo")));
        QSignalSpy msgSpy(&pm, &PluginManager::sidecarMessageReceived);
        QVERIFY(pm.sendSidecarMessage(QStringLiteral("com.test.echo"),
                                      QJsonObject{{QStringLiteral("hello"), QStringLiteral("world")}}));
        QTRY_COMPARE(msgSpy.count(), 1);
        QCOMPARE(msgSpy.takeFirst().at(1).toJsonObject().value(QStringLiteral("hello")).toString(),
                 QStringLiteral("world"));

        pm.setPluginEnabled(QStringLiteral("com.test.echo"), false);
        QVERIFY(!pm.isSidecarRunning(QStringLiteral("com.test.echo")));
    }

    void exercisesExtendedGenericPluginSdkProcessHttpStorageAndSubtitleForwarding() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString builtInDir = dir.filePath(QStringLiteral("builtin"));
        const QString userDir = dir.filePath(QStringLiteral("user"));
        const QString dataRoot = dir.filePath(QStringLiteral("data"));
        QDir().mkpath(builtInDir);
        QDir().mkpath(userDir);

        // Plugin with process + network + storage + player permissions
        writeTextFile(userDir + QStringLiteral("/sdk-test/ui/Overlay.qml"), "import QtQuick\nItem {}\n");
        writeTextFile(userDir + QStringLiteral("/sdk-test/manifest.json"),
                      "{"
                      "\"id\":\"com.test.sdk\","
                      "\"name\":\"SDK Test\","
                      "\"version\":\"1.0.0\","
                      "\"type\":\"extension\","
                      "\"defaultEnabled\":true,"
                      "\"permissions\":[\"player.read\",\"player.control\",\"storage\",\"network\",\"process\",\"ui.osd\"],"
                      "\"ui\":{\"osdOverlay\":{\"qml\":\"ui/Overlay.qml\",\"slot\":\"seekPreview\"}}"
                      "}");

        // Limited plugin without process or storage permissions
        writeTextFile(userDir + QStringLiteral("/limited/manifest.json"),
                      "{"
                      "\"id\":\"com.test.limited\","
                      "\"name\":\"Limited\","
                      "\"version\":\"1.0.0\","
                      "\"type\":\"extension\","
                      "\"defaultEnabled\":true,"
                      "\"permissions\":[\"player.read\"]"
                      "}");

        // Loopback HTTP server supporting subtitle download, HTTP 404, PK zip, and multipart upload
        QTcpServer httpServer;
        QVERIFY(httpServer.listen(QHostAddress::LocalHost, 0));
        QByteArray lastMultipartBody;
        connect(&httpServer, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket *sock = httpServer.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                connect(sock, &QTcpSocket::readyRead, sock, [sock, buf, &lastMultipartBody]() {
                    buf->append(sock->readAll());
                    const int hdrEnd = buf->indexOf("\r\n\r\n");
                    if (hdrEnd < 0) return;
                    const QByteArray hdrs = buf->left(hdrEnd);
                    int contentLen = 0;
                    for (const QByteArray &line : hdrs.split('\n')) {
                        const QByteArray low = line.toLower();
                        if (low.startsWith("content-length:")) {
                            contentLen = low.mid(15).trimmed().toInt();
                        }
                    }
                    if (buf->size() < hdrEnd + 4 + contentLen) return;

                    const QByteArray firstLine = hdrs.split('\n').first().trimmed();
                    const QByteArray reqBody = buf->mid(hdrEnd + 4, contentLen);
                    QByteArray resp;
                    if (firstLine.startsWith("GET /sub.srt ")) {
                        const QByteArray srt = "1\n00:00:01,000 --> 00:00:02,000\nHello Relay\n";
                        resp = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: " +
                               QByteArray::number(srt.size()) + "\r\nConnection: close\r\n\r\n" + srt;
                    } else if (firstLine.startsWith("GET /zip ")) {
                        const QByteArray pk("PK\x03\x04zipbytes", 12);
                        resp = "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Length: " +
                               QByteArray::number(pk.size()) + "\r\nConnection: close\r\n\r\n" + pk;
                    } else if (firstLine.startsWith("GET /missing ")) {
                        const QByteArray nf("{\"message\":\"Not Found\"}");
                        resp = "HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\nContent-Length: " +
                               QByteArray::number(nf.size()) + "\r\nConnection: close\r\n\r\n" + nf;
                    } else if (firstLine.startsWith("POST /upload ")) {
                        lastMultipartBody = reqBody;
                        const QByteArray ok("{\"status\":\"success\"}");
                        resp = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                               QByteArray::number(ok.size()) + "\r\nConnection: close\r\n\r\n" + ok;
                    }
                    sock->write(resp);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QTcpSocket::deleteLater);
            }
        });

        Config cfg(dir.filePath(QStringLiteral("config.json")));
        cfg.setServerUrl(QStringLiteral("http://127.0.0.1:9"));
        auto store = std::make_shared<MemorySecretStore>();
        AuthManager auth(&cfg, store);
        RelayClient client(&cfg, &auth);
        MpvController mpv(&cfg);
        PlaybackCoordinator playback(&client, &mpv);
        AppController app(&cfg, &auth, &client, &playback);
        ThemeManager themeMgr(&cfg);
        PluginManager pm(&cfg, store, &playback, &mpv, &app, &themeMgr);
        pm.setDirectories(builtInDir, userDir, dataRoot);

        QCOMPARE(pm.activeOsdOverlays().size(), 1);
        QCOMPARE(pm.activeOsdOverlays().first().toMap().value(QStringLiteral("slot")).toString(),
                 QStringLiteral("seekPreview"));

        auto *bridge = qobject_cast<PluginBridge *>(pm.bridgeForPlugin(QStringLiteral("com.test.sdk")));
        QVERIFY(bridge != nullptr);
        auto *limited = qobject_cast<PluginBridge *>(pm.bridgeForPlugin(QStringLiteral("com.test.limited")));
        QVERIFY(limited != nullptr);

        // 1. Metadata forwarding (filename, year, tmdbId) via PlaybackCoordinator -> PluginPlayerProxy
        PlayRequest req;
        req.kind = MediaKind::Movie;
        req.accountId = 1;
        req.torrentId = 2;
        req.fileId = 3;
        req.title = QStringLiteral("Dune: Part Two");
        req.filename = QStringLiteral("Dune.Part.Two.2024.2160p.WEB-DL.x265-GRP.mkv");
        req.year = QStringLiteral("2024");
        req.tmdbId = 693134;
        playback.startPlayback(req);

        QCOMPARE(bridge->player()->filename(), req.filename);
        QCOMPARE(bridge->player()->year(), QStringLiteral("2024"));
        QCOMPARE(bridge->player()->tmdbId(), 693134);
        playback.stopPlayback();

        // 2. Storage text, append, remove, resolveFilePath & containment
        QVERIFY(!bridge->storage()->writeText(QStringLiteral("../escape.txt"), QStringLiteral("nope")));
        QVERIFY(bridge->storage()->resolveFilePath(QStringLiteral("../escape.txt")).isEmpty());
        QVERIFY(bridge->storage()->writeText(QStringLiteral("notes/sample.txt"), QStringLiteral("line1\n")));
        QVERIFY(bridge->storage()->writeText(QStringLiteral("notes/sample.txt"), QStringLiteral("line2\n"), {}, true));
        QCOMPARE(bridge->storage()->readText(QStringLiteral("notes/sample.txt")), QStringLiteral("line1\nline2\n"));
        const QString containedPath = bridge->storage()->resolveFilePath(QStringLiteral("notes/sample.txt"));
        QVERIFY(!containedPath.isEmpty());
        QVERIFY(QFileInfo::exists(containedPath));

        // 3. External subtitle containment check
        const QVariantMap badSub = bridge->player()->addExternalSubtitle(QStringLiteral("/etc/passwd"));
        QCOMPARE(badSub.value(QStringLiteral("ok")).toBool(), false);
        const QVariantMap okSub = bridge->player()->addExternalSubtitle(
            QStringLiteral("notes/sample.txt"), QStringLiteral("Relay Sub"), QStringLiteral("en"));
        QCOMPARE(okSub.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(okSub.value(QStringLiteral("path")).toString(), containedPath);

        // Download subtitle to storage, test 404 doesn't write file, test PK zip inspection, test multipart upload
        QJSEngine js;
        QJSValue apiVal = js.newQObject(bridge);
        QJSEngine::setObjectOwnership(bridge, QJSEngine::CppOwnership);
        js.globalObject().setProperty(QStringLiteral("pluginApi"), apiVal);
        js.globalObject().setProperty(QStringLiteral("limitedApi"), js.newQObject(limited));
        QJSEngine::setObjectOwnership(limited, QJSEngine::CppOwnership);
        js.globalObject().setProperty(QStringLiteral("baseUrl"),
                                      QStringLiteral("http://127.0.0.1:%1").arg(httpServer.serverPort()));

        // Verify process + storage denial on limited plugin
        QJSValue denyProc = js.evaluate(QStringLiteral(
            "var deniedRes = null;"
            "limitedApi.process.run('cat', ['notes/sample.txt'], {}, function(r) { deniedRes = r; });"
        ));
        QVERIFY(!denyProc.isError());
        QTRY_VERIFY(js.globalObject().property(QStringLiteral("deniedRes")).isObject());
        QCOMPARE(js.globalObject().property(QStringLiteral("deniedRes")).property(QStringLiteral("ok")).toBool(), false);

        // Run cat inside plugin storage cleanly
        const QString catBin = QStandardPaths::findExecutable(QStringLiteral("cat"));
        if (!catBin.isEmpty()) {
            QJSValue procRes = js.evaluate(QStringLiteral(
                "var catOut = null;"
                "pluginApi.process.run('cat', ['notes/sample.txt'], { timeoutMs: 5000 }, function(r) { catOut = r; });"
            ));
            QVERIFY(!procRes.isError());
            QTRY_VERIFY(js.globalObject().property(QStringLiteral("catOut")).isObject());
            QCOMPARE(js.globalObject().property(QStringLiteral("catOut")).property(QStringLiteral("ok")).toBool(), true);
            QCOMPARE(js.globalObject().property(QStringLiteral("catOut")).property(QStringLiteral("stdout")).toString(),
                     QStringLiteral("line1\nline2\n"));
        }

        // Download subtitle to storage, test 404 doesn't write file, test PK zip inspection, test multipart upload
        QJSValue httpEval = js.evaluate(QStringLiteral(
            "var dlOk = null, dlMiss = null, dlZip = null, upOk = null;"
            "pluginApi.http.downloadToFile({ url: baseUrl + '/sub.srt' }, 'subs/test.srt', function(r) { dlOk = r; });"
            "pluginApi.http.downloadToFile({ url: baseUrl + '/missing' }, 'subs/miss.srt', function(r) { dlMiss = r; });"
            "pluginApi.http.downloadToFile({ url: baseUrl + '/zip' }, 'subs/zip.srt', function(r) { dlZip = r; });"
            "pluginApi.http.request({"
            "  method: 'POST',"
            "  url: baseUrl + '/upload',"
            "  multipartFields: { api_token: 'tok123' },"
            "  multipartFiles: [{ name: 'file', path: 'notes/sample.txt', filename: 'clip.txt' }]"
            "}, function(err, body, status) { upOk = { err: err, body: body, status: status }; });"
        ));
        QVERIFY(!httpEval.isError());

        QTRY_VERIFY(js.globalObject().property(QStringLiteral("dlOk")).isObject());
        QTRY_VERIFY(js.globalObject().property(QStringLiteral("dlMiss")).isObject());
        QTRY_VERIFY(js.globalObject().property(QStringLiteral("dlZip")).isObject());
        QTRY_VERIFY(js.globalObject().property(QStringLiteral("upOk")).isObject());

        QCOMPARE(js.globalObject().property(QStringLiteral("dlOk")).property(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(bridge->storage()->exists(QStringLiteral("subs/test.srt")), true);
        QCOMPARE(js.globalObject().property(QStringLiteral("dlMiss")).property(QStringLiteral("ok")).toBool(), false);
        QCOMPARE(bridge->storage()->exists(QStringLiteral("subs/miss.srt")), false);
        QCOMPARE(js.globalObject().property(QStringLiteral("dlZip")).property(QStringLiteral("headerHex"))
                     .toString().left(4),
                 QStringLiteral("504b"));
        QCOMPARE(js.globalObject().property(QStringLiteral("upOk")).property(QStringLiteral("status")).toInt(), 200);
        QVERIFY(lastMultipartBody.contains("tok123"));
        QVERIFY(lastMultipartBody.contains("line1\nline2\n"));
        QVERIFY(bridge->storage()->remove(QStringLiteral("subs/test.srt")));
        QCOMPARE(bridge->storage()->exists(QStringLiteral("subs/test.srt")), false);
    }

    void discoversDefaultBuiltinPluginsAndValidatesSubdlLogic() {
        const QString builtInDir = PluginManager::defaultBuiltInPluginsDir();
        QVERIFY2(QFileInfo::exists(builtInDir), qPrintable(builtInDir));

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
        pm.setDirectories(builtInDir, dir.filePath(QStringLiteral("user")), dir.filePath(QStringLiteral("data")));

        // Default built-in plugins: syncplay, thumbfast, subdl, mpv-recognize (+ slate-glass theme)
        for (const QString &expectedId : {
                 QStringLiteral("relay.builtin.syncplay"),
                 QStringLiteral("relay.builtin.thumbfast"),
                 QStringLiteral("relay.builtin.subdl"),
                 QStringLiteral("relay.builtin.recognize"),
             }) {
            QVERIFY2(pm.isPluginEnabled(expectedId), qPrintable(expectedId));
        }

        // Verify SubDL JS filename parsing, release scoring, and unpack_files expansion
        QFile jsFile(QDir(builtInDir).filePath(QStringLiteral("subdl/ui/subdlLogic.js")));
        QVERIFY(jsFile.open(QIODevice::ReadOnly | QIODevice::Text));
        QString jsSrc = QString::fromUtf8(jsFile.readAll());
        jsSrc.replace(QStringLiteral(".pragma library"), QString());

        QJSEngine js;
        QJSValue res = js.evaluate(jsSrc);
        QVERIFY2(!res.isError(), qPrintable(res.toString()));

        QJSValue det = js.evaluate(QStringLiteral(
            "detectFromPlayer({"
            "  filename: 'Dune.Part.Two.2024.2160p.WEB-DL.x265-GRP.mkv',"
            "  title: 'Dune: Part Two',"
            "  year: '2024',"
            "  tmdbId: 693134,"
            "  mediaType: 'movie',"
            "  streamUrl: 'https://cdn.example.invalid/stream/download?token=opaque'"
            "})"
        ));
        QCOMPARE(det.property(QStringLiteral("good")).toBool(), true);
        QCOMPARE(det.property(QStringLiteral("title")).toString(), QStringLiteral("Dune Part Two"));
        QCOMPARE(det.property(QStringLiteral("year")).toInt(), 2024);
        QCOMPARE(det.property(QStringLiteral("tmdbId")).toInt(), 693134);
        QCOMPARE(det.property(QStringLiteral("queryText")).toString(), QStringLiteral("Dune Part Two 2024"));

        QJSValue rows = js.evaluate(QStringLiteral(
            "buildRows(["
            "  { subtitlePage: '/subtitle/111', author: 'a', release_name: 'Other.CAM.x264', language: 'en', hi: false },"
            "  { subtitlePage: '/subtitle/222', author: 'b', language: 'en', unpack_files: ["
            "      { file_n_id: 9, url: '/subtitle/222/9.srt', name: 'Dune.Part.Two.2024.2160p.WEB-DL.x265-GRP.srt', format: 'srt', language: 'en', hi: false }"
            "  ]}"
            "], { season: null, episode: null }, 'Dune.Part.Two.2024.2160p.WEB-DL.x265-GRP', ['en'], false)"
        ));
        QCOMPARE(rows.property(QStringLiteral("length")).toInt(), 2);
        QCOMPARE(rows.property(0).property(QStringLiteral("nid")).toString(), QStringLiteral("222"));
        QVERIFY(rows.property(0).property(QStringLiteral("score")).toInt() >
                rows.property(1).property(QStringLiteral("score")).toInt());
    }

#ifdef Q_OS_MACOS
    void matchesArrowPlayerShortcutsWithKeypadModifier() {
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

        QCOMPARE(pm.matchingPlayerAction(Qt::Key_Left, Qt::KeypadModifier), QStringLiteral("seek_back_short"));
        QCOMPARE(pm.matchingPlayerAction(Qt::Key_Right, Qt::KeypadModifier), QStringLiteral("seek_fwd_short"));
        QCOMPARE(pm.matchingPlayerAction(Qt::Key_Left, Qt::ShiftModifier | Qt::KeypadModifier),
                 QStringLiteral("seek_back_long"));
        QCOMPARE(pm.matchingPlayerAction(Qt::Key_Right, Qt::ShiftModifier | Qt::KeypadModifier),
                 QStringLiteral("seek_fwd_long"));
        QCOMPARE(pm.matchingPlayerAction(Qt::Key_Up, Qt::KeypadModifier), QStringLiteral("volume_up"));
        QCOMPARE(pm.matchingPlayerAction(Qt::Key_Down, Qt::KeypadModifier), QStringLiteral("volume_down"));

        const QString recorded = PluginManager::formatKeySequence(Qt::Key_Right, Qt::KeypadModifier);
        cfg.setPlayerKeybind(QStringLiteral("volume_up"), recorded);
        cfg.setPlayerKeybind(QStringLiteral("seek_fwd_short"), QString());
        QCOMPARE(pm.matchingPlayerAction(Qt::Key_Right, Qt::KeypadModifier), QStringLiteral("volume_up"));
    }
#endif

private:
    static Config &configDummy(Config *c) { return *c; }
};

QTEST_MAIN(TestPluginsAndThemes)
#include "test_plugins_and_themes.moc"
