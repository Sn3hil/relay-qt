#include "core/MpvConfigResolver.h"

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
    void protectsEmbeddedDirectivesFromExternalFilesAndExtraLines() {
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
        overrides.extraLines = {QStringLiteral("vo=wlshm"), QStringLiteral("scale=spline36")};

        const MpvResolvedConfig resolved =
            MpvConfigResolver::resolve(MpvConfigMode::CustomFile, {}, confPath, overrides);

        QCOMPARE(findOptionValue(resolved, QStringLiteral("vo")), QStringLiteral("libmpv"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osc")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-bar")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-level")), QStringLiteral("0"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-border-style")), QStringLiteral("background-box"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("keep-open")), QStringLiteral("yes"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("deband")), QStringLiteral("yes"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("alang")), QStringLiteral("jpn,eng"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("keepaspect-window")), QStringLiteral("no"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("hwdec")), QStringLiteral("videotoolbox"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("volume")), QStringLiteral("80"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("slang")), QStringLiteral("eng"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("scale")), QStringLiteral("spline36"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("target-peak")), QString());

        QVERIFY(resolved.warnings.size() >= 4);
        QCOMPARE(resolved.loadedFiles, QStringList{confPath});
    }

    void systemDirModeSetsConfigDirInputConfAndScripts() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString confPath = dir.filePath(QStringLiteral("mpv.conf"));
        QFile f(confPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("hwdec=vaapi\nosd-level=2\nosd-font=Inter\n");
        f.close();

        const QString inputPath = dir.filePath(QStringLiteral("input.conf"));
        QFile inf(inputPath);
        QVERIFY(inf.open(QIODevice::WriteOnly | QIODevice::Text));
        inf.write("# keybinds\nCtrl+r cycle_values speed 1.0 1.5\n");
        inf.close();

        QDir(dir.path()).mkpath(QStringLiteral("scripts/mod"));
        const QString luaPath = dir.filePath(QStringLiteral("scripts/helper.lua"));
        QFile lf(luaPath);
        QVERIFY(lf.open(QIODevice::WriteOnly | QIODevice::Text));
        lf.write("-- lua plugin\n");
        lf.close();

        const QString modMainPath = dir.filePath(QStringLiteral("scripts/mod/main.lua"));
        QFile mf(modMainPath);
        QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Text));
        mf.write("-- folder lua plugin\n");
        mf.close();

        QDir(dir.path()).mkpath(QStringLiteral("script-opts"));
        const QString scriptOptPath = dir.filePath(QStringLiteral("script-opts/helper.conf"));
        QFile sof(scriptOptPath);
        QVERIFY(sof.open(QIODevice::WriteOnly | QIODevice::Text));
        sof.write("# script options\ngreeting=hello,world\ncolor=#FF00AA\n");
        sof.close();

        MpvUiOverrides overrides;
        overrides.hwdec.clear();

        const MpvResolvedConfig resolved =
            MpvConfigResolver::resolve(MpvConfigMode::SystemMpvDir, dir.path(), {}, overrides);

        QCOMPARE(findOptionValue(resolved, QStringLiteral("config-dir")), dir.path());
        QCOMPARE(findOptionValue(resolved, QStringLiteral("load-scripts")), QStringLiteral("yes"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("input-default-bindings")), QStringLiteral("yes"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("input-conf")), inputPath);
        QCOMPARE(findOptionValue(resolved, QStringLiteral("hwdec")), QStringLiteral("vaapi"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-level")), QStringLiteral("2"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-font")), QStringLiteral("Inter"));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("osd-bar")), QStringLiteral("no"));
        QVERIFY(resolved.warnings.isEmpty());
        QVERIFY(resolved.inputBindings.contains(QStringLiteral("Ctrl+r")));
        QVERIFY(resolved.loadedFiles.contains(confPath));
        QVERIFY(resolved.loadedFiles.contains(inputPath));
        QVERIFY(resolved.loadedFiles.contains(luaPath));
        QVERIFY(resolved.loadedFiles.contains(dir.filePath(QStringLiteral("scripts/mod"))));
        QVERIFY(resolved.loadedFiles.contains(scriptOptPath));
        QVERIFY(resolved.scriptPaths.contains(luaPath));
        QVERIFY(resolved.scriptPaths.contains(dir.filePath(QStringLiteral("scripts/mod"))));
        QVERIFY(resolved.scriptOpts.contains(qMakePair(QStringLiteral("helper-greeting"), QStringLiteral("hello,world"))));
        QVERIFY(resolved.scriptOpts.contains(qMakePair(QStringLiteral("helper-color"), QStringLiteral("#FF00AA"))));
        QCOMPARE(findOptionValue(resolved, QStringLiteral("helper-greeting")), QString());
    }
};

QTEST_MAIN(TestMpvConfigResolver)
#include "test_mpv_config_resolver.moc"
