#include "core/MpvConfigResolver.h"
#include "core/KeybindConflictDetector.h"
#include "core/KeybindUtils.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace relay::core;

namespace {

QString findOptionValue(const MpvResolvedConfig &cfg, const QString &key) {
    for (const auto &opt : cfg.options) {
        if (opt.key == key) return opt.value;
    }
    return {};
}

}

class TestMpvConfigResolver : public QObject {
    Q_OBJECT

private slots:
    void protectsEmbeddedDirectivesAndScriptsFromExternalFilesAndExtraLines() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString confPath = dir.filePath(QStringLiteral("mpv.conf"));

        QFile f(confPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(
            "# User mpv config\n"
            "vo=gpu-next\n"
            "osc=yes\n"
            "osd-bar=yes\n"
            "osd-level=3\n"
            "osd-font=Comic Sans MS\n"
            "load-scripts=yes\n"
            "scripts=/tmp/fake.lua\n"
            "script-opts=subdl-api_key=abc\n"
            "input-conf=/tmp/input.conf\n"
            "input-default-bindings=yes\n"
            "fullscreen\n"
            "deband=yes # inline comment\n"
            "alang=\"jpn,eng\"\n"
            "no-keepaspect-window\n"
            "\n"
            "[hdr-profile]\n"
            "target-peak=400\n");
        f.close();

        MpvUiOverrides overrides;
        overrides.hwdec = QStringLiteral("videotoolbox");
        overrides.volume = 80;
        overrides.subLang = QStringLiteral("eng");
        overrides.extraLines = {
            QStringLiteral("vo=wlshm"),
            QStringLiteral("scripts=/tmp/extra.lua"),
            QStringLiteral("scale=spline36"),
        };

        const MpvResolvedConfig resolved =
            MpvConfigResolver::resolve(MpvConfigMode::CustomFile, {}, confPath, overrides);

        QCOMPARE(findOptionValue(resolved, QStringLiteral("vo")), QStringLiteral("libmpv"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osc")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-bar")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-level")), QStringLiteral("0"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("load-scripts")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("input-default-bindings")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("scripts")), QString());
        QCOMPARE(findOptionValue(resolved, QStringLiteral("script-opts")), QString());
        QCOMPARE(findOptionValue(resolved, QStringLiteral("input-conf")), QString());
        QCOMPARE(findOptionValue(resolved, QStringLiteral("keep-open")), QStringLiteral("yes"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("deband")), QStringLiteral("yes"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("alang")), QStringLiteral("jpn,eng"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("keepaspect-window")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("hwdec")), QStringLiteral("videotoolbox"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("volume")), QStringLiteral("80"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("slang")), QStringLiteral("eng"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("scale")), QStringLiteral("spline36"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("target-peak")), QString());

        QVERIFY(resolved.warnings.size() >= 10);
        QCOMPARE(resolved.loadedFiles, QStringList{confPath});
    }

    void systemDirModeLoadsOnlyMpvConfAndIgnoresScriptsAndInputConf() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString confPath = dir.filePath(QStringLiteral("mpv.conf"));
        QFile f(confPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("hwdec=vaapi\nosd-level=2\nscale=ewa_lanczos\n");
        f.close();

        // Populate legacy input.conf, scripts, and script-opts — all must be completely ignored.
        const QString inputPath = dir.filePath(QStringLiteral("input.conf"));
        QFile inf(inputPath);
        QVERIFY(inf.open(QIODevice::WriteOnly | QIODevice::Text));
        inf.write("Ctrl+r cycle_values speed 1.0 1.5\n");
        inf.close();

        QDir(dir.path()).mkpath(QStringLiteral("scripts/subdl"));
        QFile lf(dir.filePath(QStringLiteral("scripts/subdl/main.lua")));
        QVERIFY(lf.open(QIODevice::WriteOnly | QIODevice::Text));
        lf.write("-- lua plugin\n");
        lf.close();

        QDir(dir.path()).mkpath(QStringLiteral("script-opts"));
        QFile sof(dir.filePath(QStringLiteral("script-opts/subdl.conf")));
        QVERIFY(sof.open(QIODevice::WriteOnly | QIODevice::Text));
        sof.write("api_key=should_ignore\n");
        sof.close();

        MpvUiOverrides overrides;
        overrides.hwdec.clear();

        const MpvResolvedConfig resolved =
            MpvConfigResolver::resolve(MpvConfigMode::SystemMpvDir, dir.path(), {}, overrides);

        QCOMPARE(findOptionValue(resolved, QStringLiteral("hwdec")), QStringLiteral("vaapi"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("scale")), QStringLiteral("ewa_lanczos"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("load-scripts")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("input-default-bindings")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-level")), QStringLiteral("0"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-bar")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("config-dir")), QString());
        QCOMPARE(findOptionValue(resolved, QStringLiteral("input-conf")), QString());
        QCOMPARE(resolved.loadedFiles, QStringList{confPath});
        QCOMPARE(resolved.warnings.size(), 1);
    }

