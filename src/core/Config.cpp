#include "core/Config.h"
#include "core/KeybindUtils.h"
#include "core/Log.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace relay::core {

Config::Config(QString configFilePath, QObject *parent)
    : QObject(parent)
    , configFilePath_(std::move(configFilePath)) {
    load();
}

QString Config::defaultConfigFilePath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir(dir).filePath(QStringLiteral("config.json"));
}

QString Config::normalizeServerUrl(const QString &rawUrl) {
    QString trimmed = rawUrl.trimmed();
    while (trimmed.endsWith(QLatin1Char('/'))) {
        trimmed.chop(1);
    }
    if (trimmed.isEmpty()) {
        return {};
    }
    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) ||
        url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()) {
        return {};
    }
    return url.toString(QUrl::StripTrailingSlash);
}

QString Config::authMethodToString(AuthMethod method) {
    switch (method) {
    case AuthMethod::OAuth:  return QStringLiteral("oauth");
    case AuthMethod::ApiKey: return QStringLiteral("apikey");
    case AuthMethod::None:   return QStringLiteral("none");
    }
    return QStringLiteral("none");
}

AuthMethod Config::authMethodFromString(const QString &value) {
    if (value == QLatin1String("oauth")) return AuthMethod::OAuth;
    if (value == QLatin1String("apikey")) return AuthMethod::ApiKey;
    return AuthMethod::None;
}

QString Config::mpvModeToString(MpvConfigMode mode) {
    switch (mode) {
    case MpvConfigMode::SystemMpvDir: return QStringLiteral("system");
    case MpvConfigMode::CustomFile:   return QStringLiteral("custom_file");
    case MpvConfigMode::Builtin:      return QStringLiteral("builtin");
    }
    return QStringLiteral("builtin");
}

MpvConfigMode Config::mpvModeFromString(const QString &value) {
    if (value == QLatin1String("system")) return MpvConfigMode::SystemMpvDir;
    if (value == QLatin1String("custom_file")) return MpvConfigMode::CustomFile;
    return MpvConfigMode::Builtin;
}

bool Config::load() {
    QFile file(configFilePath_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(relayConfig) << "Failed to open config file:" << configFilePath_ << file.errorString();
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        qCWarning(relayConfig) << "Corrupt config JSON at" << configFilePath_ << ":" << parseError.errorString();
        return false;
    }

    const QJsonObject root = doc.object();
    if (const QString normalized = normalizeServerUrl(root.value(QStringLiteral("serverUrl")).toString());
        !normalized.isEmpty()) {
        serverUrl_ = normalized;
    }
    authMethod_ = authMethodFromString(root.value(QStringLiteral("authMethod")).toString());
    if (const QString theme = root.value(QStringLiteral("themeId")).toString().trimmed(); !theme.isEmpty()) {
        themeId_ = theme;
    }
    if (root.contains(QStringLiteral("uiScale"))) {
        const double rawScale = root.value(QStringLiteral("uiScale")).toDouble(1.0);
        uiScale_ = std::isfinite(rawScale) ? std::clamp(rawScale, 0.75, 1.50) : 1.0;
    }
    if (root.contains(QStringLiteral("dynamicBannerColors"))) {
        dynamicBannerColors_ = root.value(QStringLiteral("dynamicBannerColors")).toBool(true);
    }

    const QJsonObject mpv = root.value(QStringLiteral("mpv")).toObject();
    mpvConfigMode_ = mpvModeFromString(mpv.value(QStringLiteral("mode")).toString());
    mpvCustomConfigPath_ = mpv.value(QStringLiteral("customConfigPath")).toString();
    if (const QString hw = mpv.value(QStringLiteral("hwdec")).toString().trimmed(); !hw.isEmpty()) {
        mpvHwdec_ = hw;
    }
    mpvVolume_ = std::clamp(mpv.value(QStringLiteral("volume")).toInt(100), 0, 150);
    mpvMute_ = mpv.value(QStringLiteral("mute")).toBool(false);
    if (mpv.contains(QStringLiteral("subLang"))) {
        mpvSubLang_ = mpv.value(QStringLiteral("subLang")).toString();
    }
    mpvAudioLang_ = mpv.value(QStringLiteral("audioLang")).toString();

    mpvExtraOptions_.clear();
    const QJsonArray extraArr = mpv.value(QStringLiteral("extraOptions")).toArray();
    for (const QJsonValue &v : extraArr) {
        if (v.isString()) {
            const QString line = v.toString().trimmed();
            if (!line.isEmpty()) mpvExtraOptions_.append(line);
        }
    }
    playerKeybinds_ = root.value(QStringLiteral("playerKeybinds")).toObject();

    enabledPlugins_ = root.value(QStringLiteral("enabledPlugins")).toObject();
    pluginSettings_ = root.value(QStringLiteral("pluginSettings")).toObject();
    return true;
}

