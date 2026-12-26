#include "plugins/PluginBridge.h"
#include "plugins/SyncplayClient.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QUrl>

namespace relay::plugins {

PluginSettingsProxy::PluginSettingsProxy(const PluginManifest &manifest,
                                         relay::core::Config *config,
                                         std::shared_ptr<relay::core::SecretStore> secrets,
                                         QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , config_(config)
    , secrets_(std::move(secrets)) {}

bool PluginSettingsProxy::isSecretKey(const QString &key) const {
    for (const QVariant &v : manifest_.settingsSchema) {
        const QVariantMap field = v.toMap();
        if (field.value(QStringLiteral("key")).toString() == key &&
            field.value(QStringLiteral("type")).toString() == QLatin1String("secret")) {
            return true;
        }
    }
    return false;
}

QVariant PluginSettingsProxy::defaultForKey(const QString &key) const {
    for (const QVariant &v : manifest_.settingsSchema) {
        const QVariantMap field = v.toMap();
        if (field.value(QStringLiteral("key")).toString() == key) {
            return field.value(QStringLiteral("default"));
        }
    }
    return {};
}

QVariant PluginSettingsProxy::get(const QString &key) const {
    if (isSecretKey(key)) {
        if (!secrets_) return defaultForKey(key);
        const QString secretKey = QStringLiteral("plugin:%1:%2").arg(manifest_.id, key);
        if (const auto s = secrets_->readSecret(secretKey)) {
            return *s;
        }
        return defaultForKey(key);
    }

    if (config_) {
        const QJsonObject obj = config_->pluginSettings(manifest_.id);
        if (obj.contains(key)) {
            return obj.value(key).toVariant();
        }
        if (manifest_.id == QLatin1String("relay.builtin.syncplay") &&
            key == QLatin1String("tlsMode") &&
            obj.contains(QStringLiteral("useTls"))) {
            return obj.value(QStringLiteral("useTls")).toBool()
                ? QStringLiteral("auto")
                : QStringLiteral("off");
        }
    }
    return defaultForKey(key);
}

void PluginSettingsProxy::set(const QString &key, const QVariant &value) {
    if (isSecretKey(key)) {
        if (!secrets_) return;
        const QString secretKey = QStringLiteral("plugin:%1:%2").arg(manifest_.id, key);
        const QString secretVal = value.toString();
        const bool ok = secretVal.isEmpty() ? secrets_->deleteSecret(secretKey)
                                            : secrets_->writeSecret(secretKey, secretVal);
        if (ok) {
            emit changed(key, value);
        }
        return;
    }

    if (config_) {
        config_->setPluginSettingValue(manifest_.id, key, QJsonValue::fromVariant(value));
    }
    emit changed(key, value);
}

QVariantMap PluginSettingsProxy::all() const {
    QVariantMap out;
    for (const QVariant &v : manifest_.settingsSchema) {
        const QString k = v.toMap().value(QStringLiteral("key")).toString();
        if (!k.isEmpty()) out.insert(k, get(k));
    }
    if (config_) {
        const QVariantMap saved = config_->pluginSettings(manifest_.id).toVariantMap();
        for (auto it = saved.constBegin(); it != saved.constEnd(); ++it) {
            if (!isSecretKey(it.key())) out.insert(it.key(), it.value());
        }
    }
    return out;
}

PluginPlayerProxy::PluginPlayerProxy(const PluginManifest &manifest,
                                     QString dataDir,
                                     relay::core::PlaybackCoordinator *playback,
                                     relay::player::MpvController *mpv,
                                     QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , dataDir_(std::move(dataDir))
    , playback_(playback)
    , mpv_(mpv) {
    if (!hasPerm(QStringLiteral("player.read"))) {
        return;
    }
    if (playback_) {
        connect(playback_, &relay::core::PlaybackCoordinator::stateChanged, this, &PluginPlayerProxy::stateChanged);
        connect(playback_, &relay::core::PlaybackCoordinator::mediaMetadataChanged, this,
                &PluginPlayerProxy::mediaLoaded);
    }
    if (mpv_) {
        connect(mpv_, &relay::core::PlayerBackend::positionChanged, this, &PluginPlayerProxy::positionChanged);
        connect(mpv_, &relay::core::PlayerBackend::pausedChanged, this, &PluginPlayerProxy::pausedChanged);
        connect(mpv_, &relay::core::PlayerBackend::bufferingChanged, this, &PluginPlayerProxy::bufferingChanged);
        connect(mpv_, &relay::core::PlayerBackend::durationChanged, this, &PluginPlayerProxy::durationChanged);
        connect(mpv_, &relay::player::MpvController::speedChanged, this, &PluginPlayerProxy::speedChanged);
        connect(mpv_, &relay::core::PlayerBackend::seekStarted, this, &PluginPlayerProxy::seekStarted);
        connect(mpv_, &relay::core::PlayerBackend::playbackRestarted, this, &PluginPlayerProxy::playbackRestarted);
        connect(mpv_, &relay::core::PlayerBackend::mediaEnded, this, &PluginPlayerProxy::ended);
    }
}

bool PluginPlayerProxy::hasMedia() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ && playback_->isActive();
}

bool PluginPlayerProxy::isPaused() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->isPaused() : true;
}

bool PluginPlayerProxy::isBuffering() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->isBuffering() : false;
}

