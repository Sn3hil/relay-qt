#include "plugins/PluginTypes.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace relay::plugins {
namespace {

QString canonicalizePath(const QString &absPath) {
    QString current = QDir::cleanPath(absPath);
    QStringList missingParts;
    while (!current.isEmpty()) {
        const QFileInfo info(current);
        if (info.exists()) {
            QString resolved = info.canonicalFilePath();
            if (resolved.isEmpty()) {
                resolved = current;
            }
            for (int i = missingParts.size() - 1; i >= 0; --i) {
                resolved = QDir(resolved).filePath(missingParts.at(i));
            }
            return QDir::cleanPath(resolved);
        }
        if (info.isSymLink()) {
            // Broken symlink: avoid resolving or writing through a dangling link.
            return {};
        }
        const QString parent = QDir::cleanPath(info.path());
        const QString leaf = info.fileName();
        if (parent == current || leaf.isEmpty()) {
            break;
        }
        missingParts.append(leaf);
        current = parent;
    }
    return QDir::cleanPath(absPath);
}

}

QString resolveContainedPath(const QString &rootDir, const QString &relativePath) {
    if (rootDir.isEmpty() || relativePath.isEmpty()) return {};
    if (QFileInfo(relativePath).isAbsolute()) return {};
    return resolveContainedAbsoluteOrRelativePath(rootDir, relativePath, false);
}

QString resolveContainedAbsoluteOrRelativePath(const QString &rootDir,
                                               const QString &candidatePath,
                                               bool allowRootSelf) {
    if (rootDir.isEmpty() || candidatePath.isEmpty()) return {};

    const QDir root(rootDir);
    const QString base = canonicalizePath(root.absolutePath());
    if (base.isEmpty()) return {};

    const QFileInfo candInfo(candidatePath);
    const QString joined = candInfo.isAbsolute()
        ? QDir::cleanPath(candidatePath)
        : QDir::cleanPath(root.filePath(candidatePath));
    const QString targetPath = canonicalizePath(joined);
    if (targetPath.isEmpty()) return {};

    if (targetPath == base) return allowRootSelf ? targetPath : QString();
    const QString prefix = base.endsWith(QLatin1Char('/')) ? base : (base + QLatin1Char('/'));
    if (targetPath.startsWith(prefix)) {
        return targetPath;
    }
    return {};
}

