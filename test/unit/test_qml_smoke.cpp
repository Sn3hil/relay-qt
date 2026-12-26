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
        Config config(dir.filePath(QStringLiteral("config.json")));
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
        settingsView->setProperty("expandedPluginId", QStringLiteral("relay.builtin.syncplay"));
        QCoreApplication::processEvents();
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
        const QString syncplayOverlayQml =
            pluginManager.activeOsdOverlays().first().toMap().value(QStringLiteral("qmlUrl")).toString();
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
        Config config(dir.filePath(QStringLiteral("config.json")));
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

        qmlRegisterType<MpvItem>("Relay.Player", 1, 0, "MpvItem");
        qmlRegisterType<SyncplayClient>("Relay.Plugins", 1, 0, "SyncplayClient");

        QQmlEngine engine;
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

        // Incoming chat shows in live overlay toast list even while OSD is hidden.
        pvItem->setProperty("osdVisible", false);
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("hello fullscreen!")},
        }}});
        QQuickItem *toastList = findByName(pvItem, QStringLiteral("syncplayOverlayToasts"));
        QVERIFY(toastList != nullptr);
        QTRY_VERIFY(toastList->property("count").toInt() >= 2);
        QCOMPARE(toastList->isVisible(), true);

        // Verify defaults: enabled, max 3 messages, 5s auto-fade.
        QCOMPARE(toastList->property("count").toInt(), 2);
        QCOMPARE(bridge->settings()->get(QStringLiteral("chatOverlayEnabled")).toBool(), true);
        QQuickItem *overlayItem = toastList->parentItem()->parentItem();
        QVERIFY(overlayItem != nullptr);
        QCOMPARE(overlayItem->property("maxVisibleMessages").toInt(), 3);
        QCOMPARE(overlayItem->property("messageLifetimeMs").toInt(), 5000);

        // Sending 2 more messages caps the visible overlay list at 3.
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("msg 2")},
        }}});
        sendServerJson(QJsonObject{{QStringLiteral("Chat"), QJsonObject{
            {QStringLiteral("username"), QStringLiteral("bob")},
            {QStringLiteral("message"), QStringLiteral("msg 3")},
        }}});
        QTRY_COMPARE(toastList->property("count").toInt(), 3);

        // Disabling the overlay hides it, clears pending pills, and blocks Enter quick-chat.
        bridge->settings()->set(QStringLiteral("chatOverlayEnabled"), false);
        QCoreApplication::processEvents();
        QCOMPARE(toastList->property("count").toInt(), 0);
        QCOMPARE(overlayItem->property("overlayEnabled").toBool(), false);
        QKeyEvent enterWhileOff(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterWhileOff);
        QCoreApplication::processEvents();
        QCOMPARE(chatInput->isEnabled(), false);

        // Re-enable for the rest of the keyboard flow.
        bridge->settings()->set(QStringLiteral("chatOverlayEnabled"), true);
        pvItem->setProperty("osdVisible", false);
        QCoreApplication::processEvents();
        QCOMPARE(overlayItem->property("overlayEnabled").toBool(), true);

        // Press Enter: opens quick chat composer WITHOUT waking the OSD.
        pvItem->forceActiveFocus();
        QKeyEvent enterOpen(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(&win, &enterOpen);
        QCoreApplication::processEvents();
        QTRY_VERIFY(chatInput->hasActiveFocus());
        QCOMPARE(pvItem->property("osdVisible").toBool(), false);
        QCOMPARE(toastList->isVisible(), false);
        QQuickItem *historyCol = findByName(pvItem, QStringLiteral("syncplayOverlayHistory"));
        QVERIFY(historyCol != nullptr);
        QCOMPARE(historyCol->isVisible(), true);

        // Press Escape: closes composer without emitting exitRequested.
        QSignalSpy exitSpy(pvItem, SIGNAL(exitRequested()));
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
};

QTEST_MAIN(TestQmlSmoke)
#include "test_qml_smoke.moc"
