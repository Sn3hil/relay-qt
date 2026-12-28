#include "plugins/ThemeManager.h"

#include <QFileInfo>
#include <QUrl>

namespace relay::plugins {
namespace {

QVariantMap mergeTokens(const QVariantMap &overrides) {
    QVariantMap merged = ThemeManager::defaultNoirTokens();
    for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it) {
        merged.insert(it.key(), it.value());
    }
    return merged;
}

}

ThemeManager::ThemeManager(relay::core::Config *config, QObject *parent)
    : QObject(parent)
    , config_(config) {
    if (config_) {
        desiredThemeId_ = config_->themeId();
        connect(config_, &relay::core::Config::themeIdChanged, this, [this]() {
            if (desiredThemeId_ != config_->themeId()) {
                desiredThemeId_ = config_->themeId();
                rebuildActiveTheme();
            }
        });
    }
    resolvedTokens_ = defaultNoirTokens();
}

QVariantMap ThemeManager::defaultNoirTokens() {
    return {
        {QStringLiteral("bgCanvas"), QStringLiteral("#000000")},
        {QStringLiteral("surfaceDialog"), QStringLiteral("#141416")},
        {QStringLiteral("surfaceMenu"), QStringLiteral("#171719")},
        {QStringLiteral("surfaceElevated"), QStringLiteral("#202023")},
        {QStringLiteral("surfaceActiveRow"), QStringLiteral("#343438")},
        {QStringLiteral("surfaceBorder"), QStringLiteral("#3A3A40")},
        {QStringLiteral("surfaceDialogBorder"), QStringLiteral("#363639")},
        {QStringLiteral("surfaceBorderStrong"), QStringLiteral("#66666E")},
        {QStringLiteral("navPillBg"), QStringLiteral("#00000000")},
        {QStringLiteral("navActivePill"), QStringLiteral("#26FFFFFF")},
        {QStringLiteral("navActiveText"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("navInactiveText"), QStringLiteral("#D4D4DC")},
        {QStringLiteral("modalScrim"), QStringLiteral("#9E000000")},
        {QStringLiteral("primaryCtaBg"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("primaryCtaFg"), QStringLiteral("#000000")},
        {QStringLiteral("accent"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("textPrimary"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("textSecondary"), QStringLiteral("#D4D4DC")},
        {QStringLiteral("textMuted"), QStringLiteral("#ADADB5")},
        {QStringLiteral("textMutedAlt"), QStringLiteral("#BDBDC5")},
        {QStringLiteral("cardBorder"), QStringLiteral("#878787")},
        {QStringLiteral("cardSelectedBorder"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("osdBg"), QStringLiteral("#CC141416")},
        {QStringLiteral("osdText"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("osdAccent"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("dangerBg"), QStringLiteral("#2E1518")},
        {QStringLiteral("dangerBorder"), QStringLiteral("#7F2D35")},
        {QStringLiteral("warningBg"), QStringLiteral("#2C2210")},
        {QStringLiteral("warningBorder"), QStringLiteral("#8B6926")},
        {QStringLiteral("fontFamilyBody"), QStringLiteral("Manrope")},
        {QStringLiteral("radiusPoster"), 18},
        {QStringLiteral("radiusCard"), 20},
        {QStringLiteral("radiusDialog"), 20},
        {QStringLiteral("radiusOption"), 12},
        {QStringLiteral("radiusDropdown"), 10},
        {QStringLiteral("radiusPill"), 20},
    };
}

void ThemeManager::setThemePlugins(const QList<PluginManifest> &themeManifests) {
    themePlugins_ = themeManifests;

    availableThemes_.clear();
    availableThemes_.append(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("relay-noir")},
        {QStringLiteral("name"), QStringLiteral("Relay Noir")},
        {QStringLiteral("author"), QStringLiteral("Relay Built-in")},
        {QStringLiteral("version"), QStringLiteral("1.0.0")},
        {QStringLiteral("description"), QStringLiteral("Default pure OLED black + frosted glass theme.")},
        {QStringLiteral("isBuiltin"), true},
        {QStringLiteral("hasCustomOsd"), false},
        {QStringLiteral("previewBg"), QStringLiteral("#000000")},
        {QStringLiteral("previewSurface"), QStringLiteral("#141416")},
        {QStringLiteral("previewAccent"), QStringLiteral("#FFFFFF")},
    });

    for (const auto &m : themePlugins_) {
        const QVariantMap merged = mergeTokens(m.themeTokens);
        availableThemes_.append(QVariantMap{
            {QStringLiteral("id"), m.id},
            {QStringLiteral("name"), m.name},
            {QStringLiteral("author"), m.author},
            {QStringLiteral("version"), m.version},
            {QStringLiteral("description"), m.description},
            {QStringLiteral("isBuiltin"), m.isBuiltin},
            {QStringLiteral("hasCustomOsd"), !m.themeOsdQmlRelPath.isEmpty()},
            {QStringLiteral("previewBg"), merged.value(QStringLiteral("bgCanvas")).toString()},
            {QStringLiteral("previewSurface"), merged.value(QStringLiteral("surfaceDialog")).toString()},
            {QStringLiteral("previewAccent"), merged.value(QStringLiteral("accent")).toString()},
        });
    }

    emit availableThemesChanged();
    rebuildActiveTheme();
}

void ThemeManager::selectTheme(const QString &themeId) {
    if (themeId.isEmpty() || desiredThemeId_ == themeId) return;
    if (themeId != QLatin1String("relay-noir")) {
        bool exists = false;
        for (const auto &m : themePlugins_) {
            if (m.id == themeId) {
                exists = true;
                break;
            }
        }
        if (!exists) return;
    }
    desiredThemeId_ = themeId;
    if (config_) {
        config_->setThemeId(themeId);
    }
    rebuildActiveTheme();
}

void ThemeManager::rebuildActiveTheme() {
    resolvedTokens_ = defaultNoirTokens();
    customOsdUrl_.clear();
    activeThemeId_ = QStringLiteral("relay-noir");

    if (desiredThemeId_ != QLatin1String("relay-noir")) {
        for (const auto &m : themePlugins_) {
            if (m.id == desiredThemeId_) {
                activeThemeId_ = m.id;
                resolvedTokens_ = mergeTokens(m.themeTokens);
                if (!m.themeOsdQmlRelPath.isEmpty()) {
                    const QString abs = resolveContainedPath(m.rootDir, m.themeOsdQmlRelPath);
                    if (!abs.isEmpty() && QFileInfo(abs).isFile()) {
                        customOsdUrl_ = QUrl::fromLocalFile(abs).toString();
                    }
                }
                break;
            }
        }
    }

    emit themeChanged();
}

}