double PluginPlayerProxy::position() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->position() : 0.0;
}

double PluginPlayerProxy::duration() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->duration() : 0.0;
}

double PluginPlayerProxy::speed() const {
    return hasPerm(QStringLiteral("player.read")) && mpv_ ? mpv_->speed() : 1.0;
}

QString PluginPlayerProxy::title() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentTitle() : QString();
}

QString PluginPlayerProxy::showTitle() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentRequest().showTitle
                                                               : QString();
}

int PluginPlayerProxy::seasonNumber() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentRequest().seasonNumber : 0;
}

int PluginPlayerProxy::episodeNumber() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentRequest().episodeNumber : 0;
}

QString PluginPlayerProxy::episodeTitle() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentRequest().episodeTitle
                                                               : QString();
}

QString PluginPlayerProxy::mediaType() const {
    if (!hasPerm(QStringLiteral("player.read")) || !playback_) return {};
    switch (playback_->currentRequest().kind) {
    case relay::core::MediaKind::Movie:     return QStringLiteral("movie");
    case relay::core::MediaKind::TvEpisode: return QStringLiteral("tv");
    case relay::core::MediaKind::Other:     return QStringLiteral("other");
    }
    return {};
}

QString PluginPlayerProxy::streamUrl() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentStreamUrl() : QString();
}

int PluginPlayerProxy::accountId() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentRequest().accountId : 0;
}

int PluginPlayerProxy::torrentId() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentRequest().torrentId : 0;
}

int PluginPlayerProxy::fileId() const {
    return hasPerm(QStringLiteral("player.read")) && playback_ ? playback_->currentRequest().fileId : 0;
}

void PluginPlayerProxy::play() {
    if (hasPerm(QStringLiteral("player.control")) && mpv_) mpv_->play();
}

void PluginPlayerProxy::pause() {
    if (hasPerm(QStringLiteral("player.control")) && mpv_) mpv_->pause();
}

void PluginPlayerProxy::togglePause() {
    if (hasPerm(QStringLiteral("player.control")) && mpv_) mpv_->togglePause();
}

void PluginPlayerProxy::seek(double seconds) {
    if (hasPerm(QStringLiteral("player.control")) && mpv_) mpv_->seek(seconds);
}

void PluginPlayerProxy::seekRelative(double deltaSeconds) {
    if (hasPerm(QStringLiteral("player.control")) && mpv_) mpv_->seekRelative(deltaSeconds);
}

void PluginPlayerProxy::setSpeed(double speed) {
    if (hasPerm(QStringLiteral("player.control")) && mpv_) mpv_->setSpeed(speed);
}

