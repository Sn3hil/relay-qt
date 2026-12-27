#include "core/Config.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>
#include <limits>

using namespace relay::core;

class TestConfig : public QObject {
    Q_OBJECT

private slots:
    void normalizeServerUrlHandlesTrailingSlashesAndInvalidInputs() {
        QCOMPARE(Config::normalizeServerUrl(QStringLiteral("https://relay.example.com/")),
                 QStringLiteral("https://relay.example.com"));
        QCOMPARE(Config::normalizeServerUrl(QStringLiteral("  http://localhost:9069/// ")),
                 QStringLiteral("http://localhost:9069"));
        QCOMPARE(Config::normalizeServerUrl(QStringLiteral("ftp://example.com")), QString());
        QCOMPARE(Config::normalizeServerUrl(QStringLiteral("not a url")), QString());
    }

    void roundTripPersistenceAndPluginSettings() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("config.json"));

        {
            Config cfg(path);
            cfg.setServerUrl(QStringLiteral("https://relay.test/"));
            cfg.setThemeId(QStringLiteral("com.example.midnight"));
            cfg.setUiScale(1.25);
            cfg.setAuthMethod(AuthMethod::OAuth);
            cfg.setMpvConfigMode(MpvConfigMode::CustomFile);
            cfg.setMpvCustomConfigPath(QStringLiteral("/tmp/custom.conf"));
            cfg.setMpvHwdec(QStringLiteral("vaapi"));
            cfg.setMpvVolume(85);
            cfg.setMpvMute(true);
            cfg.setMpvSubLang(QStringLiteral("jpn,eng"));
            cfg.setMpvAudioLang(QStringLiteral("jpn"));
            cfg.setMpvExtraOptions({QStringLiteral("deband=yes"), QStringLiteral("scale=ewa_lanczos")});
            cfg.setDynamicBannerColors(false);
            cfg.setPlayerKeybind(QStringLiteral("subtitles"), QStringLiteral("C"));
            cfg.setPlayerKeybind(QStringLiteral("mute"), QStringLiteral(""));
            cfg.setPluginEnabled(QStringLiteral("builtin.syncplay"), true);
            cfg.setPluginSettingValue(QStringLiteral("builtin.syncplay"), QStringLiteral("room"),
                                      QStringLiteral("movie-night"));
        }

        Config reloaded(path);
        QCOMPARE(reloaded.serverUrl(), QStringLiteral("https://relay.test"));
        QCOMPARE(reloaded.themeId(), QStringLiteral("com.example.midnight"));
        QCOMPARE(reloaded.uiScale(), 1.25);
        reloaded.setUiScale(5.0);
        QCOMPARE(reloaded.uiScale(), 1.50);
        reloaded.setUiScale(0.2);
        QCOMPARE(reloaded.uiScale(), 0.75);
        QCOMPARE(reloaded.authMethod(), AuthMethod::OAuth);
        QCOMPARE(reloaded.mpvConfigMode(), MpvConfigMode::CustomFile);
        QCOMPARE(reloaded.mpvCustomConfigPath(), QStringLiteral("/tmp/custom.conf"));
        QCOMPARE(reloaded.mpvHwdec(), QStringLiteral("vaapi"));
        QCOMPARE(reloaded.mpvVolume(), 85);
        QCOMPARE(reloaded.mpvMute(), true);
        QCOMPARE(reloaded.mpvSubLang(), QStringLiteral("jpn,eng"));
        QCOMPARE(reloaded.mpvAudioLang(), QStringLiteral("jpn"));
        QCOMPARE(reloaded.mpvExtraOptions(),
                 (QStringList{QStringLiteral("deband=yes"), QStringLiteral("scale=ewa_lanczos")}));
        QCOMPARE(reloaded.dynamicBannerColors(), false);
        QCOMPARE(reloaded.playerKeybind(QStringLiteral("subtitles")), QStringLiteral("c"));
        QCOMPARE(reloaded.playerKeybind(QStringLiteral("mute")), QString());
        reloaded.resetPlayerKeybind(QStringLiteral("mute"));
        QCOMPARE(reloaded.playerKeybind(QStringLiteral("mute")), QStringLiteral("m"));
        QCOMPARE(reloaded.isPluginEnabled(QStringLiteral("builtin.syncplay"), false), true);
        QCOMPARE(reloaded.pluginSettings(QStringLiteral("builtin.syncplay"))
                     .value(QStringLiteral("room"))
                     .toString(),
                 QStringLiteral("movie-night"));
    }

    void corruptJsonFallsBackWithoutCrashing() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("bad.json"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{broken json");
        f.close();

        Config cfg(path);
        QCOMPARE(cfg.themeId(), QStringLiteral("relay-noir"));
        QCOMPARE(cfg.dynamicBannerColors(), true);
        QCOMPARE(cfg.serverUrl(), QStringLiteral("https://relay.kshiyo.dpdns.org"));
    }

    void rejectsInvalidServerUrlsAndNonFiniteUiScale() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Config cfg(dir.filePath(QStringLiteral("config.json")));
        cfg.setUiScale(1.25);
        cfg.setUiScale(std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(cfg.uiScale(), 1.25);

        QVERIFY(Config::normalizeServerUrl(QStringLiteral("https://example.com?a=1")).isEmpty());
        QVERIFY(Config::normalizeServerUrl(QStringLiteral("https://example.com#frag")).isEmpty());
        QVERIFY(Config::normalizeServerUrl(QStringLiteral("https://user:pass@example.com")).isEmpty());
        QCOMPARE(Config::normalizeServerUrl(QStringLiteral("https://example.com/")),
                 QStringLiteral("https://example.com"));
    }
};

QTEST_MAIN(TestConfig)
#include "test_config.moc"