bool Config::save() const {
    const QFileInfo fi(configFilePath_);
    if (!QDir().mkpath(fi.absolutePath())) {
        qCWarning(relayConfig) << "Failed to create config directory:" << fi.absolutePath();
        return false;
    }

    QJsonObject mpv;
    mpv.insert(QStringLiteral("mode"), mpvModeToString(mpvConfigMode_));
    mpv.insert(QStringLiteral("customConfigPath"), mpvCustomConfigPath_);
    mpv.insert(QStringLiteral("hwdec"), mpvHwdec_);
    mpv.insert(QStringLiteral("volume"), mpvVolume_);
    mpv.insert(QStringLiteral("mute"), mpvMute_);
    mpv.insert(QStringLiteral("subLang"), mpvSubLang_);
    mpv.insert(QStringLiteral("audioLang"), mpvAudioLang_);
    mpv.insert(QStringLiteral("extraOptions"), QJsonArray::fromStringList(mpvExtraOptions_));

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("serverUrl"), serverUrl_);
    root.insert(QStringLiteral("authMethod"), authMethodToString(authMethod_));
    root.insert(QStringLiteral("themeId"), themeId_);
    root.insert(QStringLiteral("uiScale"), uiScale_);
    root.insert(QStringLiteral("dynamicBannerColors"), dynamicBannerColors_);
    root.insert(QStringLiteral("mpv"), mpv);
    root.insert(QStringLiteral("playerKeybinds"), playerKeybinds_);
    root.insert(QStringLiteral("enabledPlugins"), enabledPlugins_);
    root.insert(QStringLiteral("pluginSettings"), pluginSettings_);

    QSaveFile out(configFilePath_);
    if (!out.open(QIODevice::WriteOnly)) {
        qCWarning(relayConfig) << "Failed to open config for saving:" << configFilePath_ << out.errorString();
        return false;
    }
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!out.commit()) {
        qCWarning(relayConfig) << "Failed to commit config save:" << configFilePath_ << out.errorString();
        return false;
    }
    return true;
}

void Config::setServerUrl(const QString &url) {
    const QString normalized = normalizeServerUrl(url);
    if (normalized.isEmpty() || normalized == serverUrl_) {
        return;
    }
    serverUrl_ = normalized;
    save();
    emit serverUrlChanged();
}

void Config::setAuthMethod(AuthMethod method) {
    if (method == authMethod_) return;
    authMethod_ = method;
    save();
}

void Config::setThemeId(const QString &id) {
    const QString trimmed = id.trimmed();
    if (trimmed.isEmpty() || trimmed == themeId_) return;
    themeId_ = trimmed;
    save();
    emit themeIdChanged();
}

void Config::setUiScale(double scale) {
    if (!std::isfinite(scale)) return;
    const double clamped = std::clamp(scale, 0.75, 1.50);
    if (qFuzzyCompare(clamped, uiScale_)) return;
    uiScale_ = clamped;
    save();
    emit uiScaleChanged();
}

void Config::setDynamicBannerColors(bool enabled) {
    if (enabled == dynamicBannerColors_) return;
    dynamicBannerColors_ = enabled;
    save();
    emit dynamicBannerColorsChanged();
}

void Config::setMpvConfigMode(MpvConfigMode mode) {
    if (mode == mpvConfigMode_) return;
    mpvConfigMode_ = mode;
    save();
    emit mpvConfigChanged();
}

void Config::setMpvConfigModeInt(int mode) {
    if (mode < 0 || mode > 2) return;
    setMpvConfigMode(static_cast<MpvConfigMode>(mode));
}

void Config::setMpvCustomConfigPath(const QString &path) {
    if (path == mpvCustomConfigPath_) return;
    mpvCustomConfigPath_ = path;
    save();
    emit mpvConfigChanged();
}

