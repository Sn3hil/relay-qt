#include "core/KeybindUtils.h"

#include <Qt>

namespace relay::core {
namespace {

bool isModifierOnlyKey(int qtKey) {
    switch (qtKey) {
    case Qt::Key_Shift:
    case Qt::Key_Control:
    case Qt::Key_Meta:
    case Qt::Key_Alt:
    case Qt::Key_AltGr:
    case Qt::Key_Super_L:
    case Qt::Key_Super_R:
    case Qt::Key_Hyper_L:
    case Qt::Key_Hyper_R:
    case Qt::Key_CapsLock:
    case Qt::Key_NumLock:
    case Qt::Key_ScrollLock:
    case 0:
        return true;
    default:
        return false;
    }
}

QString normalizeSpecialBase(const QString &raw, bool fromMpv, bool &outIsLetter, bool &outLetterWasUpper) {
    outIsLetter = false;
    outLetterWasUpper = false;

    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return {};

    if (trimmed.size() == 1 && trimmed.at(0).isLetter()) {
        const QChar ch = trimmed.at(0);
        if (ch.unicode() < 128) {
            outIsLetter = true;
            outLetterWasUpper = ch.isUpper();
            return QString(ch.toLower());
        }
    }

    const QString upper = trimmed.toUpper();
    if (upper == QLatin1String("SPACE") || trimmed == QLatin1String(" ")) return QStringLiteral("Space");
    if (upper == QLatin1String("ENTER") || upper == QLatin1String("RETURN")) return QStringLiteral("Enter");
    if (upper == QLatin1String("ESC") || upper == QLatin1String("ESCAPE")) return QStringLiteral("Esc");
    if (upper == QLatin1String("BS") || upper == QLatin1String("BACKSPACE")) return QStringLiteral("Backspace");
    if (upper == QLatin1String("TAB")) return QStringLiteral("Tab");
    if (upper == QLatin1String("BACKTAB")) return QStringLiteral("Backtab");
    if (upper == QLatin1String("DEL") || upper == QLatin1String("DELETE")) return QStringLiteral("Del");
    if (upper == QLatin1String("INS") || upper == QLatin1String("INSERT")) return QStringLiteral("Ins");
    if (upper == QLatin1String("HOME")) return QStringLiteral("Home");
    if (upper == QLatin1String("END")) return QStringLiteral("End");
    if (upper == QLatin1String("PGUP") || upper == QLatin1String("PAGEUP") || upper == QLatin1String("PG_UP")) {
        return QStringLiteral("PgUp");
    }
    if (upper == QLatin1String("PGDWN") || upper == QLatin1String("PAGEDOWN") || upper == QLatin1String("PG_DOWN")) {
        return QStringLiteral("PgDown");
    }
    if (upper == QLatin1String("LEFT")) return QStringLiteral("Left");
    if (upper == QLatin1String("RIGHT")) return QStringLiteral("Right");
    if (upper == QLatin1String("UP")) return QStringLiteral("Up");
    if (upper == QLatin1String("DOWN")) return QStringLiteral("Down");
    if (upper == QLatin1String("PLUS")) return QStringLiteral("+");
    if (upper == QLatin1String("MINUS")) return QStringLiteral("-");
    if (upper == QLatin1String("SHARP")) return QStringLiteral("#");
    if (upper == QLatin1String("KP_ADD") || upper == QLatin1String("NUM++")) return QStringLiteral("KP_Add");
    if (upper == QLatin1String("KP_SUBTRACT") || upper == QLatin1String("NUM+-")) return QStringLiteral("KP_Subtract");
    if (upper == QLatin1String("KP_MULTIPLY") || upper == QLatin1String("NUM+*")) return QStringLiteral("KP_Multiply");
    if (upper == QLatin1String("KP_DIVIDE") || upper == QLatin1String("NUM+/")) return QStringLiteral("KP_Divide");
    if (upper == QLatin1String("KP_ENTER") || upper == QLatin1String("NUM+ENTER")) return QStringLiteral("KP_Enter");
    if (upper == QLatin1String("KP_DEC") || upper == QLatin1String("KP_DECIMAL")) return QStringLiteral("KP_Dec");
    if (upper == QLatin1String("KP_DEL")) return QStringLiteral("KP_Del");
    if (upper == QLatin1String("KP_INS")) return QStringLiteral("KP_Ins");
    if (upper == QLatin1String("KP_HOME")) return QStringLiteral("KP_Home");
    if (upper == QLatin1String("KP_END")) return QStringLiteral("KP_End");
    if (upper == QLatin1String("KP_PGUP")) return QStringLiteral("KP_PgUp");
    if (upper == QLatin1String("KP_PGDWN")) return QStringLiteral("KP_PgDown");
    if (upper == QLatin1String("KP_UP")) return QStringLiteral("KP_Up");
    if (upper == QLatin1String("KP_DOWN")) return QStringLiteral("KP_Down");
    if (upper == QLatin1String("KP_LEFT")) return QStringLiteral("KP_Left");
    if (upper == QLatin1String("KP_RIGHT")) return QStringLiteral("KP_Right");
    if (upper.startsWith(QLatin1String("KP_")) && upper.size() == 4 && upper.at(3).isDigit()) {
        return QStringLiteral("KP_") + upper.at(3);
    }
    if (upper.startsWith(QLatin1String("MBTN_"))) {
        if (upper == QLatin1String("MBTN_LEFT")) return QStringLiteral("MBTN_Left");
        if (upper == QLatin1String("MBTN_RIGHT")) return QStringLiteral("MBTN_Right");
        if (upper == QLatin1String("MBTN_MID")) return QStringLiteral("MBTN_Mid");
        return upper;
    }
    if (upper.startsWith(QLatin1Char('F')) && upper.size() <= 3) {
        bool ok = false;
        const int fNum = upper.mid(1).toInt(&ok);
        if (ok && fNum >= 1 && fNum <= 24) {
            return QStringLiteral("F%1").arg(fNum);
        }
    }
    if (upper == QLatin1String("ANY_UNICODE")) return QStringLiteral("ANY_UNICODE");

    Q_UNUSED(fromMpv);
    return trimmed;
}

QString normalizeKeyImpl(const QString &raw, bool fromMpv) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return {};

