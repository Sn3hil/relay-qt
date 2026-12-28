#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/PlaybackCoordinator.h"
#include "core/RelayClient.h"
#include "core/ThumbnailCache.h"
#include "player/MpvController.h"
#include "player/MpvItem.h"
#include "plugins/PluginManager.h"
#include "plugins/SyncplayClient.h"
#include "plugins/ThemeManager.h"
#include "ui/AppController.h"
#include "ui/DiskCacheNetworkFactory.h"
#include "ui/ThumbImageProvider.h"

#include <QDir>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNetworkDiskCache>
#include <QTcpServer>
#include <QTcpSocket>
#include <QWheelEvent>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <mpv/client.h>

using namespace relay::core;
using namespace relay::player;
using namespace relay::plugins;
using namespace relay::ui;

class RecordingSecretStore final : public SecretStore {
public:
    QString backendName() const override { return QStringLiteral("recording"); }
    bool isPersistent() const override { return true; }

    std::optional<QString> readSecret(const QString &key, QString * = nullptr) override {
        readKeys.append(key);
        return values.contains(key) ? std::optional<QString>(values.value(key)) : std::nullopt;
    }
    bool writeSecret(const QString &key, const QString &value, QString * = nullptr) override {
        values.insert(key, value);
        return true;
    }
    bool deleteSecret(const QString &key, QString * = nullptr) override {
        values.remove(key);
        return true;
    }

    QStringList readKeys;
    QHash<QString, QString> values;
};

class TestQmlSmoke : public QObject {
    Q_OBJECT

private slots:
    void loadsMainQmlWithoutWarningsOrErrors() {
        Q_INIT_RESOURCE(relay_qml);
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QQuickStyle::setStyle(QStringLiteral("Basic"));
        QVERIFY(QFontDatabase::addApplicationFont(QStringLiteral(":/relay/assets/fonts/MaterialSymbolsRounded.ttf")) >= 0);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString userDir = dir.filePath(QStringLiteral("user-plugins"));
        const QString dataDir = dir.filePath(QStringLiteral("plugin-data"));
        QVERIFY(QDir().mkpath(userDir + QStringLiteral("/modal-probe/ui")));
        {
            QFile mf(userDir + QStringLiteral("/modal-probe/manifest.json"));
            QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Text));
            mf.write(
                "{"
                "\"id\":\"com.test.modal-probe\","
                "\"name\":\"Modal Probe\","
                "\"version\":\"1.0.0\","
                "\"type\":\"extension\","
                "\"defaultEnabled\":true,"
                "\"permissions\":[\"ui.osd\"],"
                "\"actions\":[{\"id\":\"open_probe\",\"label\":\"Open Modal\",\"defaultKeybind\":\"Ctrl+P\"}],"
                "\"ui\":{\"osdOverlay\":{\"qml\":\"ui/ModalProbe.qml\",\"slot\":\"topRight\"}}"
                "}");
            mf.close();

