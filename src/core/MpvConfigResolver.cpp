#include "core/MpvConfigResolver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTextStream>

namespace relay::core {
namespace {

const QSet<QString> &protectedDirectives() {
    static const QSet<QString> kProtected = {
        QStringLiteral("vo"),
        QStringLiteral("osc"),
        QStringLiteral("osd-bar"),
        QStringLiteral("osd-level"),
        QStringLiteral("osd-font"),
        QStringLiteral("osd-font-size"),
        QStringLiteral("osd-color"),
        QStringLiteral("osd-back-color"),
        QStringLiteral("osd-border-style"),
        QStringLiteral("osd-border-size"),
        QStringLiteral("osd-border-color"),
        QStringLiteral("osd-outline-color"),
        QStringLiteral("osd-outline-size"),
        QStringLiteral("osd-shadow-color"),
        QStringLiteral("osd-shadow-offset"),
        QStringLiteral("osd-scale"),
        QStringLiteral("osd-scale-by-window"),
        QStringLiteral("osd-align-x"),
        QStringLiteral("osd-align-y"),
        QStringLiteral("osd-margin-x"),
        QStringLiteral("osd-margin-y"),
        QStringLiteral("osd-margin-y-offset"),
        QStringLiteral("osd-bar-align-x"),
        QStringLiteral("osd-bar-align-y"),
        QStringLiteral("osd-bar-w"),
        QStringLiteral("osd-bar-h"),
        QStringLiteral("osd-bar-border-size"),
        QStringLiteral("osd-bar-outline-size"),
        QStringLiteral("wid"),
        QStringLiteral("fullscreen"),
        QStringLiteral("fs"),
        QStringLiteral("force-window"),
        QStringLiteral("idle"),
        QStringLiteral("terminal"),
        QStringLiteral("input-terminal"),
        QStringLiteral("input-ipc-server"),
        QStringLiteral("player-operation-mode"),
        QStringLiteral("include"),
        QStringLiteral("config-dir"),
        QStringLiteral("input-conf"),
    };
    return kProtected;
}

QString unquoteValue(QString val) {
    val = val.trimmed();
    if (val.size() >= 2) {
        const QChar first = val.front();
        const QChar last = val.back();
        if ((first == QLatin1Char('"') && last == QLatin1Char('"')) ||
            (first == QLatin1Char('\'') && last == QLatin1Char('\''))) {
            bool closedEarly = false;
            for (int i = 1; i < val.size() - 1; ++i) {
                const QChar c = val.at(i);
                if (first == QLatin1Char('"') && c == QLatin1Char('\\') && i + 1 < val.size() - 1) {
                    ++i;
                    continue;
                }
                if (c == first) {
                    closedEarly = true;
                    break;
                }
            }
            if (!closedEarly) {
                return val.mid(1, val.size() - 2);
            }
        }
    }
    return val;
}

QString stripInlineComment(const QString &line) {
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (inDouble && c == QLatin1Char('\\') && i + 1 < line.size()) {
            ++i;
            continue;
        }
        if (c == QLatin1Char('\'') && !inDouble) {
            inSingle = !inSingle;
        } else if (c == QLatin1Char('"') && !inSingle) {
            inDouble = !inDouble;
        } else if (c == QLatin1Char('#') && !inSingle && !inDouble) {
            // In mpv.conf, unquoted '#' inside a value (e.g. sub-color=#FFFFFF) is only a comment at line start or after whitespace.
            if (i == 0 || line.at(i - 1).isSpace()) {
                return line.left(i);
            }
        }
    }
    return line;
}

bool parseOptionLine(const QString &alreadyStrippedLine, QString &outKey, QString &outValue) {
    QString line = alreadyStrippedLine.trimmed();
    if (line.isEmpty()) return false;

    if (line.startsWith(QStringLiteral("--"))) {
        line = line.mid(2);
    }

    const int eqIdx = line.indexOf(QLatin1Char('='));
    if (eqIdx > 0) {
        outKey = line.left(eqIdx).trimmed();
        outValue = unquoteValue(line.mid(eqIdx + 1));
        if (outKey.startsWith(QStringLiteral("no-")) && outKey.size() > 3 &&
            MpvConfigResolver::isProtectedEmbeddedDirective(outKey.mid(3))) {
            outKey = outKey.mid(3);
            outValue = QStringLiteral("no");
        }
        return !outKey.isEmpty();
    }

    int wsIdx = -1;
    for (int i = 0; i < line.size(); ++i) {
        if (line.at(i).isSpace()) {
            wsIdx = i;
            break;
        }
    }
    if (wsIdx > 0) {
        outKey = line.left(wsIdx).trimmed();
        outValue = unquoteValue(line.mid(wsIdx + 1));
        if (outKey.startsWith(QStringLiteral("no-")) && outKey.size() > 3 &&
            MpvConfigResolver::isProtectedEmbeddedDirective(outKey.mid(3))) {
            outKey = outKey.mid(3);
            outValue = QStringLiteral("no");
        }
        return !outKey.isEmpty();
    }

    if (line.startsWith(QStringLiteral("no-")) && line.size() > 3) {
        outKey = line.mid(3);
        outValue = QStringLiteral("no");
    } else {
        outKey = line;
        outValue = QStringLiteral("yes");
    }
    return true;
}

void upsertOption(QList<MpvOption> &options, const QString &key, const QString &value, const QString &source) {
    for (auto &opt : options) {
        if (opt.key == key) {
            opt.value = value;
            opt.source = source;
            return;
        }
    }
    options.append(MpvOption{key, value, source});
}

bool isOsdUiDirective(const QString &key) {
    static const QSet<QString> kOsdUi = {
        QStringLiteral("osd-bar"),
        QStringLiteral("osd-level"),
        QStringLiteral("osd-font"),
        QStringLiteral("osd-font-size"),
        QStringLiteral("osd-color"),
        QStringLiteral("osd-back-color"),
        QStringLiteral("osd-border-style"),
        QStringLiteral("osd-border-size"),
        QStringLiteral("osd-border-color"),
        QStringLiteral("osd-outline-color"),
        QStringLiteral("osd-outline-size"),
        QStringLiteral("osd-shadow-color"),
        QStringLiteral("osd-shadow-offset"),
        QStringLiteral("osd-scale"),
        QStringLiteral("osd-scale-by-window"),
        QStringLiteral("osd-align-x"),
        QStringLiteral("osd-align-y"),
        QStringLiteral("osd-margin-x"),
        QStringLiteral("osd-margin-y"),
        QStringLiteral("osd-margin-y-offset"),
        QStringLiteral("osd-bar-align-x"),
        QStringLiteral("osd-bar-align-y"),
        QStringLiteral("osd-bar-w"),
        QStringLiteral("osd-bar-h"),
        QStringLiteral("osd-bar-border-size"),
        QStringLiteral("osd-bar-outline-size"),
    };
    return kOsdUi.contains(key);
}

void parseMpvConfFile(const QString &filePath,
                      const QString &sourceLabel,
                      bool allowUserOsdDirectives,
                      MpvResolvedConfig &out) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        out.warnings.append(QStringLiteral("Could not open mpv config file: %1").arg(filePath));
        return;
    }
    out.loadedFiles.append(filePath);

    QTextStream stream(&file);
    QString activeSection = QStringLiteral("default");
    int lineNo = 0;
    while (!stream.atEnd()) {
        ++lineNo;
        const QString raw = stream.readLine();
        const QString trimmed = stripInlineComment(raw).trimmed();
        if (trimmed.isEmpty()) continue;

        if (trimmed.startsWith(QLatin1Char('[')) && trimmed.endsWith(QLatin1Char(']'))) {
            activeSection = trimmed.mid(1, trimmed.size() - 2).trimmed();
            if (activeSection != QLatin1String("default")) {
                out.warnings.append(
                    QStringLiteral("%1:%2: Conditional profile [%3] skipped in embedded resolver")
                        .arg(QFileInfo(filePath).fileName())
                        .arg(lineNo)
                        .arg(activeSection));
            }
            continue;
        }

        if (activeSection != QLatin1String("default")) {
            continue;
        }

        QString key;
        QString value;
        if (!parseOptionLine(trimmed, key, value)) continue;

        if (MpvConfigResolver::isProtectedEmbeddedDirective(key) &&
            !(allowUserOsdDirectives && isOsdUiDirective(key))) {
            out.warnings.append(
                QStringLiteral("%1:%2: Ignored '%3=%4' (controlled by embedded player)")
                    .arg(QFileInfo(filePath).fileName())
                    .arg(lineNo)
                    .arg(key, value));
            continue;
        }

        upsertOption(out.options, key, value, sourceLabel);
    }
}

