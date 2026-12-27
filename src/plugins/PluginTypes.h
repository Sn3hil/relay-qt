#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace relay::plugins {

struct PluginActionDef {
    QString id;
    QString label;
    QString settingKey;
    QString defaultKeybind;
};

struct PluginSidebarDef {
    bool present = false;
    QString title;
    QString qmlRelPath;
    int width = 360;
};

struct PluginOsdOverlayDef {
    bool present = false;
    QString qmlRelPath;
    QString slot = QStringLiteral("topRight");
};

struct PluginManifest {
    QString id;
    QString name;
    QString version;
    QString type = QStringLiteral("extension");
    QString author;
    QString description;
    bool defaultEnabled = false;
    bool isBuiltin = false;
    QString rootDir;

    QSet<QString> permissions;
    QVariantList settingsSchema;
    QString settingsQmlRelPath;
    QString entryQmlRelPath;

    QList<PluginActionDef> actions;
    PluginSidebarDef playerSidebar;
    PluginOsdOverlayDef osdOverlay;

    QVariantMap themeTokens;
    QString themeOsdQmlRelPath;

    QString sidecarCommand;
    QStringList sidecarArgs;
};

/// Resolves relativePath strictly inside rootDir (blocks .. traversal and absolute paths).
QString resolveContainedPath(const QString &rootDir, const QString &relativePath);

/// Resolves an existing or new relative or absolute candidate path strictly inside rootDir.
QString resolveContainedAbsoluteOrRelativePath(const QString &rootDir,
                                               const QString &candidatePath,
                                               bool allowRootSelf = false);

bool parsePluginManifest(const QString &pluginDir,
                         bool isBuiltin,
                         PluginManifest *outManifest,
                         QString *errorOut);

}
