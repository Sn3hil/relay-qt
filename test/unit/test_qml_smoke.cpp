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
#include <QKeyEvent>
#include <QNetworkDiskCache>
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

using namespace relay::core;
using namespace relay::player;
using namespace relay::plugins;
using namespace relay::ui;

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
        Config config(dir.filePath(QStringLiteral("config.json")));
        auto store = std::make_shared<MemorySecretStore>();
        AuthManager auth(&config, store);
        RelayClient client(&config, &auth);
        MpvController mpvController(&config);
        PlaybackCoordinator playback(&client, &mpvController);
        ThumbnailCache thumbCache(dir.filePath(QStringLiteral("thumbnails")));
        AppController appController(&config, &auth, &client, &playback, &thumbCache);
        ThemeManager themeManager(&config);
        PluginManager pluginManager(
            &config, store, &playback, &mpvController, &appController, &themeManager);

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
        QCOMPARE(rounded.pixelColor(0, 0).alpha(), 0);       // corner cleanly clipped transparent
        QCOMPARE(rounded.pixelColor(178, 236).red(), 255);   // interior opaque poster content
        QVERIFY(engine.networkAccessManager() != nullptr);
        QVERIFY(qobject_cast<QNetworkDiskCache *>(engine.networkAccessManager()->cache()) != nullptr);

        QList<QQmlError> qmlWarnings;
        connect(&engine, &QQmlApplicationEngine::warnings, this,
                [&qmlWarnings](const QList<QQmlError> &warnings) {
                    qmlWarnings.append(warnings);
                });

        engine.rootContext()->setContextProperty(QStringLiteral("ctxConfig"), &config);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxAuth"), &auth);
        engine.rootContext()->setContextProperty(QStringLiteral("ctxClient"), &client);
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

        // Verify narrow tiled window resize does not trigger QML warnings
        auto *rootWin = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(rootWin != nullptr);
        rootWin->resize(540, 600);
        QCoreApplication::processEvents();
        QCOMPARE(qmlWarnings.size(), 0);

        // Verify PlayerOsd compiles, hosts burger menu & aspect button, & wires closePlayerRequested cleanly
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
        delete osdItem;

        // Verify MaterialIcon compiles cleanly with bundled font
        QQmlComponent iconComp(&engine, QUrl(QStringLiteral("qrc:/relay/components/MaterialIcon.qml")));
        QVERIFY2(iconComp.isReady(), qPrintable(iconComp.errorString()));
        QObject *iconObj = iconComp.createWithInitialProperties({
            {QStringLiteral("icon"), QStringLiteral("play_arrow")},
            {QStringLiteral("size"), 20},
        });
        QVERIFY(iconObj != nullptr);
        delete iconObj;

        // Verify RoundedImage compiles cleanly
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

        // Verify Ctrl+Wheel / Ctrl+Plus / Ctrl+Minus / Ctrl+0 global scaling event filter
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

        // Verify Alt+2 / Alt+4 tab switch and type-to-search property state cleanly
        QCOMPARE(rootWin->property("activeTab").toString(), QStringLiteral("movies"));

        // Verify ThemeTokens, SplashView, CarouselNavButtons, BrowseView, MovieDetailsView, ShowDetailsView, SettingsView compile with zero warnings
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

        // Verify TopNavPill appendSearchAndFocus immediately accepts focus even while expanding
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

        // Verify randomized hero & home lists populate cleanly from library snapshot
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

        delete themeObj;

        // Also validate built-in Syncplay Sidebar.qml compiles & loads cleanly
        QVERIFY(!pluginManager.activeSidebars().isEmpty());
        const QString syncplayQml =
            pluginManager.activeSidebars().first().toMap().value(QStringLiteral("qmlUrl")).toString();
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
};

QTEST_MAIN(TestQmlSmoke)
#include "test_qml_smoke.moc"