    // Handle standalone "+" or modifier+"+" cleanly.
    QStringList parts;
    QString current;
    for (int i = 0; i < trimmed.size(); ++i) {
        const QChar c = trimmed.at(i);
        if (c == QLatin1Char('+') && !current.isEmpty()) {
            parts.append(current);
            current.clear();
        } else {
            current.append(c);
        }
    }
    if (!current.isEmpty()) {
        parts.append(current);
    } else if (trimmed.endsWith(QLatin1Char('+'))) {
        parts.append(QStringLiteral("+"));
    }
    if (parts.isEmpty()) return {};

    bool hasCtrl = false;
    bool hasAlt = false;
    bool hasShift = false;
    bool hasMeta = false;
    QString baseToken;

    for (int i = 0; i < parts.size(); ++i) {
        const QString &p = parts.at(i);
        const QString up = p.trimmed().toUpper();
        const bool isLast = (i == parts.size() - 1);
        if (!isLast) {
            if (up == QLatin1String("CTRL") || up == QLatin1String("CONTROL")) {
                hasCtrl = true;
                continue;
            }
            if (up == QLatin1String("ALT") || up == QLatin1String("OPTION")) {
                hasAlt = true;
                continue;
            }
            if (up == QLatin1String("SHIFT")) {
                hasShift = true;
                continue;
            }
            if (up == QLatin1String("META") || up == QLatin1String("SUPER") || up == QLatin1String("WIN")) {
                hasMeta = true;
                continue;
            }
            if (up == QLatin1String("NUM") && !fromMpv) {
                // QKeySequence encodes keypad keys as "Num+*" / "Num++" / "Num+-".
                baseToken = QStringLiteral("Num+") + parts.mid(i + 1).join(QLatin1Char('+'));
                break;
            }
        }
        baseToken = p;
        break;
    }

