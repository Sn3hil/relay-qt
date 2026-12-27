#pragma once

#include "core/Config.h"

#include <QList>
#include <QString>
#include <QVariantList>

namespace relay::core {

struct KeybindEntry {
    QString canonicalKey;
    QString displayKey;
    QString rawKey;
    QString sourceType; // "global", "player", "plugin"
    QString ownerId;
    QString ownerName;
    QString label;
    QString detail;
};

struct PluginKeybindInput {
    QString pluginId;
    QString pluginName;
    QString actionId;
    QString actionLabel;
    QString rawKey;
};

struct KeybindConflict {
    QString canonicalKey;
    QString displayKey;
    QString summary;
    QList<KeybindEntry> entries;
};

class KeybindConflictDetector {
public:
    static QList<KeybindEntry> collectBindings(const Config *config,
                                               const QList<PluginKeybindInput> &pluginBindings);

    static QList<KeybindConflict> detectConflicts(const QList<KeybindEntry> &bindings);

    static QList<KeybindConflict> conflictsForKey(const QList<KeybindEntry> &bindings,
                                                  const QString &canonicalKey,
                                                  const QString &excludeOwnerId = QString(),
                                                  const QString &excludeDetail = QString());

    static QVariantList conflictsToVariantList(const QList<KeybindConflict> &conflicts);
    static QVariantList bindingsToVariantList(const QList<KeybindEntry> &bindings);
};

}
