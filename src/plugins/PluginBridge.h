#pragma once

#include "core/Config.h"
#include "core/PlaybackCoordinator.h"
#include "core/SecretStore.h"
#include "player/MpvController.h"
#include "plugins/PluginTypes.h"
#include "ui/AppController.h"

#include <QJSValue>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantMap>

#include <memory>

namespace relay::plugins {

class SyncplayClient;

class PluginSettingsProxy final : public QObject {
    Q_OBJECT

public:
    PluginSettingsProxy(const PluginManifest &manifest,
                        relay::core::Config *config,
                        std::shared_ptr<relay::core::SecretStore> secrets,
                        QObject *parent = nullptr);

    Q_INVOKABLE QVariant get(const QString &key) const;
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE QVariantMap all() const;

signals:
    void changed(const QString &key, const QVariant &value);

private:
    bool isSecretKey(const QString &key) const;
    QVariant defaultForKey(const QString &key) const;

    PluginManifest manifest_;
    relay::core::Config *config_ = nullptr;
    std::shared_ptr<relay::core::SecretStore> secrets_;
};

class PluginPlayerProxy final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasMedia READ hasMedia NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ isPaused NOTIFY pausedChanged)
    Q_PROPERTY(bool buffering READ isBuffering NOTIFY bufferingChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(double speed READ speed NOTIFY speedChanged)
    Q_PROPERTY(QString title READ title NOTIFY mediaLoaded)
    Q_PROPERTY(QString showTitle READ showTitle NOTIFY mediaLoaded)
    Q_PROPERTY(int seasonNumber READ seasonNumber NOTIFY mediaLoaded)
    Q_PROPERTY(int episodeNumber READ episodeNumber NOTIFY mediaLoaded)
    Q_PROPERTY(QString episodeTitle READ episodeTitle NOTIFY mediaLoaded)
    Q_PROPERTY(QString mediaType READ mediaType NOTIFY mediaLoaded)
    Q_PROPERTY(QString streamUrl READ streamUrl NOTIFY mediaLoaded)
    Q_PROPERTY(int accountId READ accountId NOTIFY mediaLoaded)
    Q_PROPERTY(int torrentId READ torrentId NOTIFY mediaLoaded)
    Q_PROPERTY(int fileId READ fileId NOTIFY mediaLoaded)

public:
    PluginPlayerProxy(const PluginManifest &manifest,
                      QString dataDir,
                      relay::core::PlaybackCoordinator *playback,
                      relay::player::MpvController *mpv,
                      QObject *parent = nullptr);

    bool hasMedia() const;
    bool isPaused() const;
    bool isBuffering() const;
    double position() const;
    double duration() const;
    double speed() const;
    QString title() const;
    QString showTitle() const;
    int seasonNumber() const;
    int episodeNumber() const;
    QString episodeTitle() const;
    QString mediaType() const;
    QString streamUrl() const;
    int accountId() const;
    int torrentId() const;
    int fileId() const;

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void seekRelative(double deltaSeconds);
    Q_INVOKABLE void setSpeed(double speed);
    Q_INVOKABLE QVariantMap captureScreenshot(const QString &relativePath,
                                              bool includeSubtitles = true);

signals:
    void stateChanged();
    void mediaLoaded();
    void positionChanged(double pos);
    void pausedChanged(bool paused);
    void bufferingChanged(bool buffering);
    void durationChanged(double duration);
    void speedChanged(double speed);
    void seekStarted();
    void playbackRestarted();
    void ended();

private:
    bool hasPerm(const QString &perm) const { return manifest_.permissions.contains(perm); }

    PluginManifest manifest_;
    QString dataDir_;
    relay::core::PlaybackCoordinator *playback_ = nullptr;
    relay::player::MpvController *mpv_ = nullptr;
};

class PluginStorageProxy final : public QObject {
    Q_OBJECT

public:
    PluginStorageProxy(const PluginManifest &manifest,
                       QString dataDir,
                       PluginSettingsProxy *settings,
                       QObject *parent = nullptr);

