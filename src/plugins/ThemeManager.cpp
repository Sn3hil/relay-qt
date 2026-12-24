#include "plugins/ThemeManager.h"

#include <QFileInfo>
#include <QUrl>

namespace relay::plugins {

ThemeManager::ThemeManager(relay::core::Config *config, QObject *parent)
    : QObject(parent)
    , config_(config) {
    if (config_) {
        activeThemeId_ = config_->themeId();
        connect(config_, &relay::core::Config::themeIdChanged, this, [this]() {
            if (activeThemeId_ != config_->themeId()) {
                activeThemeId_ = config_->themeId();
                rebuildActiveTheme();
            }
        });
    }
    setThemePlugins({});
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
        {QStringLiteral("navPillBg"), QStringLiteral("#D8E2E2E6")},
        {QStringLiteral("navActivePill"), QStringLiteral("#030303")},
        {QStringLiteral("navActiveText"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("navInactiveText"), QStringLiteral("#030303")},
        {QStringLiteral("modalScrim"), QStringLiteral("#0000009E")},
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
        {QStringLiteral("osdBorder"), QStringLiteral("#363639")},
        {QStringLiteral("osdText"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("osdAccent"), QStringLiteral("#FFFFFF")},
        {QStringLiteral("dangerBg"), QStringLiteral("#2E1518")},
        {QStringLiteral("dangerBorder"), QStringLiteral("#7F2D35")},
        {QStringLiteral("warningBg"), QStringLiteral("#2C2210")},
        {QStringLiteral("warningBorder"), QStringLiteral("#8B6926")},
        {QStringLiteral("fontFamilyBody"), QStringLiteral("Manrope")},
        {QStringLiteral("fontFamilyHeading"), QStringLiteral("Manrope")},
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
        QVariantMap merged = defaultNoirTokens();
        for (auto it = m.themeTokens.constBegin(); it != m.themeTokens.constEnd(); ++it) {
            merged.insert(it.key(), it.value());
        }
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
    if (themeId.isEmpty() || activeThemeId_ == themeId) return;
    activeThemeId_ = themeId;
    if (config_) {
        config_->setThemeId(themeId);
    }
    rebuildActiveTheme();
}

void ThemeManager::rebuildActiveTheme() {
    resolvedTokens_ = defaultNoirTokens();
    customOsdUrl_.clear();

    if (activeThemeId_ != QLatin1String("relay-noir")) {
        bool found = false;
        for (const auto &m : themePlugins_) {
            if (m.id == activeThemeId_) {
                found = true;
                for (auto it = m.themeTokens.constBegin(); it != m.themeTokens.constEnd(); ++it) {
                    resolvedTokens_.insert(it.key(), it.value());
                }
                if (!m.themeOsdQmlRelPath.isEmpty()) {
                    const QString abs = resolveContainedPath(m.rootDir, m.themeOsdQmlRelPath);
                    if (!abs.isEmpty() && QFileInfo::exists(abs)) {
                        customOsdUrl_ = QUrl::fromLocalFile(abs).toString();
                    }
                }
                break;
            }
        }
        if (!found) {
            activeThemeId_ = QStringLiteral("relay-noir");
        }
    }

    emit themeChanged();
}

} // namespace relay::plugins