    void detectsRelayAndPluginKeybindConflictsAndCaseSensitivity() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QCOMPARE(KeybindUtils::normalizeMpvKey(QStringLiteral("Ctrl+u")), QStringLiteral("Ctrl+u"));
        QCOMPARE(KeybindUtils::normalizeMpvKey(QStringLiteral("Ctrl+U")), QStringLiteral("Ctrl+Shift+u"));
        QCOMPARE(KeybindUtils::normalizeQtKey(QStringLiteral("Ctrl+Shift+U")), QStringLiteral("Ctrl+Shift+u"));
        QCOMPARE(KeybindUtils::normalizeQtKey(QStringLiteral("Ctrl+U")), QStringLiteral("Ctrl+u"));

        Config cfg(dir.filePath(QStringLiteral("cfg.json")));
        cfg.setPlayerKeybind(QStringLiteral("subtitles"), QStringLiteral("Ctrl+U"));

        const QList<PluginKeybindInput> plugins = {
            {QStringLiteral("relay.builtin.subdl"), QStringLiteral("SubDL Subtitles"),
             QStringLiteral("subdl_search"), QStringLiteral("Search SubDL Subtitles"), QStringLiteral("Ctrl+U")},
            {QStringLiteral("relay.builtin.subdl"), QStringLiteral("SubDL Subtitles"),
             QStringLiteral("subdl_manual"), QStringLiteral("Manual SubDL Search"), QStringLiteral("Ctrl+Shift+U")},
            {QStringLiteral("relay.builtin.recognize"), QStringLiteral("Song Recognition"),
             QStringLiteral("recognize_song"), QStringLiteral("Recognize Current Song"), QStringLiteral("Ctrl+R")},
        };
        const auto bindings = KeybindConflictDetector::collectBindings(&cfg, plugins);
        const auto conflicts = KeybindConflictDetector::detectConflicts(bindings);

        // Ctrl+u collides between Relay Player subtitles and SubDL auto-search; Ctrl+Shift+u does NOT collide.
        QCOMPARE(conflicts.size(), 1);
        QCOMPARE(conflicts.first().canonicalKey, QStringLiteral("Ctrl+u"));
        QCOMPARE(conflicts.first().entries.size(), 2);

#ifdef Q_OS_MACOS
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_Left, Qt::KeypadModifier), QStringLiteral("LEFT"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_Right, Qt::KeypadModifier), QStringLiteral("RIGHT"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_Up, Qt::KeypadModifier), QStringLiteral("UP"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_Down, Qt::KeypadModifier), QStringLiteral("DOWN"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_Left, Qt::ShiftModifier | Qt::KeypadModifier),
                 QStringLiteral("Shift+LEFT"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_Home, Qt::KeypadModifier), QStringLiteral("HOME"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_End, Qt::KeypadModifier), QStringLiteral("END"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_PageUp, Qt::KeypadModifier), QStringLiteral("PGUP"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_PageDown, Qt::KeypadModifier), QStringLiteral("PGDWN"));
        QCOMPARE(KeybindUtils::qtEventToMpvKey(Qt::Key_1, Qt::KeypadModifier), QStringLiteral("KP_1"));
#endif
    }
};

QTEST_MAIN(TestMpvConfigResolver)
#include "test_mpv_config_resolver.moc"
