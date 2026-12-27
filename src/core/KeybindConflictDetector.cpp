#include "core/KeybindConflictDetector.h"
#include "core/KeybindUtils.h"

#include <QHash>
#include <QSet>
#include <QVariantMap>

namespace relay::core {
namespace {

QString sourceTypeLabel(const QString &sourceType) {
    if (sourceType == QLatin1String("global")) return QStringLiteral("Global");
    if (sourceType == QLatin1String("player")) return QStringLiteral("Relay Player");
    if (sourceType == QLatin1String("plugin")) return QStringLiteral("Plugin");
    return sourceType;
}

}

QList<KeybindEntry> KeybindConflictDetector::collectBindings(
    const Config *config,
    const QList<PluginKeybindInput> &pluginBindings) {
    QList<KeybindEntry> out;

    // 1. Global app shortcuts active during playback (Ctrl++ / Ctrl+- / Ctrl+0)
    struct GlobalDef {
        const char *key;
        const char *label;
    };
    static const GlobalDef kGlobals[] = {
        {"Ctrl++", "Increase UI Scale"},
        {"Ctrl+=", "Increase UI Scale"},
        {"Ctrl+-", "Decrease UI Scale"},
        {"Ctrl+0", "Reset UI Scale"},
    };
    for (const auto &g : kGlobals) {
        const QString raw = QString::fromLatin1(g.key);
        const QString can = KeybindUtils::normalizeQtKey(raw);
        out.append(KeybindEntry{
            can,
            KeybindUtils::formatDisplayKey(can),
            raw,
            QStringLiteral("global"),
            QStringLiteral("relay.global"),
            QStringLiteral("Relay App"),
            QString::fromLatin1(g.label),
            raw,
        });
    }

    // 2. Rebindable built-in player shortcuts
    for (const auto &def : KeybindUtils::defaultPlayerShortcuts()) {
        const QString key = config ? config->playerKeybind(def.id)
                                   : KeybindUtils::normalizeQtKey(def.defaultKeybind);
        if (key.isEmpty()) continue;
        out.append(KeybindEntry{
            key,
            KeybindUtils::formatDisplayKey(key),
            key,
            QStringLiteral("player"),
            QStringLiteral("relay.player"),
            QStringLiteral("Relay Player"),
            def.label,
            def.id,
        });
    }

    // 3. Enabled Relay plugin shortcuts
    for (const auto &pb : pluginBindings) {
        const QString trimmed = pb.rawKey.trimmed();
        if (trimmed.isEmpty()) continue;
        const QString can = KeybindUtils::normalizeQtKey(trimmed);
        if (can.isEmpty()) continue;
        out.append(KeybindEntry{
            can,
            KeybindUtils::formatDisplayKey(can),
            trimmed,
            QStringLiteral("plugin"),
            pb.pluginId,
            pb.pluginName,
            pb.actionLabel,
            pb.actionId,
        });
    }

    return out;
}

QList<KeybindConflict> KeybindConflictDetector::detectConflicts(const QList<KeybindEntry> &bindings) {
    QHash<QString, QList<KeybindEntry>> byKey;
    QStringList keyOrder;
    for (const auto &b : bindings) {
        if (b.canonicalKey.isEmpty()) continue;
        if (!byKey.contains(b.canonicalKey)) {
            keyOrder.append(b.canonicalKey);
        }
        byKey[b.canonicalKey].append(b);
    }

    QList<KeybindConflict> conflicts;
    for (const QString &key : keyOrder) {
        const QList<KeybindEntry> &group = byKey.value(key);
        if (group.size() < 2) continue;

        // Avoid reporting identical entries twice.
        QSet<QString> uniqueRoles;
        QList<KeybindEntry> distinct;
        for (const auto &e : group) {
            const QString role = e.ownerId + QLatin1Char('|') + e.detail;
            if (!uniqueRoles.contains(role)) {
                uniqueRoles.insert(role);
                distinct.append(e);
            }
        }
        if (distinct.size() < 2) continue;

        QStringList parts;
        for (const auto &e : distinct) {
            parts.append(QStringLiteral("%1 (%2)").arg(e.ownerName, e.label));
        }

        const QString disp = distinct.first().displayKey;
        conflicts.append(KeybindConflict{
            key,
            disp,
            QStringLiteral("%1 is bound by %2").arg(disp, parts.join(QStringLiteral(" and "))),
            distinct,
        });
    }
    return conflicts;
}

QList<KeybindConflict> KeybindConflictDetector::conflictsForKey(const QList<KeybindEntry> &bindings,
                                                                const QString &canonicalKey,
                                                                const QString &excludeOwnerId,
                                                                const QString &excludeDetail) {
    if (canonicalKey.isEmpty()) return {};
    QList<KeybindEntry> matching;
    for (const auto &b : bindings) {
        if (b.canonicalKey != canonicalKey) continue;
        if (!excludeOwnerId.isEmpty() && b.ownerId == excludeOwnerId &&
            (excludeDetail.isEmpty() || b.detail == excludeDetail)) {
            continue;
        }
        matching.append(b);
    }
    if (matching.isEmpty()) return {};

    QStringList parts;
    for (const auto &e : matching) {
        parts.append(QStringLiteral("%1 (%2)").arg(e.ownerName, e.label));
    }
    const QString disp = KeybindUtils::formatDisplayKey(canonicalKey);
    return {
        KeybindConflict{
            canonicalKey,
            disp,
            QStringLiteral("Conflicts with %1").arg(parts.join(QStringLiteral(" and "))),
            matching,
        },
    };
}

QVariantList KeybindConflictDetector::conflictsToVariantList(const QList<KeybindConflict> &conflicts) {
    QVariantList out;
    for (const auto &c : conflicts) {
        QVariantList entryList;
        for (const auto &e : c.entries) {
            entryList.append(QVariantMap{
                {QStringLiteral("canonicalKey"), e.canonicalKey},
                {QStringLiteral("displayKey"), e.displayKey},
                {QStringLiteral("rawKey"), e.rawKey},
                {QStringLiteral("sourceType"), e.sourceType},
                {QStringLiteral("sourceLabel"), sourceTypeLabel(e.sourceType)},
                {QStringLiteral("ownerId"), e.ownerId},
                {QStringLiteral("ownerName"), e.ownerName},
                {QStringLiteral("label"), e.label},
                {QStringLiteral("detail"), e.detail},
            });
        }
        out.append(QVariantMap{
            {QStringLiteral("canonicalKey"), c.canonicalKey},
            {QStringLiteral("displayKey"), c.displayKey},
            {QStringLiteral("summary"), c.summary},
            {QStringLiteral("entries"), entryList},
        });
    }
    return out;
}

QVariantList KeybindConflictDetector::bindingsToVariantList(const QList<KeybindEntry> &bindings) {
    QVariantList out;
    for (const auto &e : bindings) {
        out.append(QVariantMap{
            {QStringLiteral("canonicalKey"), e.canonicalKey},
            {QStringLiteral("displayKey"), e.displayKey},
            {QStringLiteral("rawKey"), e.rawKey},
            {QStringLiteral("sourceType"), e.sourceType},
            {QStringLiteral("sourceLabel"), sourceTypeLabel(e.sourceType)},
            {QStringLiteral("ownerId"), e.ownerId},
            {QStringLiteral("ownerName"), e.ownerName},
            {QStringLiteral("label"), e.label},
            {QStringLiteral("detail"), e.detail},
        });
    }
    return out;
}

}