    if (baseToken.startsWith(QLatin1String("Num+"), Qt::CaseInsensitive)) {
        const QString kpTail = baseToken.mid(4);
        if (kpTail == QLatin1String("+")) baseToken = QStringLiteral("KP_ADD");
        else if (kpTail == QLatin1String("-")) baseToken = QStringLiteral("KP_SUBTRACT");
        else if (kpTail == QLatin1String("*")) baseToken = QStringLiteral("KP_MULTIPLY");
        else if (kpTail == QLatin1String("/")) baseToken = QStringLiteral("KP_DIVIDE");
        else if (kpTail.compare(QLatin1String("Enter"), Qt::CaseInsensitive) == 0 ||
                 kpTail.compare(QLatin1String("Return"), Qt::CaseInsensitive) == 0) {
            baseToken = QStringLiteral("KP_ENTER");
        } else if (kpTail == QLatin1String(".")) {
            baseToken = QStringLiteral("KP_DEC");
        } else if (kpTail.size() == 1 && kpTail.at(0).isDigit()) {
            baseToken = QStringLiteral("KP_") + kpTail;
        }
    }

    bool isLetter = false;
    bool letterWasUpper = false;
    QString base = normalizeSpecialBase(baseToken, fromMpv, isLetter, letterWasUpper);
    if (base.isEmpty()) return {};

    if (base == QLatin1String("Backtab")) {
        hasShift = true;
        base = QStringLiteral("Tab");
    }

    // In mpv syntax, uppercase ASCII letter implies Shift unless already prefixed with Shift+.
    if (fromMpv && isLetter && letterWasUpper) {
        hasShift = true;
    }

    QStringList out;
    if (hasCtrl) out << QStringLiteral("Ctrl");
    if (hasAlt) out << QStringLiteral("Alt");
    if (hasShift) out << QStringLiteral("Shift");
    if (hasMeta) out << QStringLiteral("Meta");
    out << base;
    return out.join(QLatin1Char('+'));
}

QString punctuationForQtKey(int qtKey, bool hasShift) {
    switch (qtKey) {
    case Qt::Key_Plus:        return QStringLiteral("+");
    case Qt::Key_Minus:       return QStringLiteral("-");
    case Qt::Key_Underscore:  return QStringLiteral("_");
    case Qt::Key_Equal:       return QStringLiteral("=");
    case Qt::Key_BracketLeft: return hasShift ? QStringLiteral("{") : QStringLiteral("[");
    case Qt::Key_BraceLeft:   return QStringLiteral("{");
    case Qt::Key_BracketRight:return hasShift ? QStringLiteral("}") : QStringLiteral("]");
    case Qt::Key_BraceRight:  return QStringLiteral("}");
    case Qt::Key_Backslash:   return hasShift ? QStringLiteral("|") : QStringLiteral("\\");
    case Qt::Key_Bar:         return QStringLiteral("|");
    case Qt::Key_Semicolon:   return hasShift ? QStringLiteral(":") : QStringLiteral(";");
    case Qt::Key_Colon:       return QStringLiteral(":");
    case Qt::Key_Apostrophe:  return hasShift ? QStringLiteral("\"") : QStringLiteral("'");
    case Qt::Key_QuoteDbl:    return QStringLiteral("\"");
    case Qt::Key_Comma:       return hasShift ? QStringLiteral("<") : QStringLiteral(",");
    case Qt::Key_Less:        return QStringLiteral("<");
    case Qt::Key_Period:      return hasShift ? QStringLiteral(">") : QStringLiteral(".");
    case Qt::Key_Greater:     return QStringLiteral(">");
    case Qt::Key_Slash:       return hasShift ? QStringLiteral("?") : QStringLiteral("/");
    case Qt::Key_Question:    return QStringLiteral("?");
    case Qt::Key_QuoteLeft:   return hasShift ? QStringLiteral("~") : QStringLiteral("`");
    case Qt::Key_AsciiTilde:  return QStringLiteral("~");
    case Qt::Key_Exclam:      return QStringLiteral("!");
    case Qt::Key_At:          return QStringLiteral("@");
    case Qt::Key_NumberSign:  return QStringLiteral("#");
    case Qt::Key_Dollar:      return QStringLiteral("$");
    case Qt::Key_Percent:     return QStringLiteral("%");
    case Qt::Key_AsciiCircum: return QStringLiteral("^");
    case Qt::Key_Ampersand:   return QStringLiteral("&");
    case Qt::Key_Asterisk:    return QStringLiteral("*");
    case Qt::Key_ParenLeft:   return QStringLiteral("(");
    case Qt::Key_ParenRight:  return QStringLiteral(")");
    default:                  return {};
    }
}

}