QVariantMap PluginPlayerProxy::captureScreenshot(const QString &relativePath, bool includeSubtitles) {
    if (!hasPerm(QStringLiteral("player.screenshot")) || !mpv_) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), QStringLiteral("Missing 'player.screenshot' permission")},
        };
    }
    const QString target = resolveContainedPath(dataDir_, relativePath);
    if (target.isEmpty()) {
        return {
            {QStringLiteral("ok"), false},
            {QStringLiteral("error"), QStringLiteral("Invalid relative screenshot path")},
        };
    }
    return mpv_->captureScreenshot(target, includeSubtitles);
}

PluginStorageProxy::PluginStorageProxy(const PluginManifest &manifest,
                                       QString dataDir,
                                       PluginSettingsProxy *settings,
                                       QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , dataDir_(std::move(dataDir))
    , settings_(settings) {}

bool PluginStorageProxy::isDirectorySettingKey(const QString &key) const {
    for (const QVariant &v : manifest_.settingsSchema) {
        const QVariantMap field = v.toMap();
        if (field.value(QStringLiteral("key")).toString() == key &&
            field.value(QStringLiteral("type")).toString() == QLatin1String("directory")) {
            return true;
        }
    }
    return false;
}

QString PluginStorageProxy::resolveRoot(const QString &baseDirSettingKey, bool createDirs) const {
    if (!baseDirSettingKey.isEmpty() && manifest_.permissions.contains(QStringLiteral("storage.userDir")) &&
        isDirectorySettingKey(baseDirSettingKey) && settings_) {
        const QString userDir = settings_->get(baseDirSettingKey).toString().trimmed();
        if (!userDir.isEmpty()) {
            if (createDirs) QDir().mkpath(userDir);
            return userDir;
        }
    }
    if (createDirs) QDir().mkpath(dataDir_);
    return dataDir_;
}

QString PluginStorageProxy::resolveTarget(const QString &relativePath,
                                          const QString &baseDirSettingKey,
                                          bool createDirs) const {
    if (!manifest_.permissions.contains(QStringLiteral("storage"))) return {};
    return resolveContainedPath(resolveRoot(baseDirSettingKey, createDirs), relativePath);
}

QVariant PluginStorageProxy::readJson(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey, false);
    if (target.isEmpty()) return {};

    QFile f(target);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (doc.isNull()) return {};
    return doc.toVariant();
}

bool PluginStorageProxy::writeJson(const QString &relativePath,
                                   const QVariant &value,
                                   const QString &baseDirSettingKey) {
    const QJsonDocument doc = QJsonDocument::fromVariant(value);
    if (doc.isNull()) return false;

    const QString target = resolveTarget(relativePath, baseDirSettingKey, true);
    if (target.isEmpty()) return false;

    const QFileInfo fi(target);
    if (!QDir().mkpath(fi.absolutePath())) return false;

    const QByteArray bytes = doc.toJson(QJsonDocument::Indented);
    QSaveFile out(target);
    if (!out.open(QIODevice::WriteOnly)) return false;
    if (out.write(bytes) != bytes.size()) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

bool PluginStorageProxy::exists(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey, false);
    return !target.isEmpty() && QFileInfo::exists(target);
}

QStringList PluginStorageProxy::listFiles(const QString &relativeDir, const QString &baseDirSettingKey) const {
    if (!manifest_.permissions.contains(QStringLiteral("storage"))) return {};
    const QString root = resolveRoot(baseDirSettingKey, false);
    const QString dirPath = relativeDir.isEmpty() ? root : resolveContainedPath(root, relativeDir);
    if (dirPath.isEmpty()) return {};
    return QDir(dirPath).entryList(QDir::Files | QDir::NoDotAndDotDot);
}

QString PluginStorageProxy::resolveFileUrl(const QString &relativePath, const QString &baseDirSettingKey) const {
    const QString target = resolveTarget(relativePath, baseDirSettingKey, false);
    if (target.isEmpty()) return {};
    return QUrl::fromLocalFile(target).toString();
}

