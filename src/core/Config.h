#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

namespace relay::core {

enum class MpvConfigMode {
    Builtin,
    SystemMpvDir,
    CustomFile
};

enum class AuthMethod {
    None,
    OAuth,
    ApiKey
};

/// Persistent JSON application configuration (pure QtCore, no GUI dependencies).
class Config final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString serverUrl READ serverUrl WRITE setServerUrl NOTIFY serverUrlChanged)
    Q_PROPERTY(QString themeId READ themeId WRITE setThemeId NOTIFY themeIdChanged)
    Q_PROPERTY(double uiScale READ uiScale WRITE setUiScale NOTIFY uiScaleChanged)
    Q_PROPERTY(int mpvConfigMode READ mpvConfigModeInt WRITE setMpvConfigModeInt NOTIFY mpvConfigChanged)
    Q_PROPERTY(QString mpvCustomConfigPath READ mpvCustomConfigPath WRITE setMpvCustomConfigPath NOTIFY mpvConfigChanged)
    Q_PROPERTY(QString mpvHwdec READ mpvHwdec WRITE setMpvHwdec NOTIFY mpvConfigChanged)
    Q_PROPERTY(int mpvVolume READ mpvVolume WRITE setMpvVolume NOTIFY mpvConfigChanged)
    Q_PROPERTY(bool mpvMute READ mpvMute WRITE setMpvMute NOTIFY mpvConfigChanged)
    Q_PROPERTY(QString mpvSubLang READ mpvSubLang WRITE setMpvSubLang NOTIFY mpvConfigChanged)
    Q_PROPERTY(QString mpvAudioLang READ mpvAudioLang WRITE setMpvAudioLang NOTIFY mpvConfigChanged)
    Q_PROPERTY(QStringList mpvExtraOptions READ mpvExtraOptions WRITE setMpvExtraOptions NOTIFY mpvConfigChanged)

public:
    explicit Config(QString configFilePath = defaultConfigFilePath(), QObject *parent = nullptr);

    static QString defaultConfigFilePath();
    static QString normalizeServerUrl(const QString &rawUrl);
    static QString authMethodToString(AuthMethod method);
    static AuthMethod authMethodFromString(const QString &value);
    static QString mpvModeToString(MpvConfigMode mode);
    static MpvConfigMode mpvModeFromString(const QString &value);

    bool load();
    bool save() const;
    QString configFilePath() const { return configFilePath_; }

    QString serverUrl() const { return serverUrl_; }
    void setServerUrl(const QString &url);

    AuthMethod authMethod() const { return authMethod_; }
    void setAuthMethod(AuthMethod method);

    QString themeId() const { return themeId_; }
    void setThemeId(const QString &id);

    double uiScale() const { return uiScale_; }
    void setUiScale(double scale);

    MpvConfigMode mpvConfigMode() const { return mpvConfigMode_; }
    void setMpvConfigMode(MpvConfigMode mode);
    int mpvConfigModeInt() const { return static_cast<int>(mpvConfigMode_); }
    void setMpvConfigModeInt(int mode);

    QString mpvCustomConfigPath() const { return mpvCustomConfigPath_; }
    void setMpvCustomConfigPath(const QString &path);

    QString mpvHwdec() const { return mpvHwdec_; }
    void setMpvHwdec(const QString &hwdec);

    int mpvVolume() const { return mpvVolume_; }
    void setMpvVolume(int volume);

    bool mpvMute() const { return mpvMute_; }
    void setMpvMute(bool mute);

    QString mpvSubLang() const { return mpvSubLang_; }
    void setMpvSubLang(const QString &langs);

    QString mpvAudioLang() const { return mpvAudioLang_; }
    void setMpvAudioLang(const QString &langs);

    QStringList mpvExtraOptions() const { return mpvExtraOptions_; }
    void setMpvExtraOptions(const QStringList &options);

    bool isPluginEnabled(const QString &pluginId, bool defaultValue = false) const;
    void setPluginEnabled(const QString &pluginId, bool enabled);

    QJsonObject pluginSettings(const QString &pluginId) const;
    void setPluginSettings(const QString &pluginId, const QJsonObject &settings);
    void setPluginSettingValue(const QString &pluginId, const QString &key, const QJsonValue &value);

signals:
    void serverUrlChanged();
    void authMethodChanged();
    void themeIdChanged();
    void uiScaleChanged();
    void mpvConfigChanged();
    void pluginEnabledChanged(const QString &pluginId, bool enabled);
    void pluginSettingsChanged(const QString &pluginId);

private:
    QString configFilePath_;
    QString serverUrl_ = QStringLiteral("http://localhost:9069");
    AuthMethod authMethod_ = AuthMethod::None;
    QString themeId_ = QStringLiteral("relay-noir");
    double uiScale_ = 1.0;

    MpvConfigMode mpvConfigMode_ = MpvConfigMode::Builtin;
    QString mpvCustomConfigPath_;
    QString mpvHwdec_ = QStringLiteral("auto-safe");
    int mpvVolume_ = 100;
    bool mpvMute_ = false;
    QString mpvSubLang_ = QStringLiteral("eng,en");
    QString mpvAudioLang_;
    QStringList mpvExtraOptions_;

    QJsonObject enabledPlugins_;
    QJsonObject pluginSettings_;
};

} // namespace relay::core