const QList<PlayerShortcutDef> &KeybindUtils::defaultPlayerShortcuts() {
    static const QList<PlayerShortcutDef> kDefs = {
        {QStringLiteral("play_pause"), QStringLiteral("Play / Pause"),
         QStringLiteral("Toggle playback pause state"), QStringLiteral("Space")},
        {QStringLiteral("play_pause_alt"), QStringLiteral("Play / Pause (Alt)"),
         QStringLiteral("Secondary toggle pause shortcut"), QStringLiteral("K")},
        {QStringLiteral("seek_back_short"), QStringLiteral("Seek Back 5s"),
         QStringLiteral("Jump backward 5 seconds"), QStringLiteral("Left")},
        {QStringLiteral("seek_fwd_short"), QStringLiteral("Seek Forward 5s"),
         QStringLiteral("Jump forward 5 seconds"), QStringLiteral("Right")},
        {QStringLiteral("seek_back_med"), QStringLiteral("Seek Back 10s"),
         QStringLiteral("Jump backward 10 seconds"), QStringLiteral("J")},
        {QStringLiteral("seek_fwd_med"), QStringLiteral("Seek Forward 10s"),
         QStringLiteral("Jump forward 10 seconds"), QStringLiteral("L")},
        {QStringLiteral("seek_back_long"), QStringLiteral("Seek Back 30s"),
         QStringLiteral("Jump backward 30 seconds"), QStringLiteral("Shift+Left")},
        {QStringLiteral("seek_fwd_long"), QStringLiteral("Seek Forward 30s"),
         QStringLiteral("Jump forward 30 seconds"), QStringLiteral("Shift+Right")},
        {QStringLiteral("volume_up"), QStringLiteral("Volume Up"),
         QStringLiteral("Increase volume by 5%"), QStringLiteral("Up")},
        {QStringLiteral("volume_down"), QStringLiteral("Volume Down"),
         QStringLiteral("Decrease volume by 5%"), QStringLiteral("Down")},
        {QStringLiteral("mute"), QStringLiteral("Mute Audio"),
         QStringLiteral("Toggle audio mute"), QStringLiteral("M")},
        {QStringLiteral("fullscreen"), QStringLiteral("Toggle Fullscreen"),
         QStringLiteral("Enter or exit fullscreen playback"), QStringLiteral("F")},
        {QStringLiteral("subtitles"), QStringLiteral("Toggle Subtitles"),
         QStringLiteral("Show or hide active subtitle track"), QStringLiteral("S")},
        {QStringLiteral("next_episode"), QStringLiteral("Next Episode"),
         QStringLiteral("Start the next episode when ready"), QStringLiteral("N")},
    };
    return kDefs;
}

QString KeybindUtils::normalizeQtKey(const QString &qtKeyStr) {
    return normalizeKeyImpl(qtKeyStr, false);
}

QString KeybindUtils::normalizeMpvKey(const QString &mpvKeyStr) {
    return normalizeKeyImpl(mpvKeyStr, true);
}