bool isValidPluginId(const QString &id) {
    static const QRegularExpression kIdRe(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$"));
    if (!kIdRe.match(id).hasMatch()) return false;
    if (id.contains(QStringLiteral(".."))) return false;
    return true;
}

bool parsePluginManifest(const QString &pluginDir,
                         bool isBuiltin,
                         PluginManifest *outManifest,
                         QString *errorOut) {
    const QString manifestPath = QDir(pluginDir).filePath(QStringLiteral("manifest.json"));
    QFile file(manifestPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open %1: %2").arg(manifestPath, file.errorString());
        return false;
    }

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid JSON in %1: %2").arg(manifestPath, parseErr.errorString());
        return false;
    }

    const QJsonObject obj = doc.object();
    PluginManifest m;
    m.id = obj.value(QStringLiteral("id")).toString().trimmed();
    m.name = obj.value(QStringLiteral("name")).toString().trimmed();
    m.version = obj.value(QStringLiteral("version")).toString(QStringLiteral("1.0.0")).trimmed();
    m.type = obj.value(QStringLiteral("type")).toString(QStringLiteral("extension")).trimmed();
    m.author = obj.value(QStringLiteral("author")).toString().trimmed();
    m.description = obj.value(QStringLiteral("description")).toString().trimmed();
    m.defaultEnabled = obj.value(QStringLiteral("defaultEnabled")).toBool(false);
    m.isBuiltin = isBuiltin;
    m.rootDir = QFileInfo(pluginDir).absoluteFilePath();

    if (m.id.isEmpty() || m.name.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Manifest missing required 'id' or 'name' in %1").arg(manifestPath);
        return false;
    }
    if (!isValidPluginId(m.id)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid plugin id '%1' in %2").arg(m.id, manifestPath);
        return false;
    }
    if (m.type != QLatin1String("theme") && m.type != QLatin1String("extension") &&
        m.type != QLatin1String("sidecar")) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported plugin type '%1' in %2").arg(m.type, manifestPath);
        return false;
    }

    const QJsonArray permArr = obj.value(QStringLiteral("permissions")).toArray();
    for (const QJsonValue &pv : permArr) {
        if (pv.isString()) m.permissions.insert(pv.toString().trimmed());
    }

    const QJsonArray schemaArr = obj.value(QStringLiteral("settingsSchema")).toArray();
    for (const QJsonValue &sv : schemaArr) {
        if (sv.isObject()) m.settingsSchema.append(sv.toObject().toVariantMap());
    }

    m.settingsQmlRelPath = obj.value(QStringLiteral("settingsQml")).toString().trimmed();
    if (!m.settingsQmlRelPath.isEmpty() &&
        resolveContainedPath(m.rootDir, m.settingsQmlRelPath).isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unsafe settingsQml path in %1").arg(manifestPath);
        return false;
    }

    m.entryQmlRelPath = obj.value(QStringLiteral("entryQml")).toString().trimmed();
    if (!m.entryQmlRelPath.isEmpty() &&
        resolveContainedPath(m.rootDir, m.entryQmlRelPath).isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unsafe entryQml path in %1").arg(manifestPath);
        return false;
    }

    const QJsonArray actArr = obj.value(QStringLiteral("actions")).toArray();
    for (const QJsonValue &av : actArr) {
        if (!av.isObject()) continue;
        const QJsonObject ao = av.toObject();
        PluginActionDef a;
        a.id = ao.value(QStringLiteral("id")).toString().trimmed();
        a.label = ao.value(QStringLiteral("label")).toString().trimmed();
        a.settingKey = ao.value(QStringLiteral("settingKey")).toString().trimmed();
        a.defaultKeybind = ao.value(QStringLiteral("defaultKeybind")).toString().trimmed();
        if (!a.id.isEmpty()) m.actions.append(a);
    }

    const QJsonObject uiObj = obj.value(QStringLiteral("ui")).toObject();
    if (uiObj.contains(QStringLiteral("playerSidebar"))) {
        const QJsonObject sb = uiObj.value(QStringLiteral("playerSidebar")).toObject();
        const QString rel = sb.value(QStringLiteral("qml")).toString().trimmed();
        if (!rel.isEmpty()) {
            if (resolveContainedPath(m.rootDir, rel).isEmpty()) {
                if (errorOut) *errorOut = QStringLiteral("Unsafe playerSidebar path in %1").arg(manifestPath);
                return false;
            }
            m.playerSidebar.present = true;
            m.playerSidebar.title = sb.value(QStringLiteral("title")).toString(m.name);
            m.playerSidebar.qmlRelPath = rel;
            m.playerSidebar.width = qBound(240, sb.value(QStringLiteral("width")).toInt(360), 640);
        }
    }

    if (uiObj.contains(QStringLiteral("osdOverlay"))) {
        const QJsonObject ov = uiObj.value(QStringLiteral("osdOverlay")).toObject();
        const QString rel = ov.value(QStringLiteral("qml")).toString().trimmed();
        if (!rel.isEmpty()) {
            if (resolveContainedPath(m.rootDir, rel).isEmpty()) {
                if (errorOut) *errorOut = QStringLiteral("Unsafe osdOverlay path in %1").arg(manifestPath);
                return false;
            }
            m.osdOverlay.present = true;
            m.osdOverlay.qmlRelPath = rel;
            m.osdOverlay.slot = ov.value(QStringLiteral("slot")).toString(QStringLiteral("topRight"));
        }
    }

    const QJsonObject themeObj = obj.value(QStringLiteral("theme")).toObject();
    if (!themeObj.isEmpty()) {
        m.themeTokens = themeObj.value(QStringLiteral("tokens")).toObject().toVariantMap();
        m.themeOsdQmlRelPath = themeObj.value(QStringLiteral("osdQml")).toString().trimmed();
        if (!m.themeOsdQmlRelPath.isEmpty() &&
            resolveContainedPath(m.rootDir, m.themeOsdQmlRelPath).isEmpty()) {
            if (errorOut) *errorOut = QStringLiteral("Unsafe theme.osdQml path in %1").arg(manifestPath);
            return false;
        }
    }

    const QJsonObject sidecarObj = obj.value(QStringLiteral("sidecar")).toObject();
    if (!sidecarObj.isEmpty()) {
        m.sidecarCommand = sidecarObj.value(QStringLiteral("command")).toString().trimmed();
        for (const QJsonValue &av : sidecarObj.value(QStringLiteral("args")).toArray()) {
            if (av.isString()) m.sidecarArgs.append(av.toString());
        }
    }

    *outManifest = std::move(m);
    return true;
}

}