void scanInputConf(const QString &inputConfPath, MpvResolvedConfig &out) {
    QFile file(inputConfPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        out.warnings.append(QStringLiteral("Could not open input.conf: %1").arg(inputConfPath));
        return;
    }
    out.loadedFiles.append(inputConfPath);

    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stripInlineComment(stream.readLine()).trimmed();
        if (line.isEmpty()) continue;
        int ws = -1;
        for (int i = 0; i < line.size(); ++i) {
            if (line.at(i).isSpace()) {
                ws = i;
                break;
            }
        }
        if (ws > 0) {
            out.inputBindings.insert(line.left(ws).trimmed());
        }
    }
}

void scanScriptOpts(const QString &mpvDir, MpvResolvedConfig &out) {
    const QDir scriptOptsDir(QDir(mpvDir).filePath(QStringLiteral("script-opts")));
    if (!scriptOptsDir.exists()) return;

    const QFileInfoList entries =
        scriptOptsDir.entryInfoList(QStringList{QStringLiteral("*.conf")},
                                    QDir::Files,
                                    QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : entries) {
        const QString fileName = fi.fileName();
        if (fileName.size() <= 5) continue;
        const QString prefix = fileName.chopped(5).trimmed();
        if (prefix.isEmpty()) continue;

        QFile file(fi.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            out.warnings.append(
                QStringLiteral("Could not open script-opts file: %1").arg(fi.absoluteFilePath()));
            continue;
        }
        out.loadedFiles.append(fi.absoluteFilePath());

        QTextStream stream(&file);
        while (!stream.atEnd()) {
            const QString line = stripInlineComment(stream.readLine()).trimmed();
            if (line.isEmpty()) continue;
            const int eqIdx = line.indexOf(QLatin1Char('='));
            if (eqIdx <= 0) continue;
            const QString key = line.left(eqIdx).trimmed();
            const QString val = line.mid(eqIdx + 1).trimmed();
            if (key.isEmpty()) continue;

            const QString fullKey = prefix + QLatin1Char('-') + key;
            bool updated = false;
            for (auto &pair : out.scriptOpts) {
                if (pair.first == fullKey) {
                    pair.second = val;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                out.scriptOpts.append(qMakePair(fullKey, val));
            }
        }
    }
}

void scanUserScripts(const QString &mpvDir, MpvResolvedConfig &out) {
    const QDir scriptsDir(QDir(mpvDir).filePath(QStringLiteral("scripts")));
    if (!scriptsDir.exists()) return;

    const QFileInfoList entries = scriptsDir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                                                           QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : entries) {
        if (fi.isFile()) {
            const QString ext = fi.suffix().toLower();
            if (ext == QLatin1String("lua") || ext == QLatin1String("js") || ext == QLatin1String("so") ||
                ext == QLatin1String("dylib")) {
                out.loadedFiles.append(fi.absoluteFilePath());
                out.scriptPaths.append(fi.absoluteFilePath());
            }
        } else if (fi.isDir()) {
            const QDir sub(fi.absoluteFilePath());
            if (sub.exists(QStringLiteral("main.lua")) || sub.exists(QStringLiteral("main.js"))) {
                out.loadedFiles.append(fi.absoluteFilePath());
                out.scriptPaths.append(fi.absoluteFilePath());
            }
        }
    }
}

}