QString KeybindUtils::formatDisplayKey(const QString &keyStr) {
    const QString canonical = normalizeMpvKey(keyStr);
    if (canonical.isEmpty()) return {};

    QStringList parts = canonical.split(QLatin1Char('+'));
    if (parts.isEmpty()) return canonical;

    QString &base = parts.last();
    if (base.size() == 1 && base.at(0).isLetter()) {
        base = base.toUpper();
    } else if (base == QLatin1String("KP_Add")) {
        base = QStringLiteral("KP +");
    } else if (base == QLatin1String("KP_Subtract")) {
        base = QStringLiteral("KP -");
    } else if (base == QLatin1String("KP_Multiply")) {
        base = QStringLiteral("KP *");
    } else if (base == QLatin1String("KP_Divide")) {
        base = QStringLiteral("KP /");
    } else if (base == QLatin1String("KP_Enter")) {
        base = QStringLiteral("KP Enter");
    } else if (base == QLatin1String("MBTN_Right")) {
        base = QStringLiteral("Right Click");
    } else if (base == QLatin1String("MBTN_Left")) {
        base = QStringLiteral("Left Click");
    } else if (base == QLatin1String("MBTN_Mid")) {
        base = QStringLiteral("Middle Click");
    }
    return parts.join(QLatin1Char('+'));
}

QString KeybindUtils::qtEventToMpvKey(int qtKey, int qtModifiers, const QString &text) {
    if (isModifierOnlyKey(qtKey)) return {};

#ifdef Q_OS_MACOS
    const bool hasCtrl = (qtModifiers & (Qt::ControlModifier | Qt::MetaModifier)) != 0;
#else
    const bool hasCtrl = (qtModifiers & Qt::ControlModifier) != 0;
#endif
    const bool hasAlt = (qtModifiers & Qt::AltModifier) != 0;
    const bool hasShift = (qtModifiers & Qt::ShiftModifier) != 0;
    const bool isKeypad = (qtModifiers & Qt::KeypadModifier) != 0;

    if (isKeypad) {
        QString kpKey;
        switch (qtKey) {
        case Qt::Key_Plus:     kpKey = QStringLiteral("KP_ADD"); break;
        case Qt::Key_Minus:    kpKey = QStringLiteral("KP_SUBTRACT"); break;
        case Qt::Key_Asterisk: kpKey = QStringLiteral("KP_MULTIPLY"); break;
        case Qt::Key_Slash:    kpKey = QStringLiteral("KP_DIVIDE"); break;
        case Qt::Key_Enter:
        case Qt::Key_Return:   kpKey = QStringLiteral("KP_ENTER"); break;
        case Qt::Key_Period:
        case Qt::Key_Comma:    kpKey = QStringLiteral("KP_DEC"); break;
        case Qt::Key_Delete:   kpKey = QStringLiteral("KP_DEL"); break;
        case Qt::Key_Insert:   kpKey = QStringLiteral("KP_INS"); break;
#ifndef Q_OS_MACOS
        case Qt::Key_Home:     kpKey = QStringLiteral("KP_HOME"); break;
        case Qt::Key_End:      kpKey = QStringLiteral("KP_END"); break;
        case Qt::Key_PageUp:   kpKey = QStringLiteral("KP_PGUP"); break;
        case Qt::Key_PageDown: kpKey = QStringLiteral("KP_PGDWN"); break;
        case Qt::Key_Up:       kpKey = QStringLiteral("KP_UP"); break;
        case Qt::Key_Down:     kpKey = QStringLiteral("KP_DOWN"); break;
        case Qt::Key_Left:     kpKey = QStringLiteral("KP_LEFT"); break;
        case Qt::Key_Right:    kpKey = QStringLiteral("KP_RIGHT"); break;
#endif
        default:
            if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) {
                kpKey = QStringLiteral("KP_%1").arg(qtKey - Qt::Key_0);
            }
            break;
        }
        if (!kpKey.isEmpty()) {
            QStringList parts;
            if (hasCtrl) parts << QStringLiteral("Ctrl");
            if (hasAlt) parts << QStringLiteral("Alt");
            if (hasShift) parts << QStringLiteral("Shift");
            parts << kpKey;
            return parts.join(QLatin1Char('+'));
        }
    }

    QString keyName;
    bool isSpecialKey = true;
    switch (qtKey) {
    case Qt::Key_Space:     keyName = QStringLiteral("SPACE"); break;
    case Qt::Key_Return:
    case Qt::Key_Enter:     keyName = QStringLiteral("ENTER"); break;
    case Qt::Key_Backspace: keyName = QStringLiteral("BS"); break;
    case Qt::Key_Tab:       keyName = QStringLiteral("TAB"); break;
    case Qt::Key_Backtab:
        keyName = QStringLiteral("TAB");
        // Backtab inherently carries Shift semantics even if ShiftModifier is stripped on some platforms.
        return QStringLiteral("%1%2Shift+TAB")
            .arg(hasCtrl ? QStringLiteral("Ctrl+") : QString(),
                 hasAlt ? QStringLiteral("Alt+") : QString());
    case Qt::Key_Escape:    keyName = QStringLiteral("ESC"); break;
    case Qt::Key_Delete:    keyName = QStringLiteral("DEL"); break;
    case Qt::Key_Insert:    keyName = QStringLiteral("INS"); break;
    case Qt::Key_Home:      keyName = QStringLiteral("HOME"); break;
    case Qt::Key_End:       keyName = QStringLiteral("END"); break;
    case Qt::Key_PageUp:    keyName = QStringLiteral("PGUP"); break;
    case Qt::Key_PageDown:  keyName = QStringLiteral("PGDWN"); break;
    case Qt::Key_Left:      keyName = QStringLiteral("LEFT"); break;
    case Qt::Key_Right:     keyName = QStringLiteral("RIGHT"); break;
    case Qt::Key_Up:        keyName = QStringLiteral("UP"); break;
    case Qt::Key_Down:      keyName = QStringLiteral("DOWN"); break;
    default:
        isSpecialKey = false;
        if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F24) {
            isSpecialKey = true;
            keyName = QStringLiteral("F%1").arg(qtKey - Qt::Key_F1 + 1);
        } else if (!text.isEmpty() && text.at(0).isPrint()) {
            const QChar ch = text.at(0);
            if (hasCtrl || hasAlt) {
                keyName = ch.isLetter() ? (hasShift ? ch.toUpper() : ch.toLower()) : QString(ch);
            } else {
                return text;
            }
        } else if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
            const QChar base(static_cast<ushort>('a' + (qtKey - Qt::Key_A)));
            keyName = hasShift ? base.toUpper() : base;
        } else if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9) {
            keyName = QString::number(qtKey - Qt::Key_0);
        } else {
            keyName = punctuationForQtKey(qtKey, hasShift);
        }
        break;
    }

    if (keyName.isEmpty()) return {};

    QStringList parts;
    if (hasCtrl) parts << QStringLiteral("Ctrl");
    if (hasAlt) parts << QStringLiteral("Alt");
    if (hasShift && isSpecialKey) {
        parts << QStringLiteral("Shift");
    }
    parts << keyName;
    return parts.join(QLatin1Char('+'));
}

