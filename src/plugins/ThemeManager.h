#pragma once

#include "core/Config.h"
#include "plugins/PluginTypes.h"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace relay::plugins {

/// Resolves active theme tokens (built-in Relay Noir + installed theme plugins)
/// and optional custom PlayerOsd QML override URL.
class ThemeManager final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString activeThemeId READ activeThemeId NOTIFY themeChanged)
    Q_PROPERTY(QVariantMap tokens READ tokens NOTIFY themeChanged)
    Q_PROPERTY(QString customOsdUrl READ customOsdUrl NOTIFY themeChanged)
    Q_PROPERTY(QVariantList availableThemes READ availableThemes NOTIFY availableThemesChanged)

public:
    explicit ThemeManager(relay::core::Config *config, QObject *parent = nullptr);

    static QVariantMap defaultNoirTokens();

    void setThemePlugins(const QList<PluginManifest> &themeManifests);

    QString activeThemeId() const { return activeThemeId_; }
    QVariantMap tokens() const { return resolvedTokens_; }
    QString customOsdUrl() const { return customOsdUrl_; }
    QVariantList availableThemes() const { return availableThemes_; }

    Q_INVOKABLE void selectTheme(const QString &themeId);

signals:
    void themeChanged();
    void availableThemesChanged();

private:
    void rebuildActiveTheme();

    relay::core::Config *config_ = nullptr;
    QList<PluginManifest> themePlugins_;
    QString activeThemeId_ = QStringLiteral("relay-noir");
    QVariantMap resolvedTokens_;
    QString customOsdUrl_;
    QVariantList availableThemes_;
};

} // namespace relay::plugins