QString MpvConfigResolver::defaultSystemMpvDir() {
    const QString xdgConfig = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (!xdgConfig.isEmpty()) {
        return QDir(xdgConfig).filePath(QStringLiteral("mpv"));
    }
    return QDir(QDir::homePath()).filePath(QStringLiteral(".config/mpv"));
}

bool MpvConfigResolver::isProtectedEmbeddedDirective(const QString &key) {
    return protectedDirectives().contains(key);
}

MpvResolvedConfig MpvConfigResolver::resolve(MpvConfigMode mode,
                                             const QString &systemMpvDir,
                                             const QString &customFilePath,
                                             const MpvUiOverrides &overrides) {
    MpvResolvedConfig result;

    upsertOption(result.options, QStringLiteral("keep-open"), QStringLiteral("yes"), QStringLiteral("builtin"));
    upsertOption(result.options, QStringLiteral("hwdec"), QStringLiteral("auto-safe"), QStringLiteral("builtin"));
    upsertOption(result.options, QStringLiteral("ytdl"), QStringLiteral("no"), QStringLiteral("builtin"));

    const bool allowUserOsdDirectives = (mode == MpvConfigMode::SystemMpvDir);

    if (mode == MpvConfigMode::SystemMpvDir) {
        const QString dir = systemMpvDir.isEmpty() ? defaultSystemMpvDir() : systemMpvDir;
        const QFileInfo dirInfo(dir);
        if (dirInfo.exists() && dirInfo.isDir()) {
            upsertOption(result.options, QStringLiteral("config-dir"), dirInfo.absoluteFilePath(), QStringLiteral("system"));
            upsertOption(result.options, QStringLiteral("load-scripts"), QStringLiteral("yes"), QStringLiteral("system"));
            upsertOption(result.options, QStringLiteral("input-default-bindings"), QStringLiteral("yes"), QStringLiteral("system"));
            upsertOption(result.options, QStringLiteral("osd-level"), QStringLiteral("1"), QStringLiteral("system"));
            upsertOption(result.options, QStringLiteral("osd-bar"), QStringLiteral("no"), QStringLiteral("system"));

            const QString confPath = QDir(dir).filePath(QStringLiteral("mpv.conf"));
            if (QFileInfo::exists(confPath)) {
                parseMpvConfFile(confPath, QStringLiteral("system"), allowUserOsdDirectives, result);
            }

            const QString inputConfPath = QDir(dir).filePath(QStringLiteral("input.conf"));
            if (QFileInfo::exists(inputConfPath)) {
                upsertOption(result.options, QStringLiteral("input-conf"), inputConfPath, QStringLiteral("system"));
                scanInputConf(inputConfPath, result);
            }

            scanUserScripts(dir, result);
            scanScriptOpts(dir, result);
        } else {
            result.warnings.append(QStringLiteral("System mpv directory not found at %1").arg(dir));
        }
    } else if (mode == MpvConfigMode::CustomFile) {
        const QFileInfo fi(customFilePath);
        if (!customFilePath.isEmpty() && fi.exists() && fi.isFile()) {
            parseMpvConfFile(customFilePath, QStringLiteral("custom-file"), false, result);
        } else {
            result.warnings.append(QStringLiteral("Custom mpv config file missing: %1").arg(customFilePath));
        }
    }

    if (!overrides.hwdec.trimmed().isEmpty()) {
        upsertOption(result.options, QStringLiteral("hwdec"), overrides.hwdec.trimmed(), QStringLiteral("ui"));
    }
    if (overrides.volume.has_value()) {
        upsertOption(result.options, QStringLiteral("volume"), QString::number(*overrides.volume), QStringLiteral("ui"));
    }
    if (overrides.mute.has_value()) {
        upsertOption(result.options, QStringLiteral("mute"), *overrides.mute ? QStringLiteral("yes") : QStringLiteral("no"), QStringLiteral("ui"));
    }
    if (!overrides.subLang.trimmed().isEmpty()) {
        upsertOption(result.options, QStringLiteral("slang"), overrides.subLang.trimmed(), QStringLiteral("ui"));
    }
    if (!overrides.audioLang.trimmed().isEmpty()) {
        upsertOption(result.options, QStringLiteral("alang"), overrides.audioLang.trimmed(), QStringLiteral("ui"));
    }

    for (const QString &rawLine : overrides.extraLines) {
        const QString stripped = stripInlineComment(rawLine).trimmed();
        if (stripped.isEmpty()) continue;
        QString key;
        QString val;
        if (!parseOptionLine(stripped, key, val)) continue;
        if (isProtectedEmbeddedDirective(key) &&
            !(allowUserOsdDirectives && isOsdUiDirective(key))) {
            result.warnings.append(
                QStringLiteral("Extra option '%1=%2' ignored (controlled by embedded player)").arg(key, val));
            continue;
        }
        upsertOption(result.options, key, val, QStringLiteral("extra"));
    }

    // 4. Hard embedded invariants (must never be overridden).
    // In SystemMpvDir mode, leave OSD visibility/styling to user config and Lua scripts.
    upsertOption(result.options, QStringLiteral("vo"), QStringLiteral("libmpv"), QStringLiteral("required"));
    upsertOption(result.options, QStringLiteral("osc"), QStringLiteral("no"), QStringLiteral("required"));
    if (!allowUserOsdDirectives) {
        upsertOption(result.options, QStringLiteral("osd-bar"), QStringLiteral("no"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-level"), QStringLiteral("0"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-scale-by-window"), QStringLiteral("no"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-border-style"), QStringLiteral("background-box"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-border-size"), QStringLiteral("6"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-shadow-offset"), QStringLiteral("0"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-color"), QStringLiteral("#FFFFFFFF"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-back-color"), QStringLiteral("#E8141416"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-font-size"), QStringLiteral("15"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-align-x"), QStringLiteral("left"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-align-y"), QStringLiteral("top"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-margin-x"), QStringLiteral("20"), QStringLiteral("required"));
        upsertOption(result.options, QStringLiteral("osd-margin-y"), QStringLiteral("76"), QStringLiteral("required"));
    }
    upsertOption(result.options, QStringLiteral("keep-open"), QStringLiteral("yes"), QStringLiteral("required"));

    return result;
}

}
