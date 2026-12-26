#pragma once

#include "core/Config.h"

#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

namespace relay::core {

struct MpvOption {
    QString key;
    QString value;
    QString source;
};

struct MpvUiOverrides {
    QString hwdec = QStringLiteral("auto-safe");
    std::optional<int> volume;
    std::optional<bool> mute;
    QString subLang;
    QString audioLang;
    QStringList extraLines;
};

struct MpvResolvedConfig {
    QList<MpvOption> options;
    QStringList warnings;
    QStringList loadedFiles;
    QStringList scriptPaths;
    QList<QPair<QString, QString>> scriptOpts;
    QSet<QString> inputBindings;
};

class MpvConfigResolver {
public:
    static QString defaultSystemMpvDir();

    static MpvResolvedConfig resolve(MpvConfigMode mode,
                                     const QString &systemMpvDir,
                                     const QString &customFilePath,
                                     const MpvUiOverrides &overrides);

    static bool isProtectedEmbeddedDirective(const QString &key);
};

}