    Q_INVOKABLE QVariant readJson(const QString &relativePath,
                                  const QString &baseDirSettingKey = QString()) const;
    Q_INVOKABLE bool writeJson(const QString &relativePath,
                               const QVariant &value,
                               const QString &baseDirSettingKey = QString());
    Q_INVOKABLE bool exists(const QString &relativePath,
                            const QString &baseDirSettingKey = QString()) const;
    Q_INVOKABLE QStringList listFiles(const QString &relativeDir = QString(),
                                      const QString &baseDirSettingKey = QString()) const;
    Q_INVOKABLE QString resolveFileUrl(const QString &relativePath,
                                       const QString &baseDirSettingKey = QString()) const;

private:
    QString resolveRoot(const QString &baseDirSettingKey, bool createDirs) const;
    QString resolveTarget(const QString &relativePath,
                          const QString &baseDirSettingKey,
                          bool createDirs) const;
    bool isDirectorySettingKey(const QString &key) const;

    PluginManifest manifest_;
    QString dataDir_;
    PluginSettingsProxy *settings_ = nullptr;
};

class PluginUiProxy final : public QObject {
    Q_OBJECT

public:
    PluginUiProxy(QString pluginId, relay::ui::AppController *app, QObject *parent = nullptr);

    Q_INVOKABLE void showToast(const QString &message, const QString &level = QStringLiteral("info"));
    Q_INVOKABLE void openSidebar();
    Q_INVOKABLE void closeSidebar();
    Q_INVOKABLE void toggleSidebar();

signals:
    void sidebarVisibilityRequested(const QString &pluginId, int mode); // 1=open, 0=close, -1=toggle

private:
    QString pluginId_;
    relay::ui::AppController *app_ = nullptr;
};

class PluginHttpProxy final : public QObject {
    Q_OBJECT

public:
    PluginHttpProxy(const PluginManifest &manifest,
                    QNetworkAccessManager *nam,
                    QObject *parent = nullptr);

    Q_INVOKABLE void request(const QVariantMap &options, const QJSValue &callback);

private:
    PluginManifest manifest_;
    QNetworkAccessManager *nam_ = nullptr;
};

class PluginActionsProxy final : public QObject {
    Q_OBJECT

public:
    explicit PluginActionsProxy(QObject *parent = nullptr)
        : QObject(parent) {}

    void emitAction(const QString &actionId) { emit triggered(actionId); }

signals:
    void triggered(const QString &actionId);
};

class PluginBridge final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString dataDir READ dataDir CONSTANT)
    Q_PROPERTY(QObject *settings READ settings CONSTANT)
    Q_PROPERTY(QObject *player READ player CONSTANT)
    Q_PROPERTY(QObject *storage READ storage CONSTANT)
    Q_PROPERTY(QObject *ui READ ui CONSTANT)
    Q_PROPERTY(QObject *http READ http CONSTANT)
    Q_PROPERTY(QObject *actions READ actions CONSTANT)
    Q_PROPERTY(QObject *syncplay READ syncplay CONSTANT)

public:
    PluginBridge(const PluginManifest &manifest,
                 QString dataDir,
                 relay::core::Config *config,
                 std::shared_ptr<relay::core::SecretStore> secrets,
                 relay::core::PlaybackCoordinator *playback,
                 relay::player::MpvController *mpv,
                 relay::ui::AppController *app,
                 QNetworkAccessManager *nam,
                 QObject *parent = nullptr);

    QString id() const { return manifest_.id; }
    QString name() const { return manifest_.name; }
    QString dataDir() const { return dataDir_; }

    PluginSettingsProxy *settings() { return &settings_; }
    PluginPlayerProxy *player() { return &player_; }
    PluginStorageProxy *storage() { return &storage_; }
    PluginUiProxy *ui() { return &ui_; }
    PluginHttpProxy *http() { return &http_; }
    PluginActionsProxy *actions() { return &actions_; }
    QObject *syncplay() const;

private:
    PluginManifest manifest_;
    QString dataDir_;
    PluginSettingsProxy settings_;
    PluginPlayerProxy player_;
    PluginStorageProxy storage_;
    PluginUiProxy ui_;
    PluginHttpProxy http_;
    PluginActionsProxy actions_;
    SyncplayClient *syncplay_ = nullptr;
};

}
