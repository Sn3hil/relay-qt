#include "core/Config.h"
#include "player/MpvController.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <mpv/client.h>

using namespace relay::core;
using namespace relay::player;

class TestMpvController : public QObject {
    Q_OBJECT

private slots:
    void initializesLibmpvAndAppliesSafeConfig() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgPath = dir.filePath(QStringLiteral("config.json"));
        const QString mpvConfPath = dir.filePath(QStringLiteral("mpv.conf"));

        QFile mpvConf(mpvConfPath);
        QVERIFY(mpvConf.open(QIODevice::WriteOnly | QIODevice::Text));
        mpvConf.write("vo=gpu-next\nosc=yes\nvolume=75\n");
        mpvConf.close();

        Config cfg(cfgPath);
        cfg.setMpvConfigMode(MpvConfigMode::CustomFile);
        cfg.setMpvCustomConfigPath(mpvConfPath);
        cfg.setMpvVolume(64);

        MpvController controller(&cfg);
        QVERIFY(controller.handle() != nullptr);
        QVERIFY(!controller.effectiveConfigOptions().isEmpty());
        QVERIFY(controller.configWarnings().size() >= 2);

        // Initial property observation reflects Config UI override (64) over mpv.conf (75)
        QTRY_COMPARE(controller.volume(), 64.0);

        controller.setVolume(42.0);
        QTRY_COMPARE(controller.volume(), 42.0);

        controller.setMuted(true);
        QTRY_COMPARE(controller.isMuted(), true);

        controller.setSpeed(1.5);
        QTRY_COMPARE(controller.speed(), 1.5);

        // Aspect ratio cycling
        QCOMPARE(controller.aspectRatioLabel(), QStringLiteral("Auto"));
        controller.cycleAspectRatio();
        QCOMPARE(controller.aspectRatioLabel(), QStringLiteral("16:9"));
        controller.cycleAspectRatio();
        QCOMPARE(controller.aspectRatioLabel(), QStringLiteral("21:9"));

        // Runtime config reload reflects updated settings
        cfg.setMpvVolume(88);
        QTRY_COMPARE(controller.volume(), 88.0);
    }

    void loadsSystemMpvDirWithInputConfAndLuaScriptsSafely() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString xdgConfigHome = dir.filePath(QStringLiteral("xdg"));
        const QString mpvDir = xdgConfigHome + QStringLiteral("/mpv");
        QVERIFY(QDir().mkpath(mpvDir + QStringLiteral("/scripts")));

        QFile conf(mpvDir + QStringLiteral("/mpv.conf"));
        QVERIFY(conf.open(QIODevice::WriteOnly | QIODevice::Text));
        conf.write("vo=gpu\nosc=yes\n");
        conf.close();

        QFile inputConf(mpvDir + QStringLiteral("/input.conf"));
        QVERIFY(inputConf.open(QIODevice::WriteOnly | QIODevice::Text));
        inputConf.write("Ctrl+t set speed 1.75\n");
        inputConf.close();

        QFile luaScript(mpvDir + QStringLiteral("/scripts/test_plugin.lua"));
        QVERIFY(luaScript.open(QIODevice::WriteOnly | QIODevice::Text));
        luaScript.write(
            "mp.add_key_binding('Ctrl+y', 'set_half_speed', function() mp.set_property_number('speed', 0.5) end)\n"
            "mp.set_property('user-data/relay-lua-loaded', 'yes')\n");
        luaScript.close();

        const QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", xdgConfigHome.toUtf8());

        Config cfg(dir.filePath(QStringLiteral("config.json")));
        cfg.setMpvConfigMode(MpvConfigMode::SystemMpvDir);

        MpvController controller(&cfg);
        QVERIFY(controller.handle() != nullptr);

        // Wait for async Lua VM initialization before sending script keybinding
        QTRY_COMPARE_WITH_TIMEOUT(([&]() {
            char *v = mpv_get_property_string(controller.handle(), "user-data/relay-lua-loaded");
            const QString s = v ? QString::fromUtf8(v) : QString();
            if (v) mpv_free(v);
            return s;
        })(), QStringLiteral("\"yes\""), 5000);

        // vo=libmpv & osc=no remain enforced even with mpv.conf having vo=gpu
        char *voVal = mpv_get_property_string(controller.handle(), "vo");
        QVERIFY(voVal != nullptr);
        QCOMPARE(QString::fromUtf8(voVal), QStringLiteral("libmpv"));
        mpv_free(voVal);

        QVERIFY(controller.loadedConfigFiles().contains(mpvDir + QStringLiteral("/input.conf")));
        QVERIFY(controller.loadedConfigFiles().contains(mpvDir + QStringLiteral("/scripts/test_plugin.lua")));

        // Explicit input.conf binding executes when forwarded
        QVERIFY(controller.hasExplicitInputBinding(Qt::Key_T, Qt::ControlModifier));
        QVERIFY(controller.handleKeyInput(Qt::Key_T, Qt::ControlModifier));
        QTRY_COMPARE(controller.speed(), 1.75);

        // Lua script key binding executes via keypress forwarding
        QVERIFY(controller.handleKeyInput(Qt::Key_Y, Qt::ControlModifier));
        QTRY_COMPARE(controller.speed(), 0.5);

        // Unbound 'q' must not trigger built-in mpv quit
        QVERIFY(!controller.handleKeyInput(Qt::Key_Q, Qt::NoModifier, QStringLiteral("q")));

        if (oldXdg.isEmpty()) {
            qunsetenv("XDG_CONFIG_HOME");
        } else {
            qputenv("XDG_CONFIG_HOME", oldXdg);
        }
    }
};

QTEST_MAIN(TestMpvController)
#include "test_mpv_controller.moc"