QString KeybindUtils::qtEventToCanonical(int qtKey, int qtModifiers, const QString &text) {
    const QString mpv = qtEventToMpvKey(qtKey, qtModifiers, text);
    if (!mpv.isEmpty()) {
        return normalizeMpvKey(mpv);
    }
    return qtKeyComboToCanonical(qtKey, qtModifiers);
}

QString KeybindUtils::qtKeyComboToCanonical(int qtKey, int qtModifiers) {
    if (isModifierOnlyKey(qtKey)) return {};

#ifdef Q_OS_MACOS
    const bool hasCtrl = (qtModifiers & (Qt::ControlModifier | Qt::MetaModifier)) != 0;
#else
    const bool hasCtrl = (qtModifiers & Qt::ControlModifier) != 0;
#endif
    const bool hasAlt = (qtModifiers & Qt::AltModifier) != 0;
    const bool hasShift = (qtModifiers & Qt::ShiftModifier) != 0;

    QString mpvText;
    if (!hasCtrl && !hasAlt && !hasShift && qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
        mpvText = QString(QChar(static_cast<ushort>('a' + (qtKey - Qt::Key_A))));
    } else if (!hasCtrl && !hasAlt && hasShift && qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z) {
        mpvText = QString(QChar(static_cast<ushort>('A' + (qtKey - Qt::Key_A))));
    }
    return normalizeMpvKey(qtEventToMpvKey(qtKey, qtModifiers, mpvText));
}

}