PluginUiProxy::PluginUiProxy(QString pluginId, relay::ui::AppController *app, QObject *parent)
    : QObject(parent)
    , pluginId_(std::move(pluginId))
    , app_(app) {}

void PluginUiProxy::showToast(const QString &message, const QString &level) {
    if (app_) app_->showToast(message, level);
}

void PluginUiProxy::openSidebar() { emit sidebarVisibilityRequested(pluginId_, 1); }
void PluginUiProxy::closeSidebar() { emit sidebarVisibilityRequested(pluginId_, 0); }
void PluginUiProxy::toggleSidebar() { emit sidebarVisibilityRequested(pluginId_, -1); }

PluginHttpProxy::PluginHttpProxy(const PluginManifest &manifest,
                                 QNetworkAccessManager *nam,
                                 QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , nam_(nam) {}

void PluginHttpProxy::request(const QVariantMap &options, const QJSValue &callback) {
    QJSValue cb = callback;
    if (!manifest_.permissions.contains(QStringLiteral("network")) || !nam_) {
        if (cb.isCallable()) {
            cb.call({QStringLiteral("Missing 'network' permission")});
        }
        return;
    }

    const QUrl url(options.value(QStringLiteral("url")).toString());
    if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))) {
        if (cb.isCallable()) {
            cb.call({QStringLiteral("Invalid HTTP(S) URL")});
        }
        return;
    }

    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    const QVariantMap headers = options.value(QStringLiteral("headers")).toMap();
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
    }

    const QByteArray method = options.value(QStringLiteral("method"), QStringLiteral("GET")).toString().toUpper().toUtf8();
    const QVariant rawBody = options.value(QStringLiteral("body"));
    QByteArray body;
    if (rawBody.typeId() == QMetaType::QVariantMap || rawBody.typeId() == QMetaType::QVariantList) {
        body = QJsonDocument::fromVariant(rawBody).toJson(QJsonDocument::Compact);
    } else if (rawBody.isValid() && !rawBody.isNull()) {
        body = rawBody.toString().toUtf8();
    }
    QNetworkReply *reply = nam_->sendCustomRequest(req, method, body);

    QPointer<PluginHttpProxy> self(this);
    connect(reply, &QNetworkReply::finished, reply, [reply, self, cb]() mutable {
        reply->deleteLater();
        if (!self || !cb.isCallable()) return;
        QJSValueList args;
        if (reply->error() != QNetworkReply::NoError) {
            args << reply->errorString();
        } else {
            args << QJSValue(QJSValue::NullValue);
        }
        args << QString::fromUtf8(reply->readAll());
        args << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        cb.call(args);
    });
}

PluginBridge::PluginBridge(const PluginManifest &manifest,
                           QString dataDir,
                           relay::core::Config *config,
                           std::shared_ptr<relay::core::SecretStore> secrets,
                           relay::core::PlaybackCoordinator *playback,
                           relay::player::MpvController *mpv,
                           relay::ui::AppController *app,
                           QNetworkAccessManager *nam,
                           QObject *parent)
    : QObject(parent)
    , manifest_(manifest)
    , dataDir_(std::move(dataDir))
    , settings_(manifest_, config, std::move(secrets), this)
    , player_(manifest_, dataDir_, playback, mpv, this)
    , storage_(manifest_, dataDir_, &settings_, this)
    , ui_(manifest_.id, app, this)
    , http_(manifest_, nam, this) {
    if (manifest_.id == QLatin1String("relay.builtin.syncplay")) {
        syncplay_ = new SyncplayClient(this);
        syncplay_->attachPlayer(&player_);
        connect(syncplay_, &SyncplayClient::syncError, &ui_, [this](const QString &msg) {
            ui_.showToast(QStringLiteral("Syncplay: %1").arg(msg), QStringLiteral("error"));
        });
    }
}

QObject *PluginBridge::syncplay() const {
    return syncplay_;
}

}