            QFile qf(userDir + QStringLiteral("/modal-probe/ui/ModalProbe.qml"));
            QVERIFY(qf.open(QIODevice::WriteOnly | QIODevice::Text));
            qf.write(
                "import QtQuick\n"
                "Item {\n"
                "  property var pluginApi: null\n"
                "  property var theme: null\n"
                "  property bool capturesKeys: false\n"
                "  property int enterCount: 0\n"
                "  signal releaseFocusRequested()\n"
                "  function closeModal() { capturesKeys = false; releaseFocusRequested(); }\n"
                "  objectName: \"modalProbeOverlay\"\n"
                "  Connections {\n"
                "    target: pluginApi ? pluginApi.actions : null\n"
                "    ignoreUnknownSignals: true\n"
                "    function onTriggered(id) {\n"
                "      if (id === \"open_probe\") { capturesKeys = true; probeInput.forceActiveFocus(); }\n"
                "    }\n"
                "  }\n"
                "  TextInput {\n"
                "    id: probeInput\n"
                "    objectName: \"modalProbeInput\"\n"
                "    enabled: capturesKeys\n"
                "    Keys.onReturnPressed: function(e) { e.accepted = true; enterCount += 1; }\n"
                "    Keys.onEnterPressed: function(e) { e.accepted = true; enterCount += 1; }\n"
                "  }\n"
                "}\n");
            qf.close();
        }

        Config config(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);
        appController.setMpvController(&mpvController);
        ThemeManager themeManager(&config);
        PluginManager pluginManager(
            &config, store, &playback, &mpvController, &appController, &themeManager);
        pluginManager.setDirectories(
            PluginManager::defaultBuiltInPluginsDir(),
            userDir,
            dataDir);

        qmlRegisterType<MpvItem>("Relay.Player", 1, 0, "MpvItem");
        qmlRegisterType<SyncplayClient>("Relay.Plugins", 1, 0, "SyncplayClient");

        QQmlApplicationEngine engine;
        engine.setNetworkAccessManagerFactory(new DiskCacheNetworkFactory(dir.filePath(QStringLiteral("img-cache"))));
        engine.addImageProvider(QStringLiteral("thumb"), new ThumbImageProvider(&thumbCache));
        const QString thumbUri = appController.thumbnailSource(
            QStringLiteral("https://image.tmdb.org/t/p/w500/x.jpg"), 18.0, 178, 236);
        QVERIFY(thumbUri.startsWith(QStringLiteral("image://thumb/r=36.0,w=356,h=472/")));

        QImage solid(500, 750, QImage::Format_RGB32);
        solid.fill(Qt::red);
        const QImage rounded = ThumbImageResponse::renderRoundedCrop(solid, QSize(356, 472), 36.0);
        QCOMPARE(rounded.size(), QSize(356, 472));
        QCOMPARE(rounded.pixelColor(0, 0).alpha(), 0);
        QCOMPARE(rounded.pixelColor(178, 236).red(), 255);
        QVERIFY(engine.networkAccessManager() != nullptr);
        QVERIFY(qobject_cast<QNetworkDiskCache *>(engine.networkAccessManager()->cache()) != nullptr);

        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlApplicationEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        engine.rootContext()->setContextProperty(QStringLiteral("ctxConfig"), &config);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxAuth"), &auth);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxPlayback"), &playback);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxMpv"), &mpvController);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxApp"), &appController);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxThemeManager"), &themeManager);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxPluginManager"), &pluginManager);

        engine.load(QUrl(QStringLiteral("qrc:/relay/Main.qml")));

        for (const auto &err : qmlWarnings) {
            qWarning() << "QML warning:" << err.toString();
        }
        QVERIFY2(!engine.rootObjects().isEmpty(), "Failed to instantiate Main.qml");
        QCOMPARE(qmlWarnings.size(), 0);

        auto *rootWin = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(rootWin != nullptr);
        QCoreApplication::processEvents();
        QVERIFY2(!store->readKeys.contains(QStringLiteral("plugin:relay.builtin.syncplay:password")),
                 "PluginSettingsForm must remain lazy until expanded");

        QObject *settingsView = nullptr;
        QList<QObject *> objStack{rootWin};
        while (!objStack.isEmpty()) {
            QObject *cur = objStack.takeLast();
            if (cur->property("expandedPluginId").isValid()) {
                settingsView = cur;
                break;
            }
            const auto kids = cur->children();
            for (QObject *k : kids) objStack.append(k);
        }
        QVERIFY(settingsView != nullptr);
        settingsView->setProperty("activeCategory", QStringLiteral("mpv"));
        QCoreApplication::processEvents();
        settingsView->setProperty("activeCategory", QStringLiteral("keybinds"));
        QCoreApplication::processEvents();
        settingsView->setProperty("activeCategory", QStringLiteral("appearance"));
        QCoreApplication::processEvents();
        settingsView->setProperty("activeCategory", QStringLiteral("account"));
        QCoreApplication::processEvents();
        settingsView->setProperty("expandedPluginId", QStringLiteral("relay.builtin.syncplay"));
        QCoreApplication::processEvents();
        QCOMPARE(settingsView->property("activeCategory").toString(), QStringLiteral("plugins"));
        QVERIFY(store->readKeys.contains(QStringLiteral("plugin:relay.builtin.syncplay:password")));
        QCOMPARE(qmlWarnings.size(), 0);

        rootWin->resize(540, 600);
        QCoreApplication::processEvents();
        QCOMPARE(qmlWarnings.size(), 0);

        QQmlComponent osdComp(&engine, QUrl(QStringLiteral("qrc:/relay/player/PlayerOsd.qml")));
        QVERIFY2(osdComp.isReady(), qPrintable(osdComp.errorString()));
        auto *osdItem = qobject_cast<QQuickItem *>(osdComp.createWithInitialProperties({
            {QStringLiteral("width"), 540},
            {QStringLiteral("height"), 600},
            {QStringLiteral("player"), QVariant::fromValue(&mpvController)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("sidebars"), pluginManager.activeSidebars()},
        }));
        QVERIFY(osdItem != nullptr);
        QSignalSpy closeSpy(osdItem, SIGNAL(closePlayerRequested()));
        QMetaObject::invokeMethod(osdItem, "closePlayerRequested");
        QCOMPARE(closeSpy.count(), 1);
        osdItem->setProperty("activePopup", QStringLiteral("menu"));
        QCoreApplication::processEvents();
        osdItem->setProperty("activePopup", QStringLiteral("settings"));
        QCoreApplication::processEvents();
        delete osdItem;

        QQmlComponent mockPlayerComp(&engine);
        mockPlayerComp.setData(R"QML(
import QtQuick
QtObject {
    property bool paused: false
    property bool buffering: false
    property double position: 20
    property double duration: 100
    property double cachedEndTime: 55
    property double cachedDuration: 35
    property var cachedRanges: [{ start: 0, end: 55 }, { start: 70, end: 90 }]
    property double volume: 100
    property bool muted: false
    property double speed: 1.0
    property double brightness: 0
    property double contrast: 0
    property double gamma: 0
    property double saturation: 0
    property double hue: 0
    property double subPos: 100
    property double audioDelay: 0
    property double subDelay: 0
    property bool subVisible: true
    property var audioTracks: []
    property var subtitleTracks: []
    property var chapters: []
    property int activeSubtitleTrack: 0
    property string aspectRatioLabel: "Auto"
}
)QML", QUrl());
        QVERIFY2(mockPlayerComp.isReady(), qPrintable(mockPlayerComp.errorString()));
        QObject *mockPlayer = mockPlayerComp.create();
        QVERIFY(mockPlayer != nullptr);
        auto *wideOsd = qobject_cast<QQuickItem *>(osdComp.createWithInitialProperties({
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 720},
            {QStringLiteral("player"), QVariant::fromValue(mockPlayer)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("sidebars"), QVariantList()},
        }));
        QVERIFY(wideOsd != nullptr);
        QCoreApplication::processEvents();
        auto findItemsByName = [](QQuickItem *rootItem, const QString &name) {
            QList<QQuickItem *> out;
            QList<QQuickItem *> stack{rootItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (cur->objectName() == name) out.append(cur);
                for (QQuickItem *k : cur->childItems()) stack.append(k);
            }
            return out;
        };
        const auto cachedLabels = findItemsByName(wideOsd, QStringLiteral("cachedDurationText"));
        QCOMPARE(cachedLabels.size(), 1);
        QCOMPARE(cachedLabels.first()->property("visible").toBool(), true);
        QCOMPARE(cachedLabels.first()->property("text").toString(), QStringLiteral("Cached 00:35"));
        const auto cachedSegs = findItemsByName(wideOsd, QStringLiteral("seekCachedSegment"));
        QCOMPARE(cachedSegs.size(), 2);
        QVERIFY(cachedSegs.at(0)->width() > 0.0 || cachedSegs.at(1)->width() > 0.0);
        delete wideOsd;
        delete mockPlayer;

        const QVariantList sidebars = pluginManager.activeSidebars();
        QVERIFY(!sidebars.isEmpty());
        const QVariantMap spMeta = sidebars.first().toMap();
        QObject *spBridge = pluginManager.bridgeForPlugin(spMeta.value(QStringLiteral("pluginId")).toString());
        QVERIFY(spBridge != nullptr);
        QQmlComponent sidebarComp(&engine, QUrl(spMeta.value(QStringLiteral("qmlUrl")).toString()));
        QVERIFY2(sidebarComp.isReady(), qPrintable(sidebarComp.errorString()));
        auto *sidebarItem = qobject_cast<QQuickItem *>(sidebarComp.createWithInitialProperties({
            {QStringLiteral("width"), 340},
            {QStringLiteral("height"), 600},
            {QStringLiteral("pluginApi"), QVariant::fromValue(spBridge)},
        }));
        QVERIFY(sidebarItem != nullptr);
        QCOMPARE(sidebarItem->property("requestedWidth").toInt(), 340);
        QMetaObject::invokeMethod(sidebarItem, "loadSettingsFields");
        sidebarItem->setProperty("settingsOpen", true);
        QCoreApplication::processEvents();
        auto *bridgeObj = qobject_cast<PluginBridge *>(spBridge);
        QVERIFY(bridgeObj != nullptr);
        bridgeObj->settings()->set(QStringLiteral("sidebarWidth"), 420);
        bridgeObj->settings()->set(QStringLiteral("fontSize"), 15);
        QCoreApplication::processEvents();
        QCOMPARE(sidebarItem->property("requestedWidth").toInt(), 420);
        QCOMPARE(sidebarItem->property("fontSizePx").toInt(), 15);
        delete sidebarItem;
        QCOMPARE(qmlWarnings.size(), 0);

        QQmlComponent iconComp(&engine, QUrl(QStringLiteral("qrc:/relay/components/MaterialIcon.qml")));
        QVERIFY2(iconComp.isReady(), qPrintable(iconComp.errorString()));
        QObject *iconObj = iconComp.createWithInitialProperties({
            {QStringLiteral("icon"), QStringLiteral("play_arrow")},
            {QStringLiteral("size"), 20},
        });
        QVERIFY(iconObj != nullptr);
        delete iconObj;

        QQmlComponent rndComp(&engine, QUrl(QStringLiteral("qrc:/relay/components/RoundedImage.qml")));
        QVERIFY2(rndComp.isReady(), qPrintable(rndComp.errorString()));
        QObject *rndObj = rndComp.createWithInitialProperties({
            {QStringLiteral("width"), 178},
            {QStringLiteral("height"), 236},
            {QStringLiteral("radius"), 18},
        });
        QVERIFY(rndObj != nullptr);
        delete rndObj;

        QCOMPARE(AppController::formatDuration(65.0), QStringLiteral("01:05"));
        QCOMPARE(AppController::formatDuration(3665.0), QStringLiteral("01:01:05"));

        QCoreApplication::instance()->installEventFilter(&appController);
        QCOMPARE(config.uiScale(), 1.0);
        QKeyEvent plusEv(QEvent::KeyPress, Qt::Key_Plus, Qt::ControlModifier);
        QCoreApplication::sendEvent(rootWin, &plusEv);
        QVERIFY(plusEv.isAccepted());
        QCOMPARE(config.uiScale(), 1.05);

        QWheelEvent wheelUpEv(QPointF(100, 100), QPointF(100, 100), QPoint(0, 0), QPoint(0, 120),
                              Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(rootWin, &wheelUpEv);
        QVERIFY(wheelUpEv.isAccepted());
        QCOMPARE(config.uiScale(), 1.15);

        QKeyEvent minusEv(QEvent::KeyPress, Qt::Key_Minus, Qt::ControlModifier);
        QCoreApplication::sendEvent(rootWin, &minusEv);
        QCOMPARE(config.uiScale(), 1.10);

        QKeyEvent resetEv(QEvent::KeyPress, Qt::Key_0, Qt::ControlModifier);
        QCoreApplication::sendEvent(rootWin, &resetEv);
        QCOMPARE(config.uiScale(), 1.0);

        QCOMPARE(rootWin->property("activeTab").toString(), QStringLiteral("movies"));

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.create();
        QVERIFY(themeObj != nullptr);

        QQmlComponent splashComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/SplashView.qml")));
        QVERIFY2(splashComp.isReady(), qPrintable(splashComp.errorString()));
        QObject *splashObj = splashComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("active"), true},
        });
        QVERIFY(splashObj != nullptr);
        delete splashObj;

        QQmlComponent carouselComp(&engine, QUrl(QStringLiteral("qrc:/relay/components/CarouselNavButtons.qml")));
        QVERIFY2(carouselComp.isReady(), qPrintable(carouselComp.errorString()));
        QQmlComponent lvComp(&engine);
        lvComp.setData("import QtQuick; ListView { width: 400; height: 200 }", QUrl());
        auto *lv = qobject_cast<QQuickItem *>(lvComp.create());
        QVERIFY(lv != nullptr);
        QObject *carouselObj = carouselComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("targetList"), QVariant::fromValue(lv)},
        });
        QVERIFY(carouselObj != nullptr);
        delete carouselObj;
        delete lv;

        QQmlComponent movieDetailsComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/MovieDetailsView.qml")));
        QVERIFY2(movieDetailsComp.isReady(), qPrintable(movieDetailsComp.errorString()));
        QObject *mdObj = movieDetailsComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        });
        QVERIFY(mdObj != nullptr);
        delete mdObj;

        QQmlComponent showDetailsComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/ShowDetailsView.qml")));
        QVERIFY2(showDetailsComp.isReady(), qPrintable(showDetailsComp.errorString()));
        QObject *sdObj = showDetailsComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        });
        QVERIFY(sdObj != nullptr);
        delete sdObj;

        QQmlComponent navComp(&engine, QUrl(QStringLiteral("qrc:/relay/components/TopNavPill.qml")));
        QVERIFY2(navComp.isReady(), qPrintable(navComp.errorString()));
        auto *navItem = qobject_cast<QQuickItem *>(navComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("width"), 640},
        }));
        QVERIFY(navItem != nullptr);
        QQuickWindow testNavWin;
        testNavWin.resize(800, 120);
        navItem->setParentItem(testNavWin.contentItem());
        testNavWin.show();
        testNavWin.requestActivate();
        QSignalSpy searchEditSpy(navItem, SIGNAL(searchTextEdited(QString)));
        QMetaObject::invokeMethod(navItem, "appendSearchAndFocus", Q_ARG(QVariant, QStringLiteral("d")));
        QCOMPARE(navItem->property("searchExpanded").toBool(), true);
        QVERIFY(searchEditSpy.count() >= 1);
        QCOMPARE(searchEditSpy.last().first().toString(), QStringLiteral("d"));
        delete navItem;

        QList<MovieItem> sampleMovies;
        QList<TvShowSummary> sampleShows;
        for (int i = 0; i < 8; ++i) {
            MovieItem m;
            m.accountId = 1;
            m.torrentId = 10 + i;
            m.fileId = 0;
            m.tmdbId = 100 + i;
            m.title = QStringLiteral("Movie %1").arg(i);
            m.year = QStringLiteral("202%1").arg(i);
            m.backdropUrl = QStringLiteral("https://example.com/b%1.jpg").arg(i);
            sampleMovies.append(m);

            TvShowSummary s;
            s.showTitle = QStringLiteral("Show %1").arg(i);
            s.tmdbId = 200 + i;
            s.seasonCount = 2;
            s.startYear = QStringLiteral("2020");
            s.backdropUrl = QStringLiteral("https://example.com/sb%1.jpg").arg(i);
            sampleShows.append(s);
        }
        emit client.moviesFetched(sampleMovies, false);
        emit client.tvShowsFetched(sampleShows, false);
        QCOMPARE(appController.heroHome().size(), 5);
        QCOMPARE(appController.heroMovies().size(), 5);
        QCOMPARE(appController.heroShows().size(), 5);
        QCOMPARE(appController.homeMovies().size(), 8);
        QCOMPARE(appController.homeShows().size(), 8);

        QQmlComponent playerViewComp(&engine, QUrl(QStringLiteral("qrc:/relay/player/PlayerView.qml")));
        QVERIFY2(playerViewComp.isReady(), qPrintable(playerViewComp.errorString()));
        QObject *pvObj = playerViewComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("mpvController"), QVariant::fromValue(&mpvController)},
            {QStringLiteral("playbackCoordinator"), QVariant::fromValue(&playback)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("rootWindow"), QVariant::fromValue(rootWin)},
        });
        QVERIFY(pvObj != nullptr);
        delete pvObj;
        delete themeObj;

        QVERIFY(!pluginManager.activeOsdOverlays().isEmpty());
        QString syncplayOverlayQml;
        for (const QVariant &v : pluginManager.activeOsdOverlays()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("pluginId")).toString() == QLatin1String("relay.builtin.syncplay")) {
                syncplayOverlayQml = m.value(QStringLiteral("qmlUrl")).toString();
                break;
            }
        }
        QVERIFY(!syncplayOverlayQml.isEmpty());
        QQmlComponent ovComp(&engine, QUrl(syncplayOverlayQml));
        QVERIFY2(ovComp.isReady(), qPrintable(ovComp.errorString()));
        auto *ovItem = qobject_cast<QQuickItem *>(ovComp.createWithInitialProperties({
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 720},
            {QStringLiteral("pluginApi"),
             QVariant::fromValue(pluginManager.bridgeForPlugin(QStringLiteral("relay.builtin.syncplay")))},
        }));
        QVERIFY(ovItem != nullptr);
        QVariant openedWhenDisconnected;
        QVERIFY(QMetaObject::invokeMethod(ovItem, "openQuickChat", Q_RETURN_ARG(QVariant, openedWhenDisconnected)));
        QCOMPARE(openedWhenDisconnected.toBool(), false);
        QCOMPARE(ovItem->property("quickChatOpen").toBool(), false);
        delete ovItem;

        QVERIFY(!pluginManager.activeSidebars().isEmpty());
        QString syncplayQml;
        for (const QVariant &v : pluginManager.activeSidebars()) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("pluginId")).toString() == QLatin1String("relay.builtin.syncplay")) {
                syncplayQml = m.value(QStringLiteral("qmlUrl")).toString();
                break;
            }
        }
        QVERIFY(!syncplayQml.isEmpty());
        QQmlComponent sbComp(&engine, QUrl(syncplayQml));
        QVERIFY2(sbComp.isReady(), qPrintable(sbComp.errorString()));
        QObject *sbObj = sbComp.createWithInitialProperties({
            {QStringLiteral("pluginApi"),
             QVariant::fromValue(pluginManager.bridgeForPlugin(QStringLiteral("relay.builtin.syncplay")))},
        });
        QVERIFY(sbObj != nullptr);
        delete sbObj;
        QCOMPARE(qmlWarnings.size(), 0);
    }

    void verifiesBrowseFocusClipAndCardCursors() {
        Q_INIT_RESOURCE(relay_qml);
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QQuickStyle::setStyle(QStringLiteral("Basic"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config config(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);

        QList<MovieItem> movies;
        QList<TvShowSummary> shows;
        for (int i = 0; i < 18; ++i) {
            MovieItem m;
            m.accountId = 1;
            m.torrentId = 10 + i;
            m.fileId = 0;
            m.tmdbId = 100 + i;
            m.title = QStringLiteral("Movie %1").arg(i);
            m.year = QStringLiteral("202%1").arg(i);
            movies.append(m);

            TvShowSummary s;
            s.showTitle = QStringLiteral("Show %1").arg(i);
            s.tmdbId = 200 + i;
            s.seasonCount = 2;
            s.startYear = QStringLiteral("2020");
            shows.append(s);
        }
        emit client.moviesFetched(movies, false);
        emit client.tvShowsFetched(shows, false);

        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("thumb"), new ThumbImageProvider(&thumbCache));
        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.create();
        QVERIFY(themeObj != nullptr);

        QQmlComponent browseHarnessComp(&engine);
        browseHarnessComp.setData(R"QML(
import QtQuick
import "qrc:/relay/components"
import "qrc:/relay/views"

Window {
    id: win
    width: 1280
    height: 832
    visible: true
    required property var theme
    required property var appController

    BrowseView {
        id: bv
        objectName: "browseView"
        anchors.fill: parent
        theme: win.theme
        appController: win.appController
        mode: "movies"
        onMoveFocusToTopNav: nav.focusActiveTabButton()
    }

    TopNavPill {
        id: nav
        objectName: "topNav"
        anchors.top: parent.top
        anchors.topMargin: 12
        anchors.horizontalCenter: parent.horizontalCenter
        z: 50
        theme: win.theme
        activeTab: bv.mode
        onMoveFocusDownRequested: bv.focusPrimary(false)
    }
}
)QML", QUrl());
        QVERIFY2(browseHarnessComp.isReady(), qPrintable(browseHarnessComp.errorString()));
        auto *browseWin = qobject_cast<QQuickWindow *>(browseHarnessComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
        }));
        QVERIFY(browseWin != nullptr);
        browseWin->show();
        browseWin->requestActivate();
        QCoreApplication::processEvents();

        auto *topNav = browseWin->findChild<QQuickItem *>(QStringLiteral("topNav"));
        auto *browseView = browseWin->findChild<QQuickItem *>(QStringLiteral("browseView"));
        QVERIFY(topNav != nullptr);
        QVERIFY(browseView != nullptr);

        auto findChildItemsByCheck = [](QQuickItem *rootItem, auto &&pred) {
            QList<QQuickItem *> found;
            QList<QQuickItem *> stack{rootItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (pred(cur)) found.append(cur);
                const auto children = cur->childItems();
                for (QQuickItem *c : children) stack.append(c);
            }
            return found;
        };

        QMetaObject::invokeMethod(topNav, "focusActiveTabButton");
        QCoreApplication::processEvents();
        QVERIFY(browseWin->activeFocusItem() != nullptr);

        QKeyEvent downKey(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QCoreApplication::sendEvent(browseWin, &downKey);
        QCoreApplication::processEvents();

        QQuickItem *heroBtn = browseWin->activeFocusItem();
        QVERIFY(heroBtn != nullptr);
        QVERIFY(heroBtn->parentItem() != topNav);

        const auto gridCards = findChildItemsByCheck(browseView, [](QQuickItem *it) {
            return it->property("keyboardFocused").isValid() && it->property("title").isValid() &&
                   it->isVisible() && it->y() == 0;
        });
        QVERIFY(!gridCards.isEmpty());
        for (QQuickItem *card : gridCards) {
            QCOMPARE(card->property("keyboardFocused").toBool(), false);
        }

        QKeyEvent downFromHero(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QCoreApplication::sendEvent(browseWin, &downFromHero);
        QCoreApplication::processEvents();

        QVERIFY(!heroBtn->hasActiveFocus());
        QVERIFY(browseWin->activeFocusItem() != nullptr);
        QVERIFY(browseWin->activeFocusItem() != heroBtn);
        int focusedCount = 0;
        for (QQuickItem *card : gridCards) {
            if (card->property("keyboardFocused").toBool()) ++focusedCount;
        }
        QCOMPARE(focusedCount, 1);

        auto findActiveGrid = [&](const QString &prefix) -> QQuickItem * {
            const auto grids = findChildItemsByCheck(browseView, [](QQuickItem *it) {
                return it->property("cols").isValid() && it->property("currentIndex").isValid() &&
                       it->property("contentY").isValid() && it->isVisible();
            });
            for (QQuickItem *g : grids) {
                const auto cards = findChildItemsByCheck(g, [&](QQuickItem *it) {
                    return it->property("keyboardFocused").isValid() &&
                           it->property("title").toString().startsWith(prefix);
                });
                if (!cards.isEmpty()) return g;
            }
            return nullptr;
        };

        auto countFocusedCardsInGrid = [&](QQuickItem *grid, QString *focusedTitle = nullptr) {
            int count = 0;
            const auto cards = findChildItemsByCheck(grid, [](QQuickItem *it) {
                return it->property("keyboardFocused").isValid() && it->property("title").isValid() &&
                       it->isVisible();
            });
            for (QQuickItem *card : cards) {
                if (card->property("keyboardFocused").toBool()) {
                    ++count;
                    if (focusedTitle) *focusedTitle = card->property("title").toString();
                }
            }
            return count;
        };

        auto sendKey = [&](Qt::Key key) {
            QKeyEvent ev(QEvent::KeyPress, key, Qt::NoModifier);
            QCoreApplication::sendEvent(browseWin, &ev);
            QCoreApplication::processEvents();
        };

        auto verifyGridNavigation = [&](const QString &prefix) {
            QQuickItem *grid = findActiveGrid(prefix);
            QVERIFY(grid != nullptr);
            const int cols = grid->property("cols").toInt();
            QVERIFY(cols >= 2);
            QCOMPARE(grid->property("currentIndex").toInt(), 0);
            const qreal initialContentY = grid->property("contentY").toReal();

            const auto liveCards = findChildItemsByCheck(grid, [](QQuickItem *it) {
                return it->property("keyboardFocused").isValid() && it->property("title").isValid() &&
                       it->isVisible() && it->width() > 50;
            });
            QVERIFY(!liveCards.isEmpty());
            for (QQuickItem *card : liveCards) {
                const qreal w = card->property("cardWidth").toReal();
                const qreal h = card->property("cardHeight").toReal();
                QVERIFY(w > 0 && h > 0);
                QVERIFY2(qAbs((h / w) - 1.5) < 0.02, qPrintable(QStringLiteral("Expected 2:3 grid card, got %1x%2").arg(w).arg(h)));
            }

            QString focusedTitle;
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 0").arg(prefix));

            sendKey(Qt::Key_Right);
            QCOMPARE(grid->property("currentIndex").toInt(), 1);
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 1").arg(prefix));

            sendKey(Qt::Key_Down);
            QCOMPARE(grid->property("currentIndex").toInt(), 1 + cols);
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 %2").arg(prefix).arg(1 + cols));

            sendKey(Qt::Key_Down);
            QCOMPARE(grid->property("currentIndex").toInt(), 1 + 2 * cols);
            QVERIFY(grid->property("contentY").toReal() > initialContentY);
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 %2").arg(prefix).arg(1 + 2 * cols));

            sendKey(Qt::Key_Left);
            QCOMPARE(grid->property("currentIndex").toInt(), 2 * cols);
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 %2").arg(prefix).arg(2 * cols));

            sendKey(Qt::Key_Up);
            QCOMPARE(grid->property("currentIndex").toInt(), cols);
            QCOMPARE(countFocusedCardsInGrid(grid), 1);
            sendKey(Qt::Key_Up);
            QCOMPARE(grid->property("currentIndex").toInt(), 0);
            QCOMPARE(countFocusedCardsInGrid(grid), 1);
            sendKey(Qt::Key_Up);
            QCOMPARE(countFocusedCardsInGrid(grid), 0);
            QQuickItem *currentHeroBtn = browseWin->activeFocusItem();
            QVERIFY(currentHeroBtn != nullptr);

            grid->setProperty("currentIndex", 2 * cols);
            QCoreApplication::processEvents();
            QMetaObject::invokeMethod(browseView, "focusPrimary", Q_ARG(QVariant, false));
            QCoreApplication::processEvents();
            QCOMPARE(grid->property("currentIndex").toInt(), 0);
            QCOMPARE(countFocusedCardsInGrid(grid), 0);
            sendKey(Qt::Key_Down);
            QCOMPARE(grid->property("currentIndex").toInt(), 0);
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 0").arg(prefix));

            sendKey(Qt::Key_Up);
            QCOMPARE(countFocusedCardsInGrid(grid), 0);
            sendKey(Qt::Key_Tab);
            QCOMPARE(grid->property("currentIndex").toInt(), 0);
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 0").arg(prefix));

            sendKey(Qt::Key_Up);
            grid->setProperty("currentIndex", 2 * cols);
            QCoreApplication::processEvents();
            QMetaObject::invokeMethod(browseView, "focusPrimary", Q_ARG(QVariant, false));
            QCoreApplication::processEvents();
            grid->setProperty("currentIndex", cols + 1);
            QCoreApplication::processEvents();
            QObject *activeHeroItem = (prefix == QStringLiteral("Movie"))
                                          ? browseView->property("moviesHeroItem").value<QObject *>()
                                          : browseView->property("showsHeroItem").value<QObject *>();
            QVERIFY(activeHeroItem != nullptr);
            QMetaObject::invokeMethod(activeHeroItem, "focusCta");
            QCoreApplication::processEvents();
            sendKey(Qt::Key_Down);
            QCOMPARE(grid->property("currentIndex").toInt(), 0);
            QCOMPARE(countFocusedCardsInGrid(grid, &focusedTitle), 1);
            QCOMPARE(focusedTitle, QStringLiteral("%1 0").arg(prefix));

            sendKey(Qt::Key_Up);
            QCOMPARE(countFocusedCardsInGrid(grid), 0);
        };

        verifyGridNavigation(QStringLiteral("Movie"));

        browseView->setProperty("mode", QStringLiteral("shows"));
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            QQuickItem *g = findActiveGrid(QStringLiteral("Show"));
            return g != nullptr && browseView->property("showsHeroItem").value<QObject *>() != nullptr;
        })(), 2000);
        QMetaObject::invokeMethod(browseView, "focusPrimary", Q_ARG(QVariant, false));
        QCoreApplication::processEvents();
        sendKey(Qt::Key_Down);
        verifyGridNavigation(QStringLiteral("Show"));

        const int hoverPad = browseView->property("rowCardHoverPad").toInt();
        QVERIFY(hoverPad >= 8);
        const qreal rowW = browseView->property("rowCardW").toReal();
        const qreal rowH = browseView->property("rowCardH").toReal();
        QVERIFY2(qAbs((rowH / rowW) - 1.5) < 0.02, qPrintable(QStringLiteral("Expected 2:3 home card, got %1x%2").arg(rowW).arg(rowH)));
        browseView->setProperty("mode", QStringLiteral("home"));
        QList<QQuickItem *> homeCards;
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            const auto remainingGridCards = findChildItemsByCheck(browseView, [](QQuickItem *it) {
                return it->property("keyboardFocused").isValid() && it->property("title").isValid() &&
                       it->isVisible() && it->y() == 0;
            });
            if (!remainingGridCards.isEmpty()) return false;
            homeCards = findChildItemsByCheck(browseView, [hoverPad](QQuickItem *it) {
                return it->property("keyboardFocused").isValid() && it->property("title").isValid() &&
                       it->isVisible() && qRound(it->y()) == hoverPad && it->width() > 50;
            });
            return !homeCards.isEmpty();
        })(), 2000);

        const auto homeCarousels = findChildItemsByCheck(browseView, [](QQuickItem *it) {
            return it->property("orientation").isValid() &&
                   it->property("orientation").toInt() == 1 &&
                   it->isVisible();
        });
        QVERIFY(homeCarousels.size() >= 2);
        for (QQuickItem *lv : homeCarousels) {
            QQuickItem *wrapper = lv->parentItem();
            QVERIFY(wrapper != nullptr);
            QCOMPARE(wrapper->clip(), true);
            QCOMPARE(lv->clip(), false);
            QVERIFY(qRound(lv->x()) >= hoverPad);
            QVERIFY(qRound(wrapper->width() - (lv->x() + lv->width())) >= hoverPad);
        }

        QQuickItem *firstHomeCard = nullptr;
        QPointF cardCenterScene;
        const QRectF winBounds(0, 0, browseWin->width(), browseWin->height());
        for (QQuickItem *card : homeCards) {
            const qreal w = card->property("cardWidth").toReal();
            const qreal h = card->property("cardHeight").toReal();
            QVERIFY2(qAbs((h / w) - 1.5) < 0.02, qPrintable(QStringLiteral("Expected 2:3 home card, got %1x%2").arg(w).arg(h)));
            const QPointF p = card->mapToScene(QPointF(card->width() * 0.5, card->height() * 0.5));
            if (winBounds.contains(p)) {
                firstHomeCard = card;
                cardCenterScene = p;
                break;
            }
        }
        QVERIFY(firstHomeCard != nullptr);
        QMouseEvent hoverMove(QEvent::MouseMove, cardCenterScene, browseWin->mapToGlobal(cardCenterScene),
                              Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(browseWin, &hoverMove);
        QCoreApplication::processEvents();
        QCOMPARE(browseWin->cursor().shape(), Qt::PointingHandCursor);

        const QString poster23Uri = appController.thumbnailSource(
            QStringLiteral("https://image.tmdb.org/t/p/w500/p.jpg"), 18.0, 178, 267);
        QVERIFY(poster23Uri.startsWith(QStringLiteral("image://thumb/r=36.0,w=356,h=534/")));
        QCOMPARE(AppController::localPathFromUrl(QUrl(QStringLiteral("file:///tmp/My%20Subs/ep%201.srt"))),
                 QStringLiteral("/tmp/My Subs/ep 1.srt"));

        delete browseWin;
        delete themeObj;
        QCOMPARE(qmlWarnings.size(), 0);
    }

    void verifiesSyncplayOverlayQuickChatKeyboardFlow() {
        Q_INIT_RESOURCE(relay_qml);
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QQuickStyle::setStyle(QStringLiteral("Basic"));

        QTcpServer mockServer;
        QVERIFY(mockServer.listen(QHostAddress::LocalHost, 0));
        QTcpSocket *serverSock = nullptr;
        QByteArray serverBuf;
        QString lastChatReceived;
        auto sendServerJson = [&](const QJsonObject &obj) {
            if (!serverSock) return;
            QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact);
            line.append("\r\n");
            serverSock->write(line);
            serverSock->flush();
        };
        connect(&mockServer, &QTcpServer::newConnection, this, [&]() {
            serverSock = mockServer.nextPendingConnection();
            connect(serverSock, &QTcpSocket::readyRead, this, [&]() {
                serverBuf.append(serverSock->readAll());
                int nl = -1;
                while ((nl = serverBuf.indexOf('\n')) >= 0) {
                    const QByteArray raw = serverBuf.left(nl).trimmed();
                    serverBuf.remove(0, nl + 1);
                    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
                    if (obj.contains(QStringLiteral("Hello"))) {
                        const QJsonObject h = obj.value(QStringLiteral("Hello")).toObject();
                        sendServerJson(QJsonObject{{QStringLiteral("Hello"), QJsonObject{
                            {QStringLiteral("username"), h.value(QStringLiteral("username")).toString()},
                            {QStringLiteral("room"), h.value(QStringLiteral("room")).toObject()},
                            {QStringLiteral("version"), QStringLiteral("1.7.0")},
                        }}});
                    } else if (obj.contains(QStringLiteral("Chat"))) {
                        lastChatReceived = obj.value(QStringLiteral("Chat")).toString();
                    }
                }
            });
        });

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString userDir = dir.filePath(QStringLiteral("user-plugins"));
        const QString dataDir = dir.filePath(QStringLiteral("plugin-data"));
        QVERIFY(QDir().mkpath(userDir + QStringLiteral("/modal-probe/ui")));
        {
            QFile mf(userDir + QStringLiteral("/modal-probe/manifest.json"));
            QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Text));
            mf.write(
                "{"
                "\"id\":\"com.test.modal-probe\","
                "\"name\":\"Modal Probe\","
                "\"version\":\"1.0.0\","
                "\"type\":\"extension\","
                "\"defaultEnabled\":true,"
                "\"permissions\":[\"ui.osd\"],"
                "\"actions\":[{\"id\":\"open_probe\",\"label\":\"Open Modal\",\"defaultKeybind\":\"Ctrl+P\"}],"
                "\"ui\":{\"osdOverlay\":{\"qml\":\"ui/ModalProbe.qml\",\"slot\":\"topRight\"}}"
                "}");
            mf.close();

            QFile qf(userDir + QStringLiteral("/modal-probe/ui/ModalProbe.qml"));
            QVERIFY(qf.open(QIODevice::WriteOnly | QIODevice::Text));
            qf.write(
                "import QtQuick\n"
                "Item {\n"
                "  property var pluginApi: null\n"
                "  property var theme: null\n"
                "  property bool capturesKeys: false\n"
                "  property int enterCount: 0\n"
                "  signal releaseFocusRequested()\n"
                "  function closeModal() { capturesKeys = false; releaseFocusRequested(); }\n"
                "  objectName: \"modalProbeOverlay\"\n"
                "  Connections {\n"
                "    target: pluginApi ? pluginApi.actions : null\n"
                "    ignoreUnknownSignals: true\n"
                "    function onTriggered(id) {\n"
                "      if (id === \"open_probe\") { capturesKeys = true; probeInput.forceActiveFocus(); }\n"
                "    }\n"
                "  }\n"
                "  TextInput {\n"
                "    id: probeInput\n"
                "    objectName: \"modalProbeInput\"\n"
                "    enabled: capturesKeys\n"
                "    Keys.onReturnPressed: function(e) { e.accepted = true; enterCount += 1; }\n"
                "    Keys.onEnterPressed: function(e) { e.accepted = true; enterCount += 1; }\n"
                "  }\n"
                "}\n");
            qf.close();
        }

        Config config(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);
        appController.setMpvController(&mpvController);
        ThemeManager themeManager(&config);
        PluginManager pluginManager(
            &config, store, &playback, &mpvController, &appController, &themeManager);
        pluginManager.setDirectories(
            PluginManager::defaultBuiltInPluginsDir(),
            userDir,
            dataDir);

        qmlRegisterType<MpvItem>("Relay.Player", 1, 0, "MpvItem");
        qmlRegisterType<SyncplayClient>("Relay.Plugins", 1, 0, "SyncplayClient");

        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("thumb"), new ThumbImageProvider(&thumbCache));
        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.create();
        QVERIFY(themeObj != nullptr);

        QQuickWindow win;
        win.resize(1280, 720);
        win.show();
        win.requestActivate();

        QQmlComponent pvComp(&engine, QUrl(QStringLiteral("qrc:/relay/player/PlayerView.qml")));
        QVERIFY2(pvComp.isReady(), qPrintable(pvComp.errorString()));
        auto *pvItem = qobject_cast<QQuickItem *>(pvComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("mpvController"), QVariant::fromValue(&mpvController)},
            {QStringLiteral("playbackCoordinator"), QVariant::fromValue(&playback)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("pluginManager"), QVariant::fromValue(&pluginManager)},
            {QStringLiteral("rootWindow"), QVariant::fromValue(&win)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 720},
        }));
        QVERIFY(pvItem != nullptr);
        pvItem->setParentItem(win.contentItem());
        QCoreApplication::processEvents();

        auto findByName = [](QQuickItem *rootItem, const QString &name) -> QQuickItem * {
            QList<QQuickItem *> stack{rootItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (cur->objectName() == name) return cur;
                const auto kids = cur->childItems();
                for (QQuickItem *k : kids) stack.append(k);
            }
            return nullptr;
        };

        // Disconnected: Enter must not open quick chat.
        pvItem->forceActiveFocus();
        pvItem->setProperty("osdVisible", false);
        QKeyEvent enterDiscPress(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterDiscPress);
        QCoreApplication::processEvents();
        QQuickItem *chatInput = findByName(pvItem, QStringLiteral("syncplayQuickChatInput"));
        QVERIFY(chatInput != nullptr);
        QCOMPARE(chatInput->isEnabled(), false);

        auto *bridge = qobject_cast<PluginBridge *>(
            pluginManager.bridgeForPlugin(QStringLiteral("relay.builtin.syncplay")));
        QVERIFY(bridge != nullptr);
        auto *sp = qobject_cast<SyncplayClient *>(bridge->syncplay());
        QVERIFY(sp != nullptr);
        sp->connectToServer(QStringLiteral("127.0.0.1"),
                            mockServer.serverPort(),
                            QStringLiteral("off"),
                            false,
                            QStringLiteral("alice"),
                            QStringLiteral("movie-room"));
        QTRY_VERIFY(sp->isConnected());

        // Incoming chat populates active overlay buffer without waking OSD.
        pvItem->setProperty("osdVisible", false);
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("hello fullscreen!")},
        }}});
        QQuickItem *overlayItem = findByName(pvItem, QStringLiteral("syncplayOverlayRoot"));
        QVERIFY(overlayItem != nullptr);
        QQuickItem *toastList = findByName(pvItem, QStringLiteral("syncplayOverlayToasts"));
        QVERIFY(toastList != nullptr);
        QTRY_VERIFY(toastList->property("count").toInt() >= 2);
        QCOMPARE(toastList->isVisible(), true);

        // Verify defaults: enabled, 0% background opacity, 14px font size, 5s inactivity timeout, 8-line cap.
        QCOMPARE(bridge->settings()->get(QStringLiteral("chatOverlayEnabled")).toBool(), true);
        QCOMPARE(bridge->settings()->get(QStringLiteral("chatOverlayOpacity")).toInt(), 0);
        QCOMPARE(bridge->settings()->get(QStringLiteral("chatOverlayFontSize")).toInt(), 14);
        QCOMPARE(overlayItem->property("bgOpacityPct").toInt(), 0);
        QCOMPARE(overlayItem->property("fontSizePx").toInt(), 14);
        QCOMPARE(overlayItem->property("maxVisibleMessages").toInt(), 8);
        QCOMPARE(overlayItem->property("messageLifetimeMs").toInt(), 5000);

        // Updating opacity and font size settings dynamically updates overlay appearance.
        QQuickItem *surface = findByName(pvItem, QStringLiteral("syncplayOverlaySurface"));
        QVERIFY(surface != nullptr);
        QCOMPARE(surface->property("color").value<QColor>().alpha(), 0);
        bridge->settings()->set(QStringLiteral("chatOverlayOpacity"), 55);
        QCOMPARE(overlayItem->property("bgOpacityPct").toInt(), 55);
        QVERIFY(surface->property("color").value<QColor>().alpha() > 120);
        bridge->settings()->set(QStringLiteral("chatOverlayOpacity"), 0);
        QCOMPARE(surface->property("color").value<QColor>().alpha(), 0);

        bridge->settings()->set(QStringLiteral("chatOverlayFontSize"), 20);
        QCOMPARE(overlayItem->property("fontSizePx").toInt(), 20);
        bridge->settings()->set(QStringLiteral("chatOverlayFontSize"), 14);
        QCOMPARE(overlayItem->property("fontSizePx").toInt(), 14);

        // Ongoing messages before inactivity timeout stay accumulated in the active buffer.
        const int beforeMore = toastList->property("count").toInt();
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("msg 2")},
        }}});
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("msg 3")},
        }}});
        QTRY_COMPARE(toastList->property("count").toInt(), beforeMore + 2);

        // Keep the active buffer alive across continuous messages, then clear completely on inactivity.
        QVERIFY(overlayItem->setProperty("messageLifetimeMs", 150));
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("msg 4")},
        }}});
        QTRY_COMPARE(toastList->property("count").toInt(), beforeMore + 3);
        QTest::qWait(80);
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("final before expire")},
        }}});
        QTRY_COMPARE(toastList->property("count").toInt(), beforeMore + 4);
        QTest::qWait(80);
        // More than 150ms has elapsed since msg 4, yet only 80ms since the latest message, so history stays visible.
        QCOMPARE(toastList->property("count").toInt(), beforeMore + 4);
        // Once the inactivity timeout expires without new messages, the entire buffer clears.
        QTRY_COMPARE_WITH_TIMEOUT(toastList->property("count").toInt(), 0, 1500);
        QVERIFY(overlayItem->setProperty("messageLifetimeMs", 5000));

        // Opening quick chat after expiration must NOT pull old room history into the overlay.
        pvItem->forceActiveFocus();
        QSignalSpy exitSpy(pvItem, SIGNAL(exitRequested()));
        QKeyEvent enterEmptyOpen(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterEmptyOpen);
        QCoreApplication::processEvents();
        QTRY_VERIFY(chatInput->hasActiveFocus());
        QCOMPARE(toastList->property("count").toInt(), 0);
        QCOMPARE(toastList->isVisible(), false);

        QQuickItem *promptItem = findByName(pvItem, QStringLiteral("syncplayQuickChatPrompt"));
        QVERIFY(promptItem != nullptr);
        QCOMPARE(promptItem->property("text").toString(), QStringLiteral(">"));
        QCOMPARE(promptItem->isVisible(), true);
        QCOMPARE(chatInput->isEnabled(), true);

        QKeyEvent escEmptyPress(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escEmptyPress);
        QKeyEvent escEmptyRel(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escEmptyRel);
        QCoreApplication::processEvents();
        QCOMPARE(chatInput->isEnabled(), false);

        // New message after clear starts a fresh single-message buffer.
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("fresh buffer msg")},
        }}});
        QTRY_COMPARE(toastList->property("count").toInt(), 1);

        // Disabling the overlay hides it, clears pending messages, and blocks Enter quick-chat.
        bridge->settings()->set(QStringLiteral("chatOverlayEnabled"), false);
        QCoreApplication::processEvents();
        QCOMPARE(toastList->property("count").toInt(), 0);
        QCOMPARE(overlayItem->property("overlayEnabled").toBool(), false);
        QKeyEvent enterWhileOff(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterWhileOff);
        QCoreApplication::processEvents();
        QCOMPARE(chatInput->isEnabled(), false);

        // Re-enable and receive a message before opening quick chat.
        bridge->settings()->set(QStringLiteral("chatOverlayEnabled"), true);
        pvItem->setProperty("osdVisible", false);
        QCoreApplication::processEvents();
        QCOMPARE(overlayItem->property("overlayEnabled").toBool(), true);
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("active context line")},
        }}});
        QTRY_COMPARE(toastList->property("count").toInt(), 1);

        // Press Enter: opens quick chat composer WITHOUT waking OSD and keeps active buffer visible.
        pvItem->forceActiveFocus();
        QKeyEvent enterOpen(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterOpen);
        QCoreApplication::processEvents();
        QTRY_VERIFY(chatInput->hasActiveFocus());
        QCOMPARE(pvItem->property("osdVisible").toBool(), false);
        QCOMPARE(toastList->isVisible(), true);
        QCOMPARE(toastList->property("count").toInt(), 1);

        // Press Escape: closes composer without emitting exitRequested.
        QKeyEvent escPress(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escPress);
        QKeyEvent escRelease(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escRelease);
        QCoreApplication::processEvents();
        QCOMPARE(chatInput->isEnabled(), false);
        QCOMPARE(exitSpy.count(), 0);

        // Press Enter again, type message, press Enter to send and close.
        QKeyEvent enterOpen2(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterOpen2);
        QCoreApplication::processEvents();
        QTRY_VERIFY(chatInput->hasActiveFocus());
        chatInput->setProperty("text", QStringLiteral("starting playback"));
        QKeyEvent enterSend(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterSend);
        QCoreApplication::processEvents();
        QTRY_COMPARE(lastChatReceived, QStringLiteral("starting playback"));
        QCOMPARE(chatInput->isEnabled(), false);
        QCOMPARE(pvItem->property("osdVisible").toBool(), false);

        // When a plugin modal overlay sets capturesKeys=true, Enter must go to that overlay,
        // NOT pop Syncplay quick chat!
        pvItem->forceActiveFocus();
        QKeyEvent openModalKey(QEvent::KeyPress, Qt::Key_P, Qt::ControlModifier);
        QCoreApplication::sendEvent(&win, &openModalKey);
        QCoreApplication::processEvents();
        QTRY_COMPARE(pvItem->property("modalOverlayActive").toBool(), true);

        QQuickItem *probeOverlay = findByName(pvItem, QStringLiteral("modalProbeOverlay"));
        QVERIFY(probeOverlay != nullptr);
        QQuickItem *probeInput = findByName(pvItem, QStringLiteral("modalProbeInput"));
        QVERIFY(probeInput != nullptr);
        QTRY_VERIFY(probeInput->hasActiveFocus());

        QKeyEvent enterWhileModal(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterWhileModal);
        QCoreApplication::processEvents();
        QCOMPARE(chatInput->isEnabled(), false);
        QCOMPARE(probeOverlay->property("enterCount").toInt(), 1);

        QKeyEvent escModalPress(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escModalPress);
        QKeyEvent escModalRel(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escModalRel);
        QCoreApplication::processEvents();
        QTRY_COMPARE(pvItem->property("modalOverlayActive").toBool(), false);
        QCOMPARE(exitSpy.count(), 0);

        sp->disconnectFromServer();
        delete pvItem;
        delete themeObj;
        QCOMPARE(qmlWarnings.size(), 0);
    }

    void opensBrowseGridAtTopWhenLibraryLoadsAfterLaunch() {
        Q_INIT_RESOURCE(relay_qml);
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QQuickStyle::setStyle(QStringLiteral("Basic"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config config(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);

        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("thumb"), new ThumbImageProvider(&thumbCache));
        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.create();
        QVERIFY(themeObj != nullptr);

        QQuickWindow win;
        win.resize(1280, 832);
        win.show();
        win.requestActivate();

        QQmlComponent bvComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/BrowseView.qml")));
        QVERIFY2(bvComp.isReady(), qPrintable(bvComp.errorString()));
        auto *bvItem = qobject_cast<QQuickItem *>(bvComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
            {QStringLiteral("mode"), QStringLiteral("movies")},
        }));
        QVERIFY(bvItem != nullptr);
        bvItem->setParentItem(win.contentItem());
        QCoreApplication::processEvents();

        // Populate movies AFTER BrowseView launched empty (mirrors real startup).
        QList<MovieItem> movies;
        for (int i = 0; i < 12; ++i) {
            MovieItem m;
            m.accountId = 1;
            m.torrentId = 10 + i;
            m.fileId = 0;
            m.tmdbId = 100 + i;
            m.title = QStringLiteral("Movie %1").arg(i);
            m.year = QStringLiteral("202%1").arg(i);
            movies.append(m);
        }
        emit client.moviesFetched(movies, false);

        QQuickItem *moviesGrid = nullptr;
        QList<QQuickItem *> stack{bvItem};
        while (!stack.isEmpty()) {
            QQuickItem *cur = stack.takeLast();
            if (cur->property("cols").isValid() && cur->property("originY").isValid() && cur->isVisible()) {
                moviesGrid = cur;
                break;
            }
            const auto kids = cur->childItems();
            for (QQuickItem *k : kids) stack.append(k);
        }
        QVERIFY(moviesGrid != nullptr);

        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            return moviesGrid->property("originY").toReal() < -350.0;
        })(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            const qreal contentY = moviesGrid->property("contentY").toReal();
            const qreal originY = moviesGrid->property("originY").toReal();
            return qAbs(contentY - originY) < 1.0;
        })(), 2000);

        delete bvItem;
        delete themeObj;
        QCOMPARE(qmlWarnings.size(), 0);
    }

    void verifiesSettingsViewLayoutAndAllPanes() {
        Q_INIT_RESOURCE(relay_qml);
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QQuickStyle::setStyle(QStringLiteral("Basic"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString mpvDir = dir.filePath(QStringLiteral("xdg/mpv"));
        QVERIFY(QDir().mkpath(mpvDir + QStringLiteral("/scripts")));
        QVERIFY(QDir().mkpath(mpvDir + QStringLiteral("/script-opts")));
        {
            QFile sf(mpvDir + QStringLiteral("/scripts/subdl.lua"));
            QVERIFY(sf.open(QIODevice::WriteOnly | QIODevice::Text));
            sf.write("mp.add_key_binding('Ctrl+u', 'subdl-search', function() end)\n");
        }
        {
            QFile cf(mpvDir + QStringLiteral("/script-opts/subdl.conf"));
            QVERIFY(cf.open(QIODevice::WriteOnly | QIODevice::Text));
            cf.write("# API Key\napi_key=secret123\n# Search hotkey\nkey_search=Ctrl+u\n# Auto select\nauto_select=yes\n");
        }
        {
            QFile inf(mpvDir + QStringLiteral("/input.conf"));
            QVERIFY(inf.open(QIODevice::WriteOnly | QIODevice::Text));
            inf.write("Ctrl+u script-binding subdl/subdl-search\nSpace cycle pause\n");
        }
        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", dir.filePath(QStringLiteral("xdg")).toUtf8());

        Config config(dir.filePath(QStringLiteral("config.json")));
        config.setMpvConfigMode(MpvConfigMode::SystemMpvDir);
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);
        ThemeManager themeManager(&config);
        PluginManager pluginManager(
            &config, store, &playback, &mpvController, &appController, &themeManager);

        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("thumb"), new ThumbImageProvider(&thumbCache));
        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.create();
        QVERIFY(themeObj != nullptr);

        QQuickWindow win;
        win.resize(1280, 832);
        win.show();
        win.requestActivate();

        QQmlComponent svComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/SettingsView.qml")));
        QVERIFY2(svComp.isReady(), qPrintable(svComp.errorString()));
        auto *svItem = qobject_cast<QQuickItem *>(svComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("config"), QVariant::fromValue(&config)},
            {QStringLiteral("authManager"), QVariant::fromValue(&auth)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("mpvController"), QVariant::fromValue(&mpvController)},
            {QStringLiteral("themeManager"), QVariant::fromValue(&themeManager)},
            {QStringLiteral("pluginManager"), QVariant::fromValue(&pluginManager)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        }));
        QVERIFY2(svItem != nullptr, qPrintable(svComp.errorString()));
        svItem->setParentItem(win.contentItem());
        QCoreApplication::processEvents();

        auto findByName = [](QQuickItem *rootItem, const QString &name) -> QQuickItem * {
            QList<QQuickItem *> stack{rootItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (cur->objectName() == name) return cur;
                const auto kids = cur->childItems();
                for (QQuickItem *k : kids) stack.append(k);
            }
            return nullptr;
        };

        QQuickItem *navRail = findByName(svItem, QStringLiteral("settingsNavRail"));
        QQuickItem *scroller = findByName(svItem, QStringLiteral("settingsScroller"));
        QQuickItem *paneStack = findByName(svItem, QStringLiteral("settingsPaneStack"));
        QVERIFY(navRail != nullptr);
        QVERIFY(scroller != nullptr);
        QVERIFY(paneStack != nullptr);

        QTRY_VERIFY(scroller->width() >= 500.0);
        QVERIFY2(navRail->width() <= 260.0,
                 qPrintable(QStringLiteral("navRail=%1 scroller=%2 paneStack=%3")
                                .arg(navRail->width())
                                .arg(scroller->width())
                                .arg(paneStack->width())));
        QVERIFY(scroller->height() >= 400.0);

        const struct {
            const char *cat;
            const char *paneName;
        } cases[] = {
            {"account", "settingsAccountPane"},
            {"mpv", "settingsMpvPane"},
            {"keybinds", "settingsKeybindsPane"},
            {"appearance", "settingsAppearancePane"},
            {"plugins", "settingsPluginsPane"},
        };
        for (const auto &c : cases) {
            svItem->setProperty("activeCategory", QString::fromLatin1(c.cat));
            QCoreApplication::processEvents();
            QQuickItem *pane = findByName(svItem, QString::fromLatin1(c.paneName));
            QVERIFY(pane != nullptr);
            QCOMPARE(pane->isVisible(), true);
            QVERIFY2(pane->width() >= 500.0,
                     qPrintable(QStringLiteral("%1 width=%2").arg(QLatin1String(c.paneName)).arg(pane->width())));
            QVERIFY2(pane->height() >= 150.0,
                     qPrintable(QStringLiteral("%1 height=%2 impl=%3")
                                    .arg(QLatin1String(c.paneName))
                                    .arg(pane->height())
                                    .arg(pane->implicitHeight())));
        }

        // Verify narrow horizontal-pill layout (width < 760)
        svItem->setProperty("activeCategory", QStringLiteral("account"));
        win.resize(640, 832);
        svItem->setWidth(640);
        QCoreApplication::processEvents();
        QCOMPARE(navRail->isVisible(), false);
        QTRY_VERIFY(scroller->width() >= 550.0);

        if (oldXdg.isEmpty()) qunsetenv("XDG_CONFIG_HOME");
        else qputenv("XDG_CONFIG_HOME", oldXdg);

        delete svItem;
        delete themeObj;
        QCOMPARE(qmlWarnings.size(), 0);
    }

    void verifiesBrowseLaunchTopScrollBackdropAlignmentAndSplitNav() {
        Q_INIT_RESOURCE(relay_qml);
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QQuickStyle::setStyle(QStringLiteral("Basic"));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config config(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);

        QQmlEngine engine;
        engine.addImageProvider(QStringLiteral("thumb"), new ThumbImageProvider(&thumbCache));
        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.create();
        QVERIFY(themeObj != nullptr);

        QQuickWindow win;
        win.resize(1280, 832);
        win.show();
        win.requestActivate();

        QQmlComponent bvComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/BrowseView.qml")));
        QVERIFY2(bvComp.isReady(), qPrintable(bvComp.errorString()));
        auto *bvItem = qobject_cast<QQuickItem *>(bvComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
            {QStringLiteral("mode"), QStringLiteral("movies")},
        }));
        QVERIFY(bvItem != nullptr);
        bvItem->setParentItem(win.contentItem());

        QQmlComponent navComp(&engine);
        navComp.setData(
            "import QtQuick\n"
            "import 'qrc:/relay/components'\n"
            "Item {\n"
            "    required property var theme\n"
            "    property alias nav: topNav\n"
            "    width: 1280; height: 832\n"
            "    TopNavPill {\n"
            "        id: topNav\n"
            "        theme: parent.theme\n"
            "        activeTab: 'movies'\n"
            "        splitEligible: true\n"
            "        scrolled: false\n"
            "        anchors.top: parent.top\n"
            "        anchors.topMargin: 12\n"
            "        anchors.horizontalCenter: parent.horizontalCenter\n"
            "    }\n"
            "}\n",
            QUrl(QStringLiteral("qrc:/relay/")));
        QVERIFY2(navComp.isReady(), qPrintable(navComp.errorString()));
        auto *navHost = qobject_cast<QQuickItem *>(navComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
        }));
        QVERIFY2(navHost != nullptr, qPrintable(navComp.errorString()));
        navHost->setParentItem(win.contentItem());
        auto *navItem = navHost->property("nav").value<QQuickItem *>();
        QVERIFY(navItem != nullptr);
        QCoreApplication::processEvents();

        // Simulate startup focusPrimary(false) BEFORE library data arrives (real launch flow!).
        QMetaObject::invokeMethod(bvItem, "focusPrimary", Q_ARG(QVariant, false));
        QCoreApplication::processEvents();

        // Populate movies with backdrop URLs after startup focus call.
        const QString heroPngPath = dir.filePath(QStringLiteral("hero.png"));
        const QString posterPngPath = dir.filePath(QStringLiteral("poster.png"));
        {
            QImage hImg(320, 180, QImage::Format_RGB32);
            hImg.fill(QColor(40, 80, 120));
            QVERIFY(hImg.save(heroPngPath));
            QImage pImg(120, 180, QImage::Format_RGB32);
            pImg.fill(QColor(80, 40, 60));
            QVERIFY(pImg.save(posterPngPath));
        }
        const QString heroFileUrl = QUrl::fromLocalFile(heroPngPath).toString();
        const QString posterFileUrl = QUrl::fromLocalFile(posterPngPath).toString();

        QList<MovieItem> movies;
        for (int i = 0; i < 12; ++i) {
            MovieItem m;
            m.accountId = 1;
            m.torrentId = 10 + i;
            m.fileId = 0;
            m.tmdbId = 100 + i;
            m.title = QStringLiteral("Movie %1").arg(i);
            m.year = QStringLiteral("2024");
            m.backdropUrl = heroFileUrl;
            m.posterUrl = posterFileUrl;
            movies.append(m);
        }
        emit client.moviesFetched(movies, false);

        auto findByName = [](QQuickItem *rootItem, const QString &name) -> QQuickItem * {
            QList<QQuickItem *> stack{rootItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (cur->objectName() == name) return cur;
                const auto kids = cur->childItems();
                for (QQuickItem *k : kids) stack.append(k);
            }
            return nullptr;
        };

        QQuickItem *moviesGrid = nullptr;
        {
            QList<QQuickItem *> stack{bvItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (cur->property("cols").isValid() && cur->property("originY").isValid() && cur->isVisible()) {
                    moviesGrid = cur;
                    break;
                }
                for (QQuickItem *k : cur->childItems()) stack.append(k);
            }
        }
        QVERIFY(moviesGrid != nullptr);

        // Must stay pinned at top of hero (contentY == originY < -400).
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            return moviesGrid->property("originY").toReal() < -400.0 &&
                   qAbs(moviesGrid->property("contentY").toReal() - moviesGrid->property("originY").toReal()) < 1.0;
        })(), 2000);
        QCOMPARE(bvItem->property("navScrolled").toBool(), false);

        // Verify TopNavPill starts in expanded split mode with separate left & right capsules.
        QQuickItem *leftCap = findByName(navItem, QStringLiteral("topNavLeftCapsule"));
        QQuickItem *rightCap = findByName(navItem, QStringLiteral("topNavRightCapsule"));
        QQuickItem *activeInd = findByName(navItem, QStringLiteral("topNavActiveIndicator"));
        QQuickItem *searchBox = findByName(navItem, QStringLiteral("topNavSearchBox"));
        QVERIFY(leftCap != nullptr && rightCap != nullptr && activeInd != nullptr && searchBox != nullptr);
        QCOMPARE(navItem->property("splitMode").toBool(), true);
        QTRY_VERIFY(rightCap->x() > leftCap->x() + leftCap->width() + 200.0);
        QCOMPARE(leftCap->property("color").value<QColor>().alpha(), 0);
        QCOMPARE(rightCap->property("color").value<QColor>().alpha(), 0);
        QCOMPARE(leftCap->property("border").value<QObject *>()->property("color").value<QColor>(), QColor(Qt::white));
        QCOMPARE(rightCap->property("border").value<QObject *>()->property("color").value<QColor>(), QColor(Qt::white));

        // Scrolling down past hero triggers navScrolled -> contracts into unified pill cleanly.
        const qreal orgY = moviesGrid->property("originY").toReal();
        moviesGrid->setProperty("contentY", orgY + 400.0);
        QTRY_COMPARE(bvItem->property("navScrolled").toBool(), true);
        navItem->setProperty("scrolled", true);
        QCOMPARE(navItem->property("splitMode").toBool(), false);
        QTRY_COMPARE(navItem->property("color").value<QColor>().alpha(), 0);
        QTRY_COMPARE(navItem->property("border").value<QObject *>()->property("color").value<QColor>(), QColor(Qt::white));
        QTRY_COMPARE(leftCap->property("color").value<QColor>().alpha(), 0);
        QTRY_COMPARE(rightCap->property("color").value<QColor>().alpha(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            return navItem->width() < 600.0 &&
                   rightCap->x() >= leftCap->x() + leftCap->width();
        })(), 2000);

        // Search expand & contract works in unified pill without overlapping left capsule.
        QMetaObject::invokeMethod(navItem, "focusSearch");
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            return searchBox->width() >= 100.0 &&
                   rightCap->x() >= leftCap->x() + leftCap->width();
        })(), 2000);
        QMetaObject::invokeMethod(navItem, "clearAndCloseSearch");
        QTRY_VERIFY_WITH_TIMEOUT(([&]() { return searchBox->width() <= 2.0; })(), 2000);

        // Switching active tab slides activeTabIndicator to new x position.
        const qreal moviesIndX = activeInd->x();
        navItem->setProperty("activeTab", QStringLiteral("shows"));
        QTRY_VERIFY_WITH_TIMEOUT(([&]() { return activeInd->x() > moviesIndX + 20.0; })(), 2000);

        // Overview backdrop covers preserve top alignment and expand height properly.
        QQmlComponent mdComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/MovieDetailsView.qml")));
        QVERIFY2(mdComp.isReady(), qPrintable(mdComp.errorString()));
        auto *mdItem = qobject_cast<QQuickItem *>(mdComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        }));
        QVERIFY(mdItem != nullptr);
        QVERIFY(mdItem->property("backdropHeight").toReal() >= 540.0);

        MovieItem singleMovie;
        singleMovie.accountId = 1;
        singleMovie.torrentId = 900;
        singleMovie.fileId = 1;
        singleMovie.tmdbId = 9001;
        singleMovie.title = QStringLiteral("Single Version Movie");
        singleMovie.year = QStringLiteral("2025");
        singleMovie.sizeFormatted = QStringLiteral("12.4 GB");

        MovieItem multiA;
        multiA.accountId = 1;
        multiA.torrentId = 901;
        multiA.fileId = 1;
        multiA.tmdbId = 9002;
        multiA.title = QStringLiteral("Multi Version Movie");
        multiA.year = QStringLiteral("2024");
        multiA.sizeFormatted = QStringLiteral("40.0 GB");

        MovieItem multiB = multiA;
        multiB.torrentId = 902;
        multiB.sizeFormatted = QStringLiteral("8.0 GB");

        appController.moviesModel()->setItems({singleMovie, multiA, multiB});
        QQuickItem *movieMeta = findByName(mdItem, QStringLiteral("movieMetaText"));
        QQuickItem *movieSize = findByName(mdItem, QStringLiteral("movieFileSizeText"));
        QVERIFY(movieMeta != nullptr && movieSize != nullptr);

        mdItem->setProperty("movieGroupKey", QStringLiteral("tmdb:9001"));
        QTRY_COMPARE(movieMeta->property("text").toString(), QStringLiteral("2025"));
        QTRY_COMPARE(movieSize->property("text").toString(), QStringLiteral("12.4 GB"));
        QCOMPARE(movieSize->parentItem()->property("visible").toBool(), true);

        mdItem->setProperty("movieGroupKey", QStringLiteral("tmdb:9002"));
        QTRY_COMPARE(movieMeta->property("text").toString(), QStringLiteral("2024"));
        QCOMPARE(movieSize->parentItem()->property("visible").toBool(), false);

        TvShowDetails showDetails;
        showDetails.showTitle = QStringLiteral("Size Check Show");
        TvSeasonGroup season1;
        season1.seasonNumber = 1;
        TvEpisodeItem epSingle;
        epSingle.accountId = 1;
        epSingle.torrentId = 10;
        epSingle.fileId = 1;
        epSingle.seasonNumber = 1;
        epSingle.episodeNumber = 1;
        epSingle.episodeTitle = QStringLiteral("Solo");
        epSingle.sizeFormatted = QStringLiteral("2.4 GB");
        TvEpisodeItem epMultiA = epSingle;
        epMultiA.episodeNumber = 2;
        epMultiA.episodeTitle = QStringLiteral("Dual");
        epMultiA.sizeFormatted = QStringLiteral("6.0 GB");
        TvEpisodeItem epMultiB = epMultiA;
        epMultiB.torrentId = 11;
        epMultiB.sizeFormatted = QStringLiteral("1.5 GB");
        season1.episodes = {epSingle, epMultiA, epMultiB};
        showDetails.seasons = {season1};
        appController.episodesModel()->setShowDetails(showDetails);

        QQmlComponent sdComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/ShowDetailsView.qml")));
        QVERIFY2(sdComp.isReady(), qPrintable(sdComp.errorString()));
        auto *sdItem = qobject_cast<QQuickItem *>(sdComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        }));
        QVERIFY(sdItem != nullptr);
        QQuickItem *epMeta = findByName(sdItem, QStringLiteral("episodeMetaText"));
        QQuickItem *epSize = findByName(sdItem, QStringLiteral("episodeFileSizeText"));
        QVERIFY(epMeta != nullptr && epSize != nullptr);

        sdItem->setProperty("selectedEpisodeIndex", 0);
        QTRY_COMPARE(epMeta->property("text").toString(), QStringLiteral("Solo"));
        QTRY_COMPARE(epSize->property("text").toString(), QStringLiteral("2.4 GB"));
        QCOMPARE(epSize->parentItem()->property("visible").toBool(), true);

        sdItem->setProperty("selectedEpisodeIndex", 1);
        QTRY_COMPARE(epMeta->property("text").toString(), QStringLiteral("Dual"));
        QCOMPARE(epSize->parentItem()->property("visible").toBool(), false);

        delete sdItem;
        delete mdItem;
        delete navHost;
        delete bvItem;
        delete themeObj;
        QCOMPARE(qmlWarnings.size(), 0);
    }

    void verifiesDynamicHeroSelectorColorAndSettingsToggle() {
        Q_INIT_RESOURCE(relay_qml);
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
        QQuickStyle::setStyle(QStringLiteral("Basic"));

        // Direct algorithm verification mirroring 24fps-client/lib/banner-color.ts.
        QImage blueImg(64, 36, QImage::Format_RGBA8888);
        blueImg.fill(QColor(24, 120, 230));
        const QColor blueAccent = AppController::extractAccentFromImage(blueImg);
        QVERIFY(blueAccent.isValid());
        QVERIFY(blueAccent.blue() > blueAccent.red() + 40);

        QImage grayImg(64, 36, QImage::Format_RGBA8888);
        grayImg.fill(QColor(90, 90, 90));
        QCOMPARE(AppController::extractAccentFromImage(grayImg), QColor(0xd4, 0xd4, 0xd8));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString bannerPath = dir.filePath(QStringLiteral("amber_hero.png"));
        {
            QImage warmImg(160, 90, QImage::Format_RGB32);
            warmImg.fill(QColor(230, 110, 30));
            QVERIFY(warmImg.save(bannerPath));
        }

        Config config(dir.filePath(QStringLiteral("config.json")));
        QCOMPARE(config.dynamicBannerColors(), true);
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);
        ThemeManager themeManager(&config);
        PluginManager pluginManager(
            &config, store, &playback, &mpvController, &appController, &themeManager);

        QQmlEngine engine;
        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.createWithInitialProperties({
            {QStringLiteral("themeManager"), QVariant::fromValue(&themeManager)},
            {QStringLiteral("appConfig"), QVariant::fromValue(&config)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
        });
        QVERIFY(themeObj != nullptr);

        appController.updateHeroBannerAccentUrl(QUrl::fromLocalFile(bannerPath).toString());
        QTRY_VERIFY_WITH_TIMEOUT(appController.hasHeroBannerAccent(), 2000);
        const QColor extracted = appController.heroBannerAccent();
        QVERIFY(extracted.red() > extracted.blue() + 40);
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            const QColor ring = themeObj->property("selectionRing").value<QColor>();
            return ring.red() > ring.blue() + 40;
        })(), 2000);

        // Open Settings -> Appearance and toggle "Match banner colors" off and back on.
        QQuickWindow win;
        win.resize(1280, 832);
        win.show();
        win.requestActivate();

        QQmlComponent svComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/SettingsView.qml")));
        QVERIFY2(svComp.isReady(), qPrintable(svComp.errorString()));
        auto *svItem = qobject_cast<QQuickItem *>(svComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("config"), QVariant::fromValue(&config)},
            {QStringLiteral("authManager"), QVariant::fromValue(&auth)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("mpvController"), QVariant::fromValue(&mpvController)},
            {QStringLiteral("themeManager"), QVariant::fromValue(&themeManager)},
            {QStringLiteral("pluginManager"), QVariant::fromValue(&pluginManager)},
            {QStringLiteral("activeCategory"), QStringLiteral("appearance")},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        }));
        QVERIFY(svItem != nullptr);
        svItem->setParentItem(win.contentItem());
        QCoreApplication::processEvents();

        QQuickItem *toggle = nullptr;
        {
            QList<QQuickItem *> stack{svItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (cur->objectName() == QLatin1String("dynamicBannerColorsToggle")) {
                    toggle = cur;
                    break;
                }
                for (QQuickItem *k : cur->childItems()) stack.append(k);
            }
        }
        QVERIFY(toggle != nullptr);

        QMetaObject::invokeMethod(toggle, "toggle");
        QCOMPARE(config.dynamicBannerColors(), false);
        QCOMPARE(appController.hasHeroBannerAccent(), false);
        QTRY_COMPARE_WITH_TIMEOUT(themeObj->property("selectionRing").value<QColor>(),
                                  QColor(QStringLiteral("#FFFFFF")),
                                  2000);

        QMetaObject::invokeMethod(toggle, "toggle");
        QCOMPARE(config.dynamicBannerColors(), true);
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            const QColor ring = themeObj->property("selectionRing").value<QColor>();
            return ring.red() > ring.blue() + 40;
        })(), 2000);

        delete svItem;
        delete themeObj;
        QCOMPARE(qmlWarnings.size(), 0);
    }

    void verifiesBuiltinPluginOverlaysAndModalKeyCapture() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // Hold HTTP requests open gently so PlaybackCoordinator stays active during the UI test.
        QTcpServer holdServer;
        QVERIFY(holdServer.listen(QHostAddress::LocalHost, 0));
        QList<QTcpSocket *> heldSockets;
        connect(&holdServer, &QTcpServer::newConnection, &holdServer, [&]() {
            while (QTcpSocket *s = holdServer.nextPendingConnection()) {
                heldSockets.append(s);
            }
        });

        Config config(dir.filePath(QStringLiteral("config.json")));
        config.setServerUrl(QStringLiteral("http://127.0.0.1:%1").arg(holdServer.serverPort()));
        auto store = std::make_shared<RecordingSecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);
        ThemeManager themeManager(&config);
        PluginManager pluginManager(
            &config, store, &playback, &mpvController, &appController, &themeManager);
        pluginManager.setDirectories(
            PluginManager::defaultBuiltInPluginsDir(),
            dir.filePath(QStringLiteral("user-plugins")),
            dir.filePath(QStringLiteral("plugin-data")));

        QQmlEngine engine;
        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        QQmlComponent themeComp(&engine, QUrl(QStringLiteral("qrc:/relay/theme/ThemeTokens.qml")));
        QVERIFY2(themeComp.isReady(), qPrintable(themeComp.errorString()));
        QObject *themeObj = themeComp.createWithInitialProperties({
            {QStringLiteral("themeManager"), QVariant::fromValue(&themeManager)},
            {QStringLiteral("appConfig"), QVariant::fromValue(&config)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
        });
        QVERIFY(themeObj != nullptr);

        QQuickWindow win;
        win.resize(1280, 832);
        win.show();
        win.requestActivate();

        QQmlComponent pvComp(&engine, QUrl(QStringLiteral("qrc:/relay/player/PlayerView.qml")));
        QVERIFY2(pvComp.isReady(), qPrintable(pvComp.errorString()));
        auto *pvItem = qobject_cast<QQuickItem *>(pvComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("mpvController"), QVariant::fromValue(&mpvController)},
            {QStringLiteral("playbackCoordinator"), QVariant::fromValue(&playback)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("rootWindow"), QVariant::fromValue(&win)},
            {QStringLiteral("themeManager"), QVariant::fromValue(&themeManager)},
            {QStringLiteral("pluginManager"), QVariant::fromValue(&pluginManager)},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        }));
        QVERIFY(pvItem != nullptr);
        pvItem->setParentItem(win.contentItem());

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
        QTRY_COMPARE(playback.isActive(), true);
        QCoreApplication::processEvents();
        QTest::qWait(50);

        // Press Ctrl+Shift+U to open SubDL manual search modal overlay via public actions/keybinds
        pvItem->forceActiveFocus();
        QCoreApplication::processEvents();
        QKeyEvent openSubdl(QEvent::KeyPress, Qt::Key_U,
                           Qt::ControlModifier | Qt::ShiftModifier, QString());
        QCoreApplication::sendEvent(&win, &openSubdl);
        QCoreApplication::processEvents();

        QTRY_COMPARE_WITH_TIMEOUT(pvItem->property("modalOverlayActive").toBool(), true, 1500);

        // Verify Escape closes SubDL modal cleanly without emitting exitRequested
        QSignalSpy exitSpy(pvItem, SIGNAL(exitRequested()));
        QKeyEvent escPress(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escPress);
        QKeyEvent escRel(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &escRel);
        QCoreApplication::processEvents();

        QTRY_COMPARE_WITH_TIMEOUT(pvItem->property("modalOverlayActive").toBool(), false, 1500);
        QCOMPARE(exitSpy.count(), 0);

        playback.stopPlayback();
        QCoreApplication::processEvents();

        // Verify Settings -> Plugins & mpv panes render cleanly with new built-in plugins
        QQmlComponent svComp(&engine, QUrl(QStringLiteral("qrc:/relay/views/SettingsView.qml")));
        QVERIFY2(svComp.isReady(), qPrintable(svComp.errorString()));
        auto *svItem = qobject_cast<QQuickItem *>(svComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("config"), QVariant::fromValue(&config)},
            {QStringLiteral("authManager"), QVariant::fromValue(&auth)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("mpvController"), QVariant::fromValue(&mpvController)},
            {QStringLiteral("themeManager"), QVariant::fromValue(&themeManager)},
            {QStringLiteral("pluginManager"), QVariant::fromValue(&pluginManager)},
            {QStringLiteral("activeCategory"), QStringLiteral("plugins")},
            {QStringLiteral("width"), 1280},
            {QStringLiteral("height"), 832},
        }));
        QVERIFY(svItem != nullptr);
        svItem->setParentItem(win.contentItem());
        QCoreApplication::processEvents();
        svItem->setProperty("activeCategory", QStringLiteral("mpv"));
        QCoreApplication::processEvents();

        // Verify PluginSettingsForm renders Syncplay's chatOverlayOpacity slider (default 0) cleanly
        QQmlComponent formComp(&engine, QUrl(QStringLiteral("qrc:/relay/components/PluginSettingsForm.qml")));
        QVERIFY2(formComp.isReady(), qPrintable(formComp.errorString()));
        const QVariantList allPlugins = pluginManager.plugins();
        QVariantList syncplaySchema;
        for (const QVariant &pv : allPlugins) {
            const QVariantMap pm = pv.toMap();
            if (pm.value(QStringLiteral("id")).toString() == QLatin1String("relay.builtin.syncplay")) {
                syncplaySchema = pm.value(QStringLiteral("settingsSchema")).toList();
                break;
            }
        }
        QVERIFY(!syncplaySchema.isEmpty());
        auto *formItem = qobject_cast<QQuickItem *>(formComp.createWithInitialProperties({
            {QStringLiteral("theme"), QVariant::fromValue(themeObj)},
            {QStringLiteral("schema"), syncplaySchema},
            {QStringLiteral("pluginApi"),
             QVariant::fromValue(pluginManager.bridgeForPlugin(QStringLiteral("relay.builtin.syncplay")))},
            {QStringLiteral("pluginManager"), QVariant::fromValue(&pluginManager)},
            {QStringLiteral("appController"), QVariant::fromValue(&appController)},
            {QStringLiteral("width"), 640},
        }));
        QVERIFY(formItem != nullptr);
        formItem->setParentItem(win.contentItem());
        QCoreApplication::processEvents();
        QQuickItem *opacitySlider = nullptr;
        QQuickItem *fontSlider = nullptr;
        {
            QList<QQuickItem *> stack{formItem};
            while (!stack.isEmpty()) {
                QQuickItem *cur = stack.takeLast();
                if (cur->objectName() == QLatin1String("pluginSlider_chatOverlayOpacity")) {
                    opacitySlider = cur;
                } else if (cur->objectName() == QLatin1String("pluginSlider_chatOverlayFontSize")) {
                    fontSlider = cur;
                }
                for (QQuickItem *k : cur->childItems()) stack.append(k);
            }
        }
        QVERIFY(opacitySlider != nullptr);
        QCOMPARE(opacitySlider->isVisible(), true);
        QVERIFY(fontSlider != nullptr);
        QCOMPARE(fontSlider->isVisible(), true);
        delete formItem;

        delete svItem;
        delete pvItem;
        delete themeObj;
        for (QTcpSocket *s : std::as_const(heldSockets)) {
            if (s) s->close();
        }
        holdServer.close();
        QCOMPARE(qmlWarnings.size(), 0);
    }
};

QTEST_MAIN(TestQmlSmoke)
#include "test_qml_smoke.moc"
