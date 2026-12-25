#include "core/Config.h"
#include "player/MpvController.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QtTest>

#include <mpv/client.h>

#include <memory>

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

        QTRY_COMPARE(controller.volume(), 64.0);

        controller.setVolume(42.0);
        QTRY_COMPARE(controller.volume(), 42.0);

        controller.setMuted(true);
        QTRY_COMPARE(controller.isMuted(), true);

        controller.setSpeed(1.5);
        QTRY_COMPARE(controller.speed(), 1.5);

        controller.setBrightness(12);
        QTRY_COMPARE(controller.brightness(), 12.0);
        controller.setContrast(-8);
        QTRY_COMPARE(controller.contrast(), -8.0);
        controller.setGamma(5);
        QTRY_COMPARE(controller.gamma(), 5.0);
        controller.setSaturation(15);
        QTRY_COMPARE(controller.saturation(), 15.0);
        controller.setHue(-10);
        QTRY_COMPARE(controller.hue(), -10.0);
        controller.setSubPos(85);
        QTRY_COMPARE(controller.subPos(), 85.0);

        controller.resetVideoAdjustments();
        QTRY_COMPARE(controller.speed(), 1.0);
        QTRY_COMPARE(controller.brightness(), 0.0);
        QTRY_COMPARE(controller.contrast(), 0.0);
        QTRY_COMPARE(controller.gamma(), 0.0);
        QTRY_COMPARE(controller.saturation(), 0.0);
        QTRY_COMPARE(controller.hue(), 0.0);
        QTRY_COMPARE(controller.subPos(), 100.0);

        controller.applyOsdTheme(QStringLiteral("Manrope"),
                                 QStringLiteral("#FFFFFF"),
                                 QStringLiteral("#E8141416"),
                                 14, 20, 98, 2.0);
        char *osdBar = mpv_get_property_string(controller.handle(), "osd-bar");
        QVERIFY(osdBar != nullptr);
        QCOMPARE(QString::fromUtf8(osdBar), QStringLiteral("no"));
        mpv_free(osdBar);
        char *osdStyle = mpv_get_property_string(controller.handle(), "osd-border-style");
        QVERIFY(osdStyle != nullptr);
        QCOMPARE(QString::fromUtf8(osdStyle), QStringLiteral("background-box"));
        mpv_free(osdStyle);

        QCOMPARE(controller.aspectRatioLabel(), QStringLiteral("Auto"));
        controller.cycleAspectRatio();
        QCOMPARE(controller.aspectRatioLabel(), QStringLiteral("16:9"));
        controller.cycleAspectRatio();
        QCOMPARE(controller.aspectRatioLabel(), QStringLiteral("21:9"));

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

        QVERIFY(controller.hasExplicitInputBinding(Qt::Key_T, Qt::ControlModifier));
        QVERIFY(controller.handleKeyInput(Qt::Key_T, Qt::ControlModifier));
        QTRY_COMPARE(controller.speed(), 1.75);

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

    void defersDestroyUntilActiveRenderContextsRelease() {
        struct FakeRenderHost final : public MpvRenderHost {
            bool active = true;
            int prepareCalls = 0;
            int resumeCalls = 0;

            bool hasActiveRenderContext() const override { return active; }
            bool prepareForMpvDestroy() override {
                ++prepareCalls;
                return active;
            }
            void resumeAfterMpvRecreate() override { ++resumeCalls; }
        };

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString mpvConfPath = dir.filePath(QStringLiteral("custom.conf"));
        QFile f(mpvConfPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("volume=55\n");
        f.close();

        Config cfg(dir.filePath(QStringLiteral("config.json")));
        MpvController controller(&cfg);
        mpv_handle *initialHandle = controller.handle();
        QVERIFY(initialHandle != nullptr);

        auto host = std::make_shared<FakeRenderHost>();
        controller.registerRenderHost(host);

        QSignalSpy handleSpy(&controller, &MpvController::handleChanged);
        cfg.setMpvCustomConfigPath(mpvConfPath);
        cfg.setMpvConfigMode(MpvConfigMode::CustomFile);

        // Teardown must block binding new contexts and wait until the host frees its render context.
        QCOMPARE(host->prepareCalls, 1);
        QVERIFY(controller.handle() == nullptr);
        QCOMPARE(handleSpy.count(), 1);

        cfg.setMpvVolume(73);
        QVERIFY(controller.handle() == nullptr);

        host->active = false;
        QMetaObject::invokeMethod(&controller, "onRenderContextReleased", Qt::QueuedConnection);

        QTRY_VERIFY(controller.handle() != nullptr);
        QCOMPARE(host->resumeCalls, 1);
        QCOMPARE(handleSpy.count(), 2);
        QTRY_COMPARE(controller.volume(), 73.0);
    }
};

QTEST_MAIN(TestMpvController)
#include "test_mpv_controller.moc"
