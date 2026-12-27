#include "core/AuthManager.h"
#include "core/Config.h"
#include "core/Log.h"
#include "core/PlaybackCoordinator.h"
#include "core/RelayClient.h"
#include "ipc/SingleInstance.h"
#include "platform/PlatformIntegration.h"

#ifdef RELAY_HAS_LIBMPV
#include "player/MpvController.h"
#include "player/MpvItem.h"
#include "plugins/PluginManager.h"
#include "plugins/SyncplayClient.h"
#include "plugins/ThemeManager.h"
#include "ui/AppController.h"
#include "ui/DiskCacheNetworkFactory.h"
#include "ui/ThumbImageProvider.h"
#endif

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>

#include <clocale>
#include <iostream>

namespace {

bool isLightCliInvocation(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--")) {
            break;
        }
        if (arg == QLatin1String("--config") || arg == QLatin1String("--log-file")) {
            ++i;
            continue;
        }
        if (arg == QLatin1String("-h") || arg == QLatin1String("--help") ||
            arg == QLatin1String("--help-all") || arg == QLatin1String("-v") ||
            arg == QLatin1String("--version") || arg == QLatin1String("--ping") ||
            arg == QLatin1String("--toggle-pause")) {
            return true;
        }
    }
    return false;
}

int runLightCli(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("relay-qt"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("relay"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Native Relay desktop client"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption pingOpt(QStringLiteral("ping"), QStringLiteral("Ping a running instance"));
    const QCommandLineOption toggleOpt(QStringLiteral("toggle-pause"),
                                       QStringLiteral("Toggle playback on a running instance"));
    const QCommandLineOption configOpt(QStringLiteral("config"),
                                       QStringLiteral("Path to config.json"),
                                       QStringLiteral("path"));
    parser.addOption(pingOpt);
    parser.addOption(toggleOpt);
    parser.addOption(configOpt);
    parser.process(app);

    const QString cfgPath =
        parser.isSet(configOpt) ? parser.value(configOpt) : relay::core::Config::defaultConfigFilePath();
    relay::ipc::SingleInstance ipc(cfgPath);

    QString reply;
    if (parser.isSet(pingOpt)) {
        if (ipc.sendCommand(QStringLiteral("PING"), &reply)) {
            std::cout << reply.toStdString() << '\n';
            return 0;
        }
        std::cerr << "No running relay-qt instance found.\n";
        return 1;
    }

    if (parser.isSet(toggleOpt)) {
        if (ipc.sendCommand(QStringLiteral("TOGGLE_PAUSE"), &reply)) {
            return 0;
        }
        std::cerr << "No running relay-qt instance found.\n";
        return 1;
    }
    return 0;
}

}

int main(int argc, char *argv[]) {
    if (isLightCliInvocation(argc, argv)) {
        return runLightCli(argc, argv);
    }

#ifdef Q_OS_LINUX
    // Prevent incompatible host qt5ct/qt6ct/Kvantum style plugins from crashing QGuiApplication.
    qunsetenv("QT_QPA_PLATFORMTHEME");
    qunsetenv("QT_STYLE_OVERRIDE");
#endif

    // mpv_render_context requires OpenGL in Qt Quick's RHI scene graph.
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);

    QGuiApplication app(argc, argv);
    // QGuiApplication sets locale from environment; libmpv strictly requires C numeric formatting.
    std::setlocale(LC_NUMERIC, "C");

    QGuiApplication::setApplicationName(QStringLiteral("relay-qt"));
    QGuiApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QGuiApplication::setOrganizationName(QStringLiteral("relay"));
    QGuiApplication::setDesktopFileName(QStringLiteral("dev.relay.client"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption debugOpt(QStringLiteral("debug"), QStringLiteral("Enable verbose debug logging"));
    const QCommandLineOption logFileOpt(QStringLiteral("log-file"), QStringLiteral("Write logs to file"),
                                        QStringLiteral("path"));
    const QCommandLineOption configOpt(QStringLiteral("config"), QStringLiteral("Path to config.json"),
                                       QStringLiteral("path"));
    parser.addOption(debugOpt);
    parser.addOption(logFileOpt);
    parser.addOption(configOpt);
    parser.process(app);

    relay::core::configureLogging(parser.isSet(debugOpt), parser.value(logFileOpt));

    const QString cfgPath =
        parser.isSet(configOpt) ? parser.value(configOpt) : relay::core::Config::defaultConfigFilePath();

    relay::ipc::SingleInstance ipc(cfgPath);
    if (!ipc.startServer()) {
        QString reply;
        if (ipc.sendCommand(QStringLiteral("RAISE"), &reply)) {
            return 0;
        }
        std::cerr << "Failed to acquire single-instance IPC socket.\n";
        return 1;
    }

    auto platform = relay::platform::createPlatformIntegration();
    auto secretStore = platform->createSecretStore();

    relay::core::Config config(cfgPath);
    relay::core::AuthManager auth(&config, secretStore);
    relay::core::RelayClient client(&config, &auth);
    client.setCacheDirectory(
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath(QStringLiteral("api-cache")));

    QObject::connect(&auth, &relay::core::AuthManager::openExternalUrlRequested,
                     [](const QUrl &url) {
                         const QString scheme = url.scheme().toLower();
                         if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
                             qCWarning(relayAuth) << "Blocked non-HTTP(S) external URL scheme:" << scheme;
                             return;
                         }
                         QDesktopServices::openUrl(url);
                     });

#ifdef RELAY_HAS_LIBMPV
    Q_INIT_RESOURCE(relay_qml);
    QFontDatabase::addApplicationFont(QStringLiteral(":/relay/assets/fonts/MaterialSymbolsRounded.ttf"));

    // Declared BEFORE QQmlApplicationEngine so QML windows/render contexts destroy before mpv_terminate_destroy.
    relay::player::MpvController mpvController(&config);
    relay::core::PlaybackCoordinator playback(&client, &mpvController);
    relay::ui::AppController appController(&config, &auth, &client, &playback);
    appController.setMpvController(&mpvController);
    app.installEventFilter(&appController);
    relay::plugins::ThemeManager themeManager(&config);
    relay::plugins::PluginManager pluginManager(
        &config, secretStore, &playback, &mpvController, &appController, &themeManager);

    qmlRegisterType<relay::player::MpvItem>("Relay.Player", 1, 0, "MpvItem");
    qmlRegisterType<relay::plugins::SyncplayClient>("Relay.Plugins", 1, 0, "SyncplayClient");

    QObject::connect(&playback, &relay::core::PlaybackCoordinator::idleInhibitChanged,
                     [&platform](bool inhibited) { platform->setPlaybackIdleInhibited(inhibited); });

    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(new relay::ui::DiskCacheNetworkFactory());
    engine.addImageProvider(QStringLiteral("thumb"),
                            new relay::ui::ThumbImageProvider(appController.thumbnailCache()));
    engine.rootContext()->setContextProperty(QStringLiteral("ctxConfig"), &config);
    engine.rootContext()->setContextProperty(QStringLiteral("ctxAuth"), &auth);
    engine.rootContext()->setContextProperty(QStringLiteral("ctxPlayback"), &playback);
    engine.rootContext()->setContextProperty(QStringLiteral("ctxMpv"), &mpvController);
    engine.rootContext()->setContextProperty(QStringLiteral("ctxApp"), &appController);
    engine.rootContext()->setContextProperty(QStringLiteral("ctxThemeManager"), &themeManager);
    engine.rootContext()->setContextProperty(QStringLiteral("ctxPluginManager"), &pluginManager);

    auth.restoreSession();

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     []() { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/relay/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    if (auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        platform->configureWindow(win);
    }

    QObject::connect(&ipc, &relay::ipc::SingleInstance::commandReceived, &app,
                     [&mpvController, &engine](const QString &cmd) {
                         if (cmd == QLatin1String("TOGGLE_PAUSE")) {
                             mpvController.togglePause();
                         } else if (cmd == QLatin1String("RAISE") && !engine.rootObjects().isEmpty()) {
                             if (auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
                                 win->show();
                                 win->raise();
                                 win->requestActivate();
                             }
                         }
                     });
#else
    auth.restoreSession();
#endif

    qCInfo(relayIpc) << "relay-qt initialized; keyring persistent =" << secretStore->isPersistent();

    return app.exec();
}