void Config::setMpvHwdec(const QString &hwdec) {
    const QString trimmed = hwdec.trimmed();
    if (trimmed.isEmpty() || trimmed == mpvHwdec_) return;
    mpvHwdec_ = trimmed;
    save();
    emit mpvConfigChanged();
}

void Config::setMpvVolume(int volume) {
    const int clamped = std::clamp(volume, 0, 150);
    if (clamped == mpvVolume_) return;
    mpvVolume_ = clamped;
    save();
    emit mpvConfigChanged();
}

void Config::setMpvMute(bool mute) {
    if (mute == mpvMute_) return;
    mpvMute_ = mute;
    save();
    emit mpvConfigChanged();
}

void Config::setMpvSubLang(const QString &langs) {
    if (langs == mpvSubLang_) return;
    mpvSubLang_ = langs;
    save();
    emit mpvConfigChanged();
}

void Config::setMpvAudioLang(const QString &langs) {
    if (langs == mpvAudioLang_) return;
    mpvAudioLang_ = langs;
    save();
    emit mpvConfigChanged();
}

void Config::setMpvExtraOptions(const QStringList &options) {
    QStringList cleaned;
    cleaned.reserve(options.size());
    for (const QString &line : options) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty()) cleaned.append(trimmed);
    }
    if (cleaned == mpvExtraOptions_) return;
    mpvExtraOptions_ = cleaned;
    save();
    emit mpvConfigChanged();
}

QString Config::playerKeybind(const QString &actionId) const {
    if (playerKeybinds_.contains(actionId)) {
        const QString raw = playerKeybinds_.value(actionId).toString().trimmed();
        return raw.isEmpty() ? QString() : KeybindUtils::normalizeQtKey(raw);
    }
    for (const auto &def : KeybindUtils::defaultPlayerShortcuts()) {
        if (def.id == actionId) {
            return KeybindUtils::normalizeQtKey(def.defaultKeybind);
        }
    }
    return {};
}

void Config::setPlayerKeybind(const QString &actionId, const QString &keybind) {
    const QString id = actionId.trimmed();
    if (id.isEmpty()) return;
    const QString normalized = keybind.trimmed().isEmpty()
        ? QString()
        : KeybindUtils::normalizeQtKey(keybind);
    if (playerKeybinds_.contains(id) && playerKeybinds_.value(id).toString() == normalized) {
        return;
    }
    playerKeybinds_.insert(id, normalized);
    save();
    emit playerKeybindsChanged();
}

void Config::resetPlayerKeybind(const QString &actionId) {
    const QString id = actionId.trimmed();
    if (id.isEmpty() || !playerKeybinds_.contains(id)) return;
    playerKeybinds_.remove(id);
    save();
    emit playerKeybindsChanged();
}

void Config::resetAllPlayerKeybinds() {
    if (playerKeybinds_.isEmpty()) return;
    playerKeybinds_ = QJsonObject();
    save();
    emit playerKeybindsChanged();
}

QVariantMap Config::playerKeybindsVariant() const {
    QVariantMap out;
    for (const auto &def : KeybindUtils::defaultPlayerShortcuts()) {
        out.insert(def.id, playerKeybind(def.id));
    }
    return out;
}

bool Config::isPluginEnabled(const QString &pluginId, bool defaultValue) const {
    if (!enabledPlugins_.contains(pluginId)) return defaultValue;
    return enabledPlugins_.value(pluginId).toBool(defaultValue);
}

void Config::setPluginEnabled(const QString &pluginId, bool enabled) {
    if (isPluginEnabled(pluginId, !enabled) == enabled && enabledPlugins_.contains(pluginId)) {
        return;
    }
    enabledPlugins_.insert(pluginId, enabled);
    save();
}

QJsonObject Config::pluginSettings(const QString &pluginId) const {
    return pluginSettings_.value(pluginId).toObject();
}

void Config::setPluginSettingValue(const QString &pluginId, const QString &key, const QJsonValue &value) {
    QJsonObject obj = pluginSettings_.value(pluginId).toObject();
    if (obj.value(key) == value) return;
    obj.insert(key, value);
    pluginSettings_.insert(pluginId, obj);
    save();
}

}
