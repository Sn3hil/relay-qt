#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace relay::core {

struct PlayerShortcutDef {
    QString id;
    QString label;
    QString description;
    QString defaultKeybind;
};

class KeybindUtils {
public:
    /// Returns all built-in rebindable player shortcut definitions in display order.
    static const QList<PlayerShortcutDef> &defaultPlayerShortcuts();

    /// Normalizes a Qt portable key string (e.g. "Ctrl+Shift+U", "Return", "S")
    /// into a canonical key token (e.g. "Ctrl+Shift+u", "Enter", "s").
    static QString normalizeQtKey(const QString &qtKeyStr);

    /// Normalizes an mpv key name (e.g. "Ctrl+U", "CTRL+KP_ADD", "ENTER", "S")
    /// into the exact same canonical key token.
    static QString normalizeMpvKey(const QString &mpvKeyStr);

    /// Formats a canonical (or raw Qt/mpv) key into a clean user-facing label.
    static QString formatDisplayKey(const QString &keyStr);

    /// Converts a Qt key event (key, modifiers, text) to an mpv keypress command token.
    static QString qtEventToMpvKey(int qtKey, int qtModifiers, const QString &text = QString());

    /// Converts a Qt key event directly into the canonical key token.
    static QString qtEventToCanonical(int qtKey, int qtModifiers, const QString &text = QString());

    /// Normalizes Qt key+modifiers (matching QKeySequence::PortableText rules without QtGui)
    /// into a canonical string.
    static QString qtKeyComboToCanonical(int qtKey, int qtModifiers);
};

}
